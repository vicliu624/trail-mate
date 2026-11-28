"""Official RNS GROUP packets through the actual extracted ESP GROUP branches."""
import argparse
import importlib.metadata
import json
from pathlib import Path
import subprocess

import LXMF
import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
args = parser.parse_args()
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
owner = RNS.Identity(create_keys=False)
assert owner.load_private_key(bytes(range(64, 128)))
cases = []
groups = {}
for key_size in (32, 64):
    key = bytes(range(key_size))  # Public test seeds only.
    group = RNS.Destination(owner, RNS.Destination.OUT, RNS.Destination.GROUP, 'trailmate', 'acceptance')
    group.load_private_key(key)
    message = LXMF.LXMessage(group, source, content='Confidential GROUP acceptance', title='Reference')
    message.timestamp = 1794441600.0
    message.defer_stamp = True
    message.pack()
    tail = message.packed[16:]
    packet = RNS.Packet(group, tail)
    packet.pack()
    groups[key_size] = (group, message)
    def add(name, operation, selected_key, data, valid):
        cases.append({'name': f'{key_size}_{name}', 'operation': operation, 'key': selected_key,
                      'destination': group.hash, 'data': data, 'expected': valid,
                      'tail': tail, 'size': key_size})
    add('incoming', 'decrypt', key, packet.raw, True)
    add('outgoing', 'encrypt', key, message.packed[96:], True)
    add('missing_key_receive', 'decrypt', b'', packet.raw, False)
    add('missing_key_send', 'encrypt', b'', message.packed[96:], False)
    add('invalid_key_length', 'decrypt', key[:16], packet.raw, False)
    add('unconfigured', 'unconfigured', key, packet.raw, False)
    add('wrong_key', 'decrypt', bytes(range(128, 128 + key_size)), packet.raw, False)
    add('plaintext', 'decrypt', key, packet.raw[:19] + tail, False)
    add('tampered', 'decrypt', key, packet.raw[:-1] + bytes([packet.raw[-1] ^ 1]), False)
    add('truncated', 'decrypt', key, packet.raw[:35], False)
request = ''.join(f"{c['operation']} {c['key'].hex() or '-'} {c['destination'].hex()} {source.hash.hex()} "
                  f"{bytes(range(32, 64)).hex()} {c['data'].hex()}\n" for c in cases)
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
process = subprocess.run(command, input=request, text=True, encoding='utf-8', errors='replace', capture_output=True, check=True)
Path(args.output + '.stderr.log').write_text(process.stderr, encoding='utf-8')
lines = process.stdout.splitlines()
assert len(lines) == len(cases), process.stderr
results = []
for case, line in zip(cases, lines):
    values = line.split()
    accepted = values[0] == '1'
    compatible = accepted == case['expected']
    if accepted and case['operation'] == 'encrypt':
        wire = bytes.fromhex(values[1])
        packet = RNS.Packet(None, wire)
        assert packet.unpack()
        group, message = groups[case['size']]
        plaintext = group.decrypt(packet.data)
        decoded = LXMF.LXMessage.unpack_from_bytes(group.hash + plaintext)
        compatible &= packet.destination_type == RNS.Destination.GROUP and packet.destination_hash == group.hash
        compatible &= decoded.signature_validated and decoded.hash == message.hash == bytes.fromhex(values[2])
        compatible &= plaintext == case['tail'] and b'Confidential GROUP acceptance' not in wire
    elif accepted:
        compatible &= bytes.fromhex(values[1]) == case['tail']
    results.append({'name': case['name'], 'expected_accept': case['expected'], 'accepted': accepted, 'compatible': compatible})
report = {'source_revision': args.source_revision,
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'scope': 'Actual ESP GROUP send method and receive branch, real shared software AES; final application callback and platform I/O are collaborators. Not full ESP ingress, durable inbox, GUI or hardware acceptance.',
          'compatible': sum(c['compatible'] for c in results), 'total': len(results), 'cases': results}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: value for key, value in report.items() if key != 'cases'}, indent=2))
raise SystemExit(0 if all(c['compatible'] for c in results) else 1)
