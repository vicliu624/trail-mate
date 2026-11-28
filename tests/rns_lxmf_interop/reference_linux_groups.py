"""Official RNS/LXMF GROUP datagrams through the real Linux receive/send owner."""
import argparse
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile

import LXMF
import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
RNS.loglevel = RNS.LOG_ERROR
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
owner = RNS.Identity(create_keys=False)
assert owner.load_private_key(bytes(range(64, 128)))
cases = []
steps = []

def packet(group, content='Confidential Linux GROUP', fields=None, tail_transform=None):
    message = LXMF.LXMessage(group, source, content=content, fields=fields or {})
    message.timestamp = 1794441600.0
    message.defer_stamp = True
    message.pack()
    tail = message.packed[16:]
    if tail_transform:
        tail = tail_transform(tail)
    wire = RNS.Packet(group, tail)
    wire.pack()
    return bytes(wire.raw), message

def case(name, group, key, peer=True):
    item = {'name': name, 'compatible': True, 'steps': []}
    cases.append(item)
    add(item, f'CONFIG {group.hash.hex()} {key.hex() or "-"}', {'ready': len(key) in (32, 64)})
    add(item, 'PEER ' + (author.get_public_key().hex() if peer else '-') + ' 0', {})
    return item

def add(item, command, expected, outgoing=None):
    step = {'command': command, 'expected': expected, 'outgoing': outgoing, 'case': item}
    steps.append(step)
    item['steps'].append(step)

def accepted(message, count=1, pending=1):
    return {'handled': True, 'received': count, 'pending': pending, 'sends': 0,
            'text': message.content.decode(), 'destination': message.destination_hash.hex(),
            'hash': message.hash.hex(), 'encrypted': True, 'unverified': False, 'to': 0}

for size in (32, 64):
    key = bytes(range(size))
    group = RNS.Destination(owner, RNS.Destination.OUT, RNS.Destination.GROUP, 'trailmate', 'linux-acceptance')
    group.load_private_key(key)
    wire, message = packet(group)
    prefix = str(size) + '_'
    item = case(prefix + 'valid_receive', group, key)
    add(item, 'RX ' + wire.hex(), accepted(message))
    add(item, 'COMMIT 1', {'pending': 0, 'sends': 0})
    item = case(prefix + 'duplicate_pending', group, key)
    add(item, 'RX ' + wire.hex(), accepted(message))
    add(item, 'RX ' + wire.hex(), accepted(message))
    add(item, 'COMMIT 0', {'pending': 0, 'sends': 0})
    add(item, 'RX ' + wire.hex(), accepted(message, 2))
    optional_wire, optional_message = packet(group, fields={999: {'optional': [1, 'value']}})
    item = case(prefix + 'ordinary_fields', group, key)
    add(item, 'RX ' + optional_wire.hex(), accepted(optional_message))
    for name, selected, data in (
        ('missing_key', b'', wire),
        ('invalid_key', key[:16], wire),
        ('wrong_key', bytes(range(128, 128 + size)), wire),
        ('tamper', key, wire[:-1] + bytes([wire[-1] ^ 1])),
        ('truncated', key, wire[:35]),
        ('plaintext', key, wire[:19] + message.packed[16:]),
    ):
        item = case(prefix + name, group, selected)
        add(item, 'RX ' + data.hex(), {'received': 0, 'requests': 0, 'pending': 0, 'sends': 0})
    forged, _ = packet(group, tail_transform=lambda tail: tail[:20] + bytes([tail[20] ^ 1]) + tail[21:])
    item = case(prefix + 'forged_author_signature', group, key)
    add(item, 'RX ' + forged.hex(), {'received': 0, 'requests': 0, 'pending': 0})
    item = case(prefix + 'wrong_author_key', group, key)
    add(item, 'PEER ' + owner.get_public_key().hex() + ' 0', {})
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 0, 'pending': 0})
    item = case(prefix + 'ignored_author', group, key)
    add(item, 'PEER ' + author.get_public_key().hex() + ' 1', {})
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 0, 'pending': 0})
    for policy in ('reject', 'throw'):
        item = case(prefix + 'inbox_' + policy, group, key)
        add(item, 'POLICY ' + policy, {})
        add(item, 'RX ' + wire.hex(), {'received': 0, 'pending': 0, 'sends': 0})
        add(item, 'POLICY accept', {})
        add(item, 'RX ' + wire.hex(), accepted(message))
    item = case(prefix + 'author_recall', group, key, False)
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 1, 'pending': 0, 'sends': 0})
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 1})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 1100', accepted(message))
    item = case(prefix + 'recall_never_skips_signature', group, key, False)
    add(item, 'RX ' + forged.hex(), {'received': 0, 'requests': 1})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 1100', {'received': 0, 'pending': 0, 'sends': 0})
    item = case(prefix + 'recall_expiry', group, key, False)
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 1})
    add(item, 'TICK 30100', {'received': 0, 'requests': 1})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 31100', {'received': 0, 'pending': 0})
    item = case(prefix + 'recall_clock_wrap', group, key, False)
    add(item, 'TICK 4294967000', {})
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 1})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 800', accepted(message))
    item = case(prefix + 'recall_capacity', group, key, False)
    for index in range(5):
        candidate, _ = packet(group, 'deferred-' + str(index))
        add(item, 'RX ' + candidate.hex(), {'received': 0, 'requests': min(index + 1, 4)})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 1100', {'received': 4, 'pending': 4, 'sends': 0})
    item = case(prefix + 'acceptance_capacity', group, key)
    for index in range(33):
        candidate, _ = packet(group, 'pending-' + str(index))
        add(item, 'RX ' + candidate.hex(), {'received': min(index + 1, 32), 'pending': min(index + 1, 32), 'sends': 0})
    add(item, 'COMMIT 0', {'pending': 31})
    add(item, 'RX ' + candidate.hex(), {'received': 33, 'pending': 32, 'sends': 0})
    for text in ('Linux outbound', '汉字🥾', 'a' * 335, 'a' * 336):
        item = case(prefix + 'out_' + str(len(text.encode())), group, key)
        try:
            reference, _ = packet(group, text)
            fits = len(reference) <= RNS.Reticulum.MTU
        except OSError:
            fits = False
        add(item, 'OUT ' + text.encode().hex(), {'out_ok': fits}, (group, text))
    item = case(prefix + 'unconfigured_destination', group, key)
    different = bytes([group.hash[0] ^ 1]) + group.hash[1:]
    add(item, f'CONFIG {different.hex()} {key.hex()}', {'ready': True})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'RX ' + wire.hex(), {'received': 0, 'requests': 0})
    rotated_key = bytes(range(128, 128 + size))
    rotated_group = RNS.Destination(owner, RNS.Destination.OUT, RNS.Destination.GROUP, 'trailmate', 'linux-acceptance')
    assert rotated_group.hash == group.hash
    rotated_group.load_private_key(rotated_key)
    item = case(prefix + 'rotation_rejects_previous_key', group, key)
    add(item, 'RX ' + wire.hex(), accepted(message))
    add(item, 'PEER - 0', {})
    add(item, 'RX ' + wire.hex(), {'received': 1, 'requests': 1, 'pending': 1})
    add(item, f'ROTATE {group.hash.hex()} {rotated_key.hex()}', {'ready': True})
    add(item, 'PEER ' + author.get_public_key().hex() + ' 0', {})
    add(item, 'TICK 1100', {'received': 1, 'requests': 1, 'pending': 0, 'sends': 0})
    add(item, 'RX ' + wire.hex(), {'received': 1, 'requests': 1, 'pending': 0})
    add(item, 'OUT ' + b'rotated'.hex(), {'out_ok': True}, (rotated_group, 'rotated', group))

with tempfile.TemporaryDirectory(prefix='rns-linux-groups-') as temporary:
    root = temporary
    command = [args.probe, root]
    if args.wsl_distribution:
        root = '/mnt/' + temporary[0].lower() + temporary[2:].replace('\\', '/')
        command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
                   'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe, root]
    result = subprocess.run(command, input=''.join(step['command'] + '\n' for step in steps),
                            text=True, encoding='utf-8', errors='replace', capture_output=True)
Path(args.output).with_suffix('.stderr.log').write_text(result.stderr, encoding='utf-8')
assert result.returncode == 0, result.stderr
lines = result.stdout.splitlines()
assert len(lines) == len(steps) + 1, (len(lines), len(steps), result.stdout[-1000:])
_, native_public, native_destination = lines[0].split()
RNS.Identity.remember(bytes(32), bytes.fromhex(native_destination), bytes.fromhex(native_public))
for step, line in zip(steps, lines[1:]):
    values = line.split()
    observed = {}
    if values[0] == 'CONFIG':
        observed['ready'] = values[1] == '1'
    elif values[0] == 'STATE':
        observed = dict(zip(('handled', 'received', 'requests', 'sends', 'pending', 'rejected'),
                            map(int, values[1:7])))
        observed.update(text='' if values[7] == '-' else bytes.fromhex(values[7]).decode(),
                        destination=values[8], hash=values[9], encrypted=values[10] == '1',
                        unverified=values[11] == '1', to=int(values[12]))
    elif values[0] == 'OUT':
        observed['out_ok'] = values[1] == '1'
        if observed['out_ok'] and step['outgoing']:
            group, text, *previous = step['outgoing']
            wire = RNS.Packet(None, bytes.fromhex(values[2]))
            assert wire.unpack()
            plain = group.decrypt(wire.data)
            decoded = LXMF.LXMessage.unpack_from_bytes(group.hash + plain)
            observed['official_valid'] = bool(decoded.signature_validated and decoded.hash.hex() == values[3]
                                              and decoded.content.decode() == text and wire.destination_hash == group.hash
                                              and wire.destination_type == RNS.Destination.GROUP)
            step['expected']['official_valid'] = True
            if previous:
                observed['old_key_rejected'] = previous[0].decrypt(wire.data) is None
                step['expected']['old_key_rejected'] = True
    ok = all(observed.get(key) == value for key, value in step['expected'].items())
    step['case']['compatible'] &= ok
    step['observed'] = observed
    step['compatible'] = ok
    if not ok:
        print(step['case']['name'], step['command'][:50], step['expected'], observed)
clean = not any(marker in result.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
for item in cases:
    item['steps'] = [{key: value for key, value in step.items() if key not in ('case', 'outgoing')}
                     for step in item['steps']]
report = {'source_revision': args.source_revision,
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'native_exit': result.returncode, 'sanitizer_clean': clean, 'compatible': sum(item['compatible'] for item in cases),
          'total': len(cases), 'scope': 'Actual Linux GROUP receive/authenticate/materialise, bounded author deferral, commit, and signed Token send. Official RNS/LXMF wire oracle. Keys, peer resolver, author request, inbox acceptance and final carrier dispatch are collaborators; no full worker/socket/UI or durable-store certification.',
          'cases': cases}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'sanitizer_clean')}))
raise SystemExit(0 if clean and all(item['compatible'] for item in cases) else 1)
