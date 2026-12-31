// Exercise the public client with the firmware codec. The only transport
// replacement is a pair of pipes carrying the real management payloads.
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {createInterface} from 'node:readline';
import {ChatClient} from '../../site/device/src/chat-client.js';
import {ManagementSession, decodeManagement, OPERATION} from '../../site/device/src/management-protocol.js';
import {FRAME, CAPABILITY} from '../../site/device/src/hostlink.js';

const child = spawn(process.argv[2], ['--query-loopback'], {stdio: ['pipe', 'pipe', 'inherit']});
const done = once(child, 'exit');
const lines = createInterface({input: child.stdout})[Symbol.asyncIterator]();
const listeners = new Set();
const calls = [];
const connection = {
  state: 'ready',
  hello: {capabilities: CAPABILITY.MANAGEMENT},
  subscribe(fn) { listeners.add(fn); return () => listeners.delete(fn); },
  async request(type, payload) {
    assert.equal(type, FRAME.MANAGEMENT_REQUEST);
    const {code} = decodeManagement(payload);
    calls.push(code);
    child.stdin.write(Buffer.from(payload).toString('hex') + '\n');
    const reply = await lines.next();
    assert.ok(!reply.done);
    const frame = {type: FRAME.MANAGEMENT_RESPONSE, payload: Uint8Array.from(Buffer.from(reply.value, 'hex'))};
    for (const fn of listeners) fn({type:'frame', frame});
  },
};
const session = new ManagementSession(connection);
const client = new ChatClient(connection, session);
try {
  assert.equal(calls.length, 0);
  const caps = await client.capabilities();
  assert.ok(caps.canReadPeers && caps.canReadConversations && caps.canReadHistory && caps.canReadTeamHistory);
  const peers = await client.peers();
  assert.equal(peers.items.length, 1);
  assert.equal(peers.items[0].nodeId, 71);
  assert.equal(peers.items[0].name, 'Trail station');
  const {items:[thread]} = await client.conversations();
  assert.equal(thread.latestSequence, (1n << 56n) + 7n);
  assert.equal(thread.unread, 1);
  const history = await client.history(thread);
  assert.equal(history.total, 1);
  assert.equal(history.items[0].messageId, 808);
  assert.equal(history.items[0].text, 'a'.repeat(299) + '山 trail');
  assert.equal((await client.conversations()).items[0].unread, 1);
  const team = await client.teamHistory();
  assert.equal(team.round, 3);
  assert.deepEqual(team.records.map(row => [row.wireId, row.originalRound, row.text]),
    [[41, 2, 'b'.repeat(130)], [42, 2, 'c'.repeat(130)]]);
  assert.ok(!calls.includes(OPERATION.CHAT_SEND));
  assert.ok(calls.filter(code => code === OPERATION.CHAT_HISTORY).length >= 2);
  assert.ok(calls.filter(code => code === OPERATION.TEAM_HISTORY).length >= 2);
} finally {
  client.close();
  session.close();
  child.stdin.end();
  assert.equal((await done)[0], 0);
}
