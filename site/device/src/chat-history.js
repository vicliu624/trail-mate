import {HostlinkError} from './hostlink.js';
import {OPERATION} from './management-protocol.js';

const uint = (n, max = 0xffffffff) => Number.isSafeInteger(n) && n >= 0 && n <= max;
const bytes = (value, length) => value instanceof Uint8Array && value.length === length;
const address = (value, length) => bytes(value, length) && value.some(b => b !== 0);
const tuple = (value, length) => Array.isArray(value) && value.length === length;
const same = (a, b) => a === b || (a instanceof Uint8Array || Array.isArray(a)) &&
  b instanceof (Array.isArray(a) ? Array : Uint8Array) && a.length === b.length && a.every((v, i) => same(v, b[i]));
const channel = (value, protocol) => uint(value, protocol === 2 ? 7 : 1);
const label = text => typeof text === 'string' && !text.includes('\0');
const coordinate = (lat, lon) => lat === null && lon === null ||
  Number.isInteger(lat) && Number.isInteger(lon) && Math.abs(lat) <= 900000000 && Math.abs(lon) <= 1800000000;
const signal = n => n === null || Number.isInteger(n) && Math.abs(n) <= 3000;
const decoder = new TextDecoder('utf-8', {fatal: true, ignoreBOM: true});
const invalid = () => { throw new HostlinkError('Invalid chat read response', 'PROTOCOL'); };
const changed = () => { throw new HostlinkError('Chat data changed. Refresh before continuing.', 'STALE_CATALOG'); };
function decodeText(data) {
  try { return decoder.decode(data); } catch { invalid(); }
}
function sequence(value) {
  if (typeof value !== 'bigint' && !Number.isSafeInteger(value)) invalid();
  const n = BigInt(value);
  if (n < 1n || n > 0xffffffffffffffffn) invalid();
  return n;
}
function bindingMatches(a, b) {
  if (!same(a.store, b.store)) throw new HostlinkError('Chat store changed', 'STALE_STORE');
  if (a.protocol !== b.protocol || !same(a.context, b.context))
    throw new HostlinkError('Chat context changed', 'STALE_CONTEXT');
}
function peerRow(protocol, index, row) {
  if (!tuple(row, 13)) invalid();
  const [nodeId, key, name, shortName, alias, flags, lastSeen, slot, hops, latE7, lonE7, rssi10, snr10] = row;
  const identity = protocol === 1 ? bytes(key, 0) && nodeId !== 0 && nodeId !== 0xffffffff :
    protocol === 2 ? address(key, 32) : address(key, 16);
  if (!identity || !uint(nodeId) || !label(name) || !label(shortName) || !label(alias) ||
      !uint(flags, 3) || !uint(lastSeen) || !(channel(slot, protocol) || slot === 255) || !uint(hops, 255) ||
      !coordinate(latE7, lonE7) || !signal(rssi10) || !signal(snr10)) invalid();
  return {protocol, index, nodeId, address: Uint8Array.from(key), name, shortName, alias, contact: !!(flags & 1),
    ignored: !!(flags & 2), lastSeen, channel: slot, hops, latE7, lonE7, rssi10, snr10};
}
function conversationRow(protocol, index, row) {
  if (!tuple(row, 7)) invalid();
  const [slot, peer, destination, name, lastTimestamp, unread, latest] = row;
  if (!channel(slot, protocol) || !uint(peer, 0xfffffffe) || !label(name) || !uint(lastTimestamp) || !uint(unread) ||
      !(protocol === 4 ? peer === 0 && address(destination, 16) : bytes(destination, 0))) invalid();
  // A MeshCore peer number is only a local history selector. These rows
  // deliberately never contain a submit target.
  return {protocol, index, channel: slot, peer, destination: Uint8Array.from(destination),
    name, lastTimestamp, unread, latestSequence: sequence(latest)};
}
function checkChunk(row, offset, protocol) {
  if (!tuple(row, 10)) invalid();
  const [from, messageId, timestamp, status, latE7, lonE7, size, start, chunk, hash] = row;
  if (!uint(from) || !uint(messageId) || !uint(timestamp) || !uint(status, 4) || !coordinate(latE7, lonE7) ||
      !uint(size, 65535) || start !== offset || !(chunk instanceof Uint8Array) || chunk.length > 300 ||
      start + chunk.length > size || (!chunk.length && size) || !(hash === null || protocol === 4 && address(hash, 32))) invalid();
  return {from, messageId, timestamp, status, latE7, lonE7, size, chunk, lxmfHash: hash};
}

// Version 1 has no type. Version 3 reuses the reserved bytes of version 2
// for receipt state. A historical command is opaque data, never an action.
function teamRecords(buffer) {
  const view = new DataView(buffer.buffer, buffer.byteOffset, buffer.byteLength);
  const records = [];
  for (let pos = 0; pos < buffer.length;) {
    const version = buffer[pos + 2], header = [0, 16, 20, 28][version];
    if (!header || buffer[pos] !== 67 || buffer[pos + 1] !== 72 || pos + header > buffer.length ||
        buffer[pos + 3] > 1) invalid();
    const size = view.getUint16(pos + (version === 1 ? 12 : 16), true);
    const type = version === 1 ? 1 : buffer[pos + 12];
    if (type < 1 || type > 3 || pos + header + size > buffer.length) invalid();
    const record = {version, incoming: !!buffer[pos + 3], timestamp: view.getUint32(pos + 4, true),
      peer: view.getUint32(pos + 8, true), type};
    if (version === 3) {
      if (buffer[pos + 19] > 1) invalid();
      record.receivedSequence = (view.getUint32(pos + 13, true) & 0xffffff) + buffer[pos + 18] * 0x1000000;
      record.senderTime = !!buffer[pos + 19];
      record.originalRound = view.getUint32(pos + 20, true);
      record.wireId = view.getUint32(pos + 24, true);
    }
    pos += header;
    if (type === 1) record.text = decodeText(buffer.subarray(pos, pos + size));
    else record.payload = buffer.slice(pos, pos + size);
    records.push(record);
    pos += size;
  }
  return records;
}

// Tokens are local to one ChatClient. Releasing a page also releases its
// private selection state. No messages or event subscriptions are cached.
export class ChatReader {
  #request;
  #pages = new WeakMap();
  #selections = new WeakMap();
  constructor(request) { this.#request = request; }

  async directory(caps, operation, {limit = 64, cursor, offset = 0} = {}) {
    if (operation !== OPERATION.CHAT_PEERS && operation !== OPERATION.CHAT_CONVERSATIONS) invalid();
    if (!uint(limit, 128) || !limit || !uint(offset) || cursor !== undefined && offset)
      throw new RangeError('Invalid chat page');
    const prior = this.#pages.get(cursor);
    if (cursor !== undefined && prior?.operation !== operation) changed();
    if (prior) bindingMatches(caps, prior.caps);
    const peers = operation === OPERATION.CHAT_PEERS;
    const seen = new Set(prior?.seen);
    let total = prior?.total, index = prior?.index ?? offset;
    const read = async at => {
      const reply = await this.#request(operation, [caps.store, caps.context, at]);
      if (!tuple(reply, peers ? 2 : 3) || reply[0] !== at) invalid();
      if (!peers) {
        if (!uint(reply[1]) || at > reply[1] || (reply[2] === null) !== (at === reply[1])) invalid();
        if (total !== undefined && reply[1] !== total) changed();
        total = reply[1];
      }
      return reply[peers ? 1 : 2];
    };
    if (prior) {
      if (prior.head.index !== index - 1 && !same(await read(prior.head.index), prior.head.row)) changed();
      if (!same(await read(index - 1), prior.anchor)) changed();
    }
    const items = [];
    let first, anchor, complete = false;
    while (items.length < limit) {
      const row = await read(index);
      if (row === null) { complete = true; break; }
      const item = peers ? peerRow(caps.protocol, index, row) : conversationRow(caps.protocol, index, row);
      const identity = peers ? item.address.length ? item.address.join('.') : String(item.nodeId) :
        [item.channel, item.peer, item.destination.join('.')].join(':');
      if (seen.has(identity)) changed();
      if (seen.size >= 4096) throw new HostlinkError('Directory exceeds read limit', 'LIMIT_EXCEEDED');
      seen.add(identity);
      if (!peers) this.#selections.set(item, {caps, row: structuredClone(row), index});
      items.push(item);
      anchor = structuredClone(row);
      first ??= anchor;
      ++index;
      if (index === total) { complete = true; break; }
    }
    if (first && !same(await read(index - items.length), first)) changed();
    const next = complete ? null : Object.freeze({index});
    if (next) {
      const head = prior?.head ?? {index: offset, row: first};
      this.#pages.set(next, {caps, operation, index, total, anchor, seen, head});
    }
    return {items, next, ...(peers ? {} : {total})};
  }

  async history(caps, conversation, {offset = 0, limit = 20} = {}) {
    if (!uint(offset) || !uint(limit, 32) || !limit) throw new RangeError('Invalid message page');
    const selected = this.#selections.get(conversation);
    if (!selected) changed();
    bindingMatches(caps, selected.caps);
    const saved = conversationRow(caps.protocol, selected.index, selected.row);
    if (!Object.keys(saved).every(key => same(saved[key], conversation[key]))) changed();
    // CMP1 requires the shortest integer header. JS BigInt encoding always
    // emits eight bytes even for small integers.
    const latest = saved.latestSequence <= BigInt(Number.MAX_SAFE_INTEGER) ? Number(saved.latestSequence) : saved.latestSequence;
    const items = [];
    let total = selected.total;
    while (items.length < limit) {
      let bytes, start = 0, record, metadata;
      do {
        const reply = await this.#request(OPERATION.CHAT_HISTORY,
          [caps.store, caps.context, saved.index, saved.channel, saved.peer, saved.destination, saved.lastTimestamp, offset, start, latest]);
        if (!tuple(reply, 3) || reply[0] !== offset || !uint(reply[1]) || offset > reply[1]) invalid();
        // A selected thread always has a nonzero tail sequence. An empty
        // store means the thread disappeared. Offset == count is valid EOF.
        if (!reply[1] || total !== undefined && total !== reply[1]) changed();
        total = reply[1];
        const row = reply[2];
        if (offset === total) {
          if (row !== null || start) invalid();
          selected.total = total;
          return {items, total, nextOffset: null};
        }
        const {chunk, size, ...current} = checkChunk(row, start, caps.protocol);
        const stable = [...row.slice(0, 7), row[9]];
        if (metadata && !same(metadata, stable)) changed();
        if (!bytes) {
          metadata = structuredClone(stable);
          record = current;
          bytes = new Uint8Array(size);
        }
        bytes.set(chunk, start);
        start += chunk.length;
      } while (start < bytes.length);
      items.push({...record, offset, text: decodeText(bytes)});
      if (++offset === total) break;
    }
    selected.total = total;
    return {items, total, nextOffset: offset < total ? offset : null};
  }

  async teamHistory(caps) {
    if (!caps.team) throw new HostlinkError('No active keyed Team', 'UNSUPPORTED');
    const [teamId, round] = caps.team;
    let total = 0, offset = 0, media = 0, buffer;
    do {
      const reply = await this.#request(OPERATION.TEAM_HISTORY, [caps.store, caps.context, teamId, round, offset, total, media]);
      if (!tuple(reply, 6) || !same(teamId, reply[0]) || round !== reply[1] || offset !== reply[2] ||
          !uint(reply[3], 262144) || !uint(reply[4]) || !(reply[5] instanceof Uint8Array) || reply[5].length > 300 ||
          offset + reply[5].length > reply[3] || (reply[3] && (!reply[5].length || !reply[4]))) invalid();
      if (offset && (total !== reply[3] || media !== reply[4])) changed();
      [total, media] = [reply[3], reply[4]];
      buffer ??= new Uint8Array(total);
      buffer.set(reply[5], offset);
      offset += reply[5].length;
    } while (offset < total);
    return {teamId, round, media, records: teamRecords(buffer)};
  }
}
