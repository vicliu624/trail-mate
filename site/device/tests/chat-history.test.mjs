import test from 'node:test';
import assert from 'node:assert/strict';
import {ChatClient} from '../src/chat-client.js';
import {CAPABILITY, FRAME} from '../src/hostlink.js';
import {ManagementSession, OPERATION, encodeManagement, decodeManagement} from '../src/management-protocol.js';
import {main as cli} from '../../../tools/hostlink/chat.mjs';

const id = (byte, size = 16) => new Uint8Array(size).fill(byte);
const empty = new Uint8Array();
const encoder = new TextEncoder();
const peer = (node, key = empty) => [node, key, 'Station', 'ST', '', 1, 99, 255, 255, 0, 0, -1230, 12];
const thread = (node, latest = 3, destination = empty) => [0, node, destination, 'Trail', 88, 2, latest];
const message = (offset, data, part = 0, size = data.length) =>
  [7, 99 - offset, 88, 0, null, null, size, part, data, null];

function device(protocol = 1) {
  const calls = [], saves = [], events = [];
  const state = {ops: [0,112,115,116,117,118], store: id(1), context: id(2), protocol, team: [id(6, 8), 1, 2],
    peers: [], threads: [], messages: [], log: empty, media: 72, mtu: 300};
  const request = async (code, body) => {
    calls.push([code, structuredClone(body)]);
    if (code === 0) return [1, 512, 320, 1, state.ops, 7];
    if (code === 112) return [1, state.store, state.context, state.protocol, 256, 16, 15, state.team];
    assert.deepEqual(body.slice(0, 2), [state.store, state.context]);
    const index = body[2];
    if (code === 115) return [index, state.peers[index] ?? null];
    if (code === 116) return [index, state.threads.length, state.threads[index] ?? null];
    if (code === 117) {
      const [, , , slot, peer, destination, stamp, offset, part, latest] = body;
      const row = state.threads[index];
      assert.deepEqual([slot, peer, destination, stamp, BigInt(latest)], [row[0], row[1], row[2], row[4], BigInt(row[6])]);
      const data = state.messages[offset];
      return [offset, state.messages.length, data ? message(offset, data.slice(part, part + state.mtu), part, data.length) : null];
    }
    if (code === 118) {
      const [, , teamId, round, offset, total, media] = body;
      assert.deepEqual([teamId, round], state.team.slice(0, 2));
      assert.deepEqual([total, media], offset ? [state.log.length, state.media] : [0, 0]);
      return [teamId, round, offset, state.log.length, state.media, state.log.slice(offset, offset + state.mtu)];
    }
    throw Error('Unexpected write or capability probe');
  };
  const session = {id: id(5), request: async (op, body) => {
    const reply = await request(op, body);
    return state.change ? state.change(op, structuredClone(reply), body) : structuredClone(reply);
  }};
  const client = new ChatClient({subscribe: () => () => {}}, session, {persistIntent: value => saves.push(value)});
  client.subscribe(event => events.push(event));
  return {state, client, calls, saves, events, request};
}

test('each read needs explicit support and never requires submission, creates intents or marks read', async () => {
  const {client, state, calls, saves, events} = device();
  state.ops = [0, 112, 115];
  const caps = await client.capabilities();
  assert.ok(caps.canReadPeers && !caps.canReadConversations && !caps.canReadHistory && !caps.canReadTeamHistory && !caps.canSend);
  assert.deepEqual(calls.map(([op]) => op), [0, 112]);
  assert.deepEqual(await client.peers(), {items: [], next: null});
  await assert.rejects(client.conversations(), {code: 'UNSUPPORTED'});
  await assert.rejects(client.teamHistory(), {code: 'UNSUPPORTED'});
  await assert.rejects(client.prepare([1, 0, 0, empty], 'test'), {code: 'UNSUPPORTED'});
  assert.deepEqual(calls.map(([op]) => op), [0, 112, 112, 115]);
  assert.deepEqual([saves, events], [[], []]);
  const missing = device();
  missing.state.ops = [0, 115];
  await assert.rejects(missing.client.peers(), {code: 'UNSUPPORTED'});
  assert.equal(missing.calls.length, 1);
  client.close();
  await assert.rejects(client.peers(), {code: 'DISCONNECTED'});
});

test('directory preserves full MC and RT identities through short-number collisions', async () => {
  for (const [protocol, size] of [[2, 32], [4, 16]]) {
    const {state, client} = device(protocol);
    const a = id(5, size), b = a.slice();
    b[2] = 9;
    state.peers = [peer(0x05050505, a), peer(0x05050505, b)];
    const first = await client.peers({limit: 1});
    assert.equal(first.items[0].contact, true);
    assert.equal(first.items[0].latE7, 0);
    assert.deepEqual(first.items[0].address, a);
    first.items[0].address.fill(0);
    const last = await client.peers({cursor: first.next});
    assert.equal(last.next, null);
    assert.deepEqual(last.items[0].address, b);
    state.peers.reverse();
    await assert.rejects(client.peers({cursor: first.next}), {code: 'STALE_CATALOG'});
    state.peers = [peer(1, a), peer(2, a)];
    await assert.rejects(client.peers(), {code: 'STALE_CATALOG'});
  }
});

test('malformed identities, coordinates, status and directory cursors fail closed', async () => {
  for (const [protocol, row] of [[1, peer(0)], [1, peer(0xffffffff)], [1, peer(2, id(3))],
    [2, peer(2)], [2, peer(2, id(8, 31))], [4, peer(3, id(0))]]) {
    const {client, state} = device(protocol);
    state.peers = [row];
    await assert.rejects(client.peers(), {code: 'PROTOCOL'});
  }
  for (const [field, bad] of [[5,4], [6,-1], [7,2], [9,900000001], [10,null], [11,3001], [12,NaN]]) {
    const {client, state} = device();
    const row = peer(1); row[field] = bad;
    state.peers = [row];
    await assert.rejects(client.peers(), {code: 'PROTOCOL'});
  }
  const {client, state} = device();
  state.change = (op, row) => op === 115 ? [42, null] : row;
  await assert.rejects(client.peers(), {code: 'PROTOCOL'});
  await assert.rejects(client.peers({limit: 129}), RangeError);
  await assert.rejects(client.conversations({cursor: {index: 9}}), {code: 'STALE_CATALOG'});
});

test('conversation pages bind the old head, count, full identity, current context and latest sequence', async () => {
  const {client, state} = device();
  state.threads = [thread(1), thread(2)];
  const first = await client.conversations({limit: 1});
  const last = await client.conversations({cursor: first.next});
  assert.equal(last.total, 2);
  assert.equal(last.next, null);
  assert.equal(last.items[0].index, 1);
  assert.equal(first.items[0].latestSequence, 3n);
  state.threads[0][6] = 4;
  await assert.rejects(client.conversations({cursor: first.next}), {code: 'STALE_CATALOG'});
  state.threads[0][6] = 3;
  state.threads.push(thread(3));
  await assert.rejects(client.conversations({cursor: first.next}), {code: 'STALE_CATALOG'});
  state.threads = [thread(1), thread(1)];
  await assert.rejects(client.conversations(), {code: 'STALE_CATALOG'});
  state.context = id(9);
  await assert.rejects(client.history(first.items[0]), {code: 'STALE_CONTEXT'});
  state.store = id(4);
  await assert.rejects(client.history(first.items[0]), {code: 'STALE_STORE'});
});

test('RT uses complete destinations, MC history grants no direct-send authority', async () => {
  const {client, state} = device(4);
  const dest = id(9); dest.fill(0, 12);
  state.threads = [thread(0, 42, dest)];
  state.messages = [encoder.encode('test')];
  const target = (await client.conversations()).items[0];
  assert.equal((await client.history(target)).items[0].text, 'test');
  target.destination[0] ^= 1;
  await assert.rejects(client.history(target), {code: 'STALE_CATALOG'});
  for (const row of [thread(7, 3, dest), thread(0, 3, id(0)), thread(0), thread(0, 0, dest), thread(0, 1n << 64n, dest)]) {
    state.threads = [row];
    await assert.rejects(client.conversations(), {code: 'PROTOCOL'});
  }
  const mc = device(2);
  mc.state.ops.push(113, 114);
  mc.state.threads = [thread(7)];
  mc.state.threads[0][0] = 7;
  mc.state.messages = [encoder.encode('local only')];
  const local = (await mc.client.conversations()).items[0];
  assert.equal((await mc.client.history(local)).items[0].text, 'local only');
  assert.ok(!('target' in local));
  await assert.rejects(mc.client.prepare([2, 7, 1, id(1, 4)], 'test'), TypeError);
  assert.equal(mc.saves.length, 0);
});

test('UTF-8 can cross chunk boundaries, older pages retain the same total', async () => {
  const {client, state, calls} = device();
  state.threads = [thread(7, 0xfffffffffffffffen)];
  state.messages = [encoder.encode('a'.repeat(299) + '山🔋'), empty, encoder.encode('past')];
  const t = (await client.conversations()).items[0];
  const result = await client.history(t, {limit: 2});
  assert.equal(result.items[0].text, 'a'.repeat(299) + '山🔋');
  assert.equal(result.items[1].text, '');
  assert.equal(result.nextOffset, 2);
  assert.equal((await client.history(t, {offset: 2})).items[0].text, 'past');
  assert.deepEqual(calls.filter(([op]) => op === 117).map(([, row]) => row.slice(7)),
    [[0,0,t.latestSequence],[0,300,t.latestSequence],[1,0,t.latestSequence],[2,0,t.latestSequence]]);
  state.messages.pop();
  await assert.rejects(client.history(t, {offset: 2}), {code: 'STALE_CATALOG'});
  await assert.rejects(client.history(t, {limit: 33}), RangeError);
});

test('history rejects nonprogress, invalid UTF-8, mutated chunk metadata and overlapping cursors', async () => {
  for (const mutate of [
    row => {row[2][8] = empty;}, row => {row[2][7] = 0;}, row => {row[2][1]++;},
    row => {row[2][6]++;}, row => {row[2][3] = 5;}, row => {row[2][9] = id(3,32);},
    row => {row[2][8] = Uint8Array.of(0xff);}, row => {row[1]++;}, row => {row[0]++;},
  ]) {
    const {client, state} = device();
    state.threads = [thread(7)];
    state.messages = [encoder.encode('a'.repeat(301))];
    const t = (await client.conversations()).items[0];
    state.change = (op, row, body) => { if (op === 117 && body[8]) mutate(row); return row; };
    await assert.rejects(client.history(t), e => ['PROTOCOL', 'STALE_CATALOG'].includes(e.code));
  }
});

function record(version, type, data) {
  const size = [0,16,20,28][version], raw = new Uint8Array(size + data.length);
  const view = new DataView(raw.buffer);
  raw.set([67,72,version,1]); view.setUint32(4,123,true); view.setUint32(8,42,true);
  view.setUint16(version === 1 ? 12 : 16, data.length, true);
  if (version !== 1) raw[12] = type;
  if (version === 3) {
    raw.set([0x78,0x56,0x34],13); raw[18] = 0xab; raw[19] = 1;
    view.setUint32(20,19,true); view.setUint32(24,0xf0000001,true);
  }
  raw.set(data, size);
  return raw;
}

test('legacy and current Team records retain original metadata and never execute a historical command', async () => {
  const {client, state, calls, events, saves} = device();
  state.mtu = 17;
  state.log = new Uint8Array([...record(1, 1, encoder.encode('山')), ...record(2, 3, id(1, 18)), ...record(3, 1, encoder.encode('new'))]);
  const {records} = await client.teamHistory();
  assert.equal(records.length, 3);
  assert.equal(records[0].text, '山');
  assert.deepEqual(records[1].payload, id(1,18));
  assert.equal(records[1].type, 3);
  assert.deepEqual(records[2], {version:3, incoming:true, timestamp:123, peer:42, type:1, text:'new',
    originalRound:19, wireId:0xf0000001, receivedSequence:0xab345678, senderTime:true});
  assert.ok(calls.every(([op]) => [0,112,118].includes(op)));
  assert.deepEqual([saves,events], [[],[]]);
});

test('Team log rejects stale bindings, size, media, invalid records and unknown versions', async () => {
  const {client, state} = device();
  assert.deepEqual((await client.teamHistory()).records, []);
  for (const bad of [Uint8Array.of(67), record(1,1,Uint8Array.of(0xff)), record(2,7,empty), record(3,1,empty).slice(0,22)]) {
    state.log = bad;
    await assert.rejects(client.teamHistory(), {code: 'PROTOCOL'});
  }
  state.log = record(3,1,empty);
  state.log[2] = 4;
  await assert.rejects(client.teamHistory(), {code:'PROTOCOL'});
  state.log[2] = 3;
  state.mtu = 8;
  for (const [field, value] of [[0,id(7,8)],[1,12],[2,0],[3,29],[4,99],[5,empty]]) {
    state.change = (op, row, body) => {if (op === 118 && body[4]) row[field] = value; return row;};
    await assert.rejects(client.teamHistory(), e => ['PROTOCOL','STALE_CATALOG'].includes(e.code));
  }
  state.team = null;
  await assert.rejects(client.teamHistory(), {code:'UNSUPPORTED'});
});

test('real management serialization preserves the canonical sequence at both ends of uint64', async () => {
  for (const value of [1, 4294967295, 4294967296, Number.MAX_SAFE_INTEGER, 0x8000000000000001n, 0xffffffffffffffffn]) {
    const deviceSide = device();
    deviceSide.state.threads = [thread(7,value)];
    deviceSide.state.messages = [encoder.encode('ok')];
    const listeners = new Set();
    const connection = {hello: {capabilities: CAPABILITY.MANAGEMENT}, state:'ready',
      subscribe(fn) {listeners.add(fn); return () => listeners.delete(fn);},
      async request(type, payload) {
        assert.equal(type,FRAME.MANAGEMENT_REQUEST);
        const {session,request,code,body} = decodeManagement(payload);
        const reply = await deviceSide.request(code,body);
        const frame = {type:FRAME.MANAGEMENT_RESPONSE,payload:encodeManagement(session,request,0,reply)};
        for (const listener of listeners) listener({type:'frame',frame});
      }};
    const session = new ManagementSession(connection, {sessionId:id(1),timeoutMs:1000});
    const client = new ChatClient(connection,session);
    try {
      const [t] = (await client.conversations()).items;
      assert.equal(t.latestSequence, BigInt(value));
      assert.equal((await client.history(t)).items[0].text, 'ok');
    } finally {client.close();session.close();}
  }
});

test('read-only CLI rejects combined writes, invalid bounds and mixed operations before opening a port', async () => {
  for (const args of [['--peers','--listen','1'],['--history','-1'],['--history','0','--limit','33'],
    ['--conversations','--send','x','--intent','must-not-exist'],['--team-history','--peers'],
    ['--team-history','--offset','1'],['--limit','999']]) {
    await assert.rejects(cli(['fixture',...args]), /Invalid chat|Choose one/);
  }
  assert.deepEqual([OPERATION.CHAT_PEERS,OPERATION.CHAT_CONVERSATIONS,OPERATION.CHAT_HISTORY,OPERATION.TEAM_HISTORY], [115,116,117,118]);
});

test('a changed head invalidates a page even when the most recent page boundary stays put', async () => {
  const {client, state} = device();
  state.threads = [thread(11), thread(12), thread(13)];
  const first = await client.conversations({limit: 2});
  state.threads[0][6] = 4;
  await assert.rejects(client.conversations({cursor: first.next}), {code: 'STALE_CATALOG'});
  const [selected] = (await client.conversations()).items;
  await assert.rejects(client.history(selected), {code: 'STALE_CATALOG'});
});

test('exact EOF returns nil, and only a real RT message hash is accepted', async () => {
  const {client, state} = device(4);
  state.threads = [thread(0, 42, id(3))];
  state.messages = [encoder.encode('test')];
  const [selected] = (await client.conversations()).items;
  assert.deepEqual(await client.history(selected, {offset: 1}), {items: [], total: 1, nextOffset: null});
  assert.deepEqual(await client.conversations({offset: 1}), {items: [], total: 1, next: null});
  const hash = id(7,32);
  state.change = (op, row) => { if (op === 117 && row[2]) row[2][9] = hash; return row; };
  assert.deepEqual((await client.history(selected)).items[0].lxmfHash, hash);
  hash.fill(0);
  await assert.rejects(client.history(selected), {code: 'PROTOCOL'});
});
