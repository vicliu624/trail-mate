import test from 'node:test';
import assert from 'node:assert/strict';
import {FRAME, FrameDecoder, encodeFrame} from '../src/hostlink.js';
import {decodeManagement, encodeManagement} from '../src/management-protocol.js';
import {PythonSerialPort} from '../../../tools/hostlink/python-serial-port.mjs';
import {main} from '../../../tools/hostlink/chat.mjs';

// Replace the serial endpoint only. Real CLI argument parsing, HELLO, frame
// correlation, condition negotiation and JSON emission remain under test.
test('CLI reads once on explicit requests and never pulls history while listening', async t => {
  const ops = [], output = [];
  const store = new Uint8Array(16).fill(2), context = new Uint8Array(16).fill(3);
  const team = new Uint8Array(8).fill(1), data = new TextEncoder().encode('hello');
  const sequence = 0xf000000000000001n;
  let closed = 0;
  t.mock.method(console, 'log', line => output.push(JSON.parse(line)));
  t.mock.method(PythonSerialPort.prototype, 'setSignals', async () => {});
  t.mock.method(PythonSerialPort.prototype, 'close', async () => { ++closed; });
  t.mock.method(PythonSerialPort.prototype, 'open', async function() {
    let rx;
    this.readable = new ReadableStream({start(controller) {rx = controller;}});
    this.writable = new WritableStream({write(raw) {
      const [frame] = new FrameDecoder().push(raw);
      if (frame.type === FRAME.HELLO) {
        rx.enqueue(encodeFrame(FRAME.HELLO_ACK, frame.sequence, Uint8Array.of(1,0,0,2,0,4,0,0,1,65,1,66)));
        return;
      }
      assert.equal(frame.type, FRAME.MANAGEMENT_REQUEST);
      const request = decodeManagement(frame.payload);
      const {code, body} = request;
      ops.push(code);
      let row;
      if (code === 0) row = [1,512,320,1,[0,112,115,116,117,118],7];
      else if (code === 112) row = [1,store,context,1,256,16,15,[team,2,2]];
      else if (code === 115) row = [body[2],null];
      else if (code === 116) row = [0,1,[0,42,new Uint8Array(),'test',100,1,sequence]];
      else if (code === 117) {
        assert.deepEqual(body, [store,context,0,0,42,new Uint8Array(),100,0,0,sequence]);
        row = [0,1,[42,45,100,0,null,null,data.length,0,data,null]];
      } else if (code === 118) row = [team,2,0,0,8,new Uint8Array()];
      else assert.fail('Unrequested operation');
      const reply = encodeManagement(request.session,request.request,0,row);
      rx.enqueue(encodeFrame(FRAME.MANAGEMENT_RESPONSE,frame.sequence,reply));
    }});
  });
  for (const [args, kind, reads] of [
    [['--listen','0'], 'capabilities', []],
    [['--peers'], 'peers', [115]],
    [['--conversations','--limit','1'], 'conversations', [116]],
    [['--history','0','--offset','0'], 'history', [116,117]],
    [['--team-history'], 'team-history', [118]],
  ]) {
    ops.length = output.length = 0;
    await main(['mock-port',...args]);
    assert.deepEqual([...new Set(ops)], [0,112,...reads]);
    assert.deepEqual(output.map(row => row.kind), [kind, 'closed']);
    if (kind === 'history') {
      assert.equal(output[0].conversation.latestSequence, sequence.toString());
      assert.equal(output[0].items[0].text, 'hello');
    }
  }
  assert.equal(closed,5);
});
