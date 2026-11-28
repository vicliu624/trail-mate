import assert from 'node:assert/strict';
import {test} from 'node:test';
import {DirectoryClient} from '../../site/geocaching/src/protocol-client.js';
import {TrackDirectoryClient} from '../../site/tracks/src/protocol-client.js';
import {WebSocketClientInterface} from '../../site/node_modules/@reticulum/core/src/interfaces/websocket.js';
import {createVisitorAnnouncements, VISITOR_ANNOUNCE_MIN_MS} from '../../site/geocaching/src/visitor-announcements.js';

const settle = async () => { for (let i = 0; i < 12; i++) await Promise.resolve(); };
function clock() {
  let value = 0, id = 0;
  const timers = new Map();
  return {timers, now:()=>value,
    ports:{now:()=>value, random:()=>0,
      setTimer:(fn, delay)=>{ const key=++id; timers.set(key,{fn,at:value+delay}); return key; },
      clearTimer:key=>timers.delete(key)},
    async advance(ms) {
      const until=value+ms;
      let fired=0;
      for (;;) {
        const next=[...timers].sort((a,b)=>a[1].at-b[1].at)[0];
        if (!next || next[1].at>until) break;
        assert.ok(++fired<10000,'bounded scheduling must not spin');
        const [key,timer]=next;
        timers.delete(key); value=timer.at;
        await timer.fn(); await settle();
      }
      value=until; await settle();
    }};
}

async function connectedClient(Type=DirectoryClient) {
  const original=WebSocketClientInterface.prototype.connect;
  WebSocketClientInterface.prototype.connect=async()=>{};
  const time=clock(), client=new Type(), wires=[], paths=[];
  client.announcementClock=time.ports;
  try { await client.connect('wss://example.org/',null,['01'.repeat(16)]); }
  finally { WebSocketClientInterface.prototype.connect=original; }
  client.rns.broadcast=packet=>wires.push({at:time.now(),raw:packet.serialize()});
  client.rns.transport.requestPathAuto=async()=>{ paths.push(time.now()); };
  const connect=async()=>{
    client.interface.online=true;
    client.interface.dispatchEvent(new Event('connected'));
    await client.tail; await settle();
  };
  const disconnect=()=>{
    client.interface.online=false;
    client.interface.dispatchEvent(new Event('disconnected'));
  };
  return {client,time,wires,paths,connect,disconnect};
}

test('connected event bursts produce one actual signed visitor announce and one discovery action',async()=>{
  const f=await connectedClient();
  try {
    f.client.interface.online=true;
    for(let i=0;i<1000;i++) f.client.interface.dispatchEvent(new Event('connected'));
    await f.client.tail; await settle();
    assert.equal(f.wires.length,1);
    assert.ok(f.wires[0].raw.length>148,'the real router/signer/packet builder executed');
    assert.equal(f.paths.length,1);
    assert.equal(f.time.timers.size,0);
  } finally { await f.client.close(); }
});

test('an offline connected event cannot suppress the next real connection',async()=>{
  const f=await connectedClient();
  try {
    f.client.interface.online=false;
    f.client.interface.dispatchEvent(new Event('connected'));
    await f.client.tail; await settle();
    assert.equal(f.wires.length,0);
    assert.equal(f.paths.length,0);
    await f.connect();
    assert.equal(f.wires.length,1);
    assert.equal(f.paths.length,1);
  } finally { await f.client.close(); }
});

for (const Type of [DirectoryClient,TrackDirectoryClient]) {
  test(`${Type.name} preserves immediate path recovery while coalescing 15-second reconnects`,async()=>{
    const f=await connectedClient(Type);
    try {
      await f.connect();
      assert.deepEqual(f.wires.map(w=>w.at),[0]);
      for(let i=0;i<20;i++) {
        await f.time.advance(15000);
        f.disconnect(); await f.connect();
      }
      assert.equal(f.paths.length,21,'each real reconnect may recover its path immediately');
      assert.equal(f.wires.length,6);
      assert.ok(f.wires.slice(1).every((w,i)=>w.at-f.wires[i].at>=VISITOR_ANNOUNCE_MIN_MS));
      assert.ok(f.time.timers.size<=1);
      f.disconnect(); assert.equal(f.time.timers.size,0);
      await f.time.advance(10*VISITOR_ANNOUNCE_MIN_MS);
      assert.equal(f.wires.length,6,'offline work does not transmit or retry');
    } finally { await f.client.close(); }
  });
}

test('close cancels a queued reconnect announcement and an instance cannot own two live interfaces',async()=>{
  const f=await connectedClient();
  try {
    await f.connect();
    await assert.rejects(()=>f.client.connect('wss://example.org/'),/already connected/);
    await f.time.advance(15000);
    f.disconnect(); await f.connect();
    assert.equal(f.time.timers.size,1);
    await f.client.close(); assert.equal(f.time.timers.size,0);
    await f.time.advance(600000);
    assert.equal(f.wires.length,1);
    await assert.rejects(()=>f.client.connect('wss://example.org/'),/closed/);
  } finally { await f.client.close(); }
});

test('a slow signer or request queue cannot release back-to-back announcements',async()=>{
  const time=clock(), calls=[];
  let release;
  const blocked=new Promise(resolve=>release=resolve);
  const limiter=createVisitorAnnouncements({...time.ports,isReady:()=>true,
    send:async()=>{ calls.push(time.now()); await blocked; }});
  limiter.request();
  for(let i=0;i<1000;i++) limiter.request();
  await time.advance(120000);
  assert.deepEqual(calls,[0]);
  release(); await settle();
  await time.advance(59999); assert.deepEqual(calls,[0]);
  await time.advance(1); assert.deepEqual(calls,[0,180000]);
  assert.equal(time.timers.size,0);
  limiter.stop();
});

test('failed sends back off and disconnect cancels their retry without losing later recovery',async()=>{
  const time=clock();
  let ready=true, calls=0;
  const limiter=createVisitorAnnouncements({...time.ports,isReady:()=>ready,
    send:async()=>{ if(++calls===1)throw Error('wire unavailable'); }});
  limiter.request(); await settle();
  assert.equal(calls,1); assert.equal(time.timers.size,1);
  await time.advance(59999); assert.equal(calls,1);
  ready=false; limiter.cancel();
  await time.advance(60000); assert.equal(calls,1); assert.equal(time.timers.size,0);
  ready=true; limiter.request(); await settle();
  assert.equal(calls,2); assert.equal(time.timers.size,0);
  limiter.stop();
});

test('stopping an in-flight failed attempt cannot revive its retry',async()=>{
  const time=clock();
  let reject, calls=0;
  const blocked=new Promise((_,failure)=>reject=failure);
  const limiter=createVisitorAnnouncements({...time.ports,isReady:()=>true,
    send:async()=>{ calls++; await blocked; }});
  limiter.request(); limiter.stop(); reject(Error('closed')); await settle();
  await time.advance(600000);
  assert.equal(calls,1); assert.equal(time.timers.size,0);
});

test('independent clients retain first discovery but spread simultaneous reconnect attempts',async()=>{
  const time=clock(), calls=[];
  const clients=Array.from({length:16},(_,id)=>createVisitorAnnouncements({...time.ports,
    random:()=>id/15,isReady:()=>true,send:async()=>calls.push({id,at:time.now()})}));
  for(const client of clients) client.request();
  await settle();
  assert.equal(calls.length,16,'new independent visitors each need initial discovery');
  await time.advance(15000);
  for(const client of clients) client.request();
  await time.advance(50000);
  const reconnects=calls.filter(value=>value.at>0);
  assert.equal(reconnects.length,16);
  assert.equal(new Set(reconnects.map(value=>value.at)).size,16);
  assert.equal(Math.min(...reconnects.map(value=>value.at)),60000);
  assert.equal(Math.max(...reconnects.map(value=>value.at)),65000);
  for(const client of clients) client.stop();
  assert.equal(time.timers.size,0);
});
