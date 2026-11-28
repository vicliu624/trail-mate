"""Independent RNS MTU/PKCS7 boundary cases for the actual ESP GROUP method."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess

import LXMF
import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--source-manifest', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--source-revision', required=True)
args = parser.parse_args()
RNS.loglevel = RNS.LOG_ERROR
manifest = json.loads(Path(args.source_manifest).read_text(encoding='utf-8-sig'))
binary_hash = hashlib.sha256(Path(args.probe_local_file).read_bytes()).hexdigest()
assert binary_hash == manifest['probe_sha256']['group_adapter_probe']
author, owner = RNS.Identity(create_keys=False), RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
assert owner.load_private_key(bytes(range(64, 128)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
cases = []
groups = {}
for key_size in (32, 64):
    key = bytes(range(key_size))
    group = RNS.Destination(owner, RNS.Destination.OUT, RNS.Destination.GROUP, 'trailmate', 'acceptance')
    group.load_private_key(key)
    groups[key_size] = group
    samples = [(f'ascii_{length}', 'x' * length) for length in [0, 1, 15, 16, 17, 31, 32, 254, 255, 256, *range(320, 351), 400, 480, 500]]
    samples += [(f'utf8_{length}', '中' * length) for length in (105, 110, 111, 112, 115)]
    for name, content in samples:
        message = LXMF.LXMessage(group, source, title='', content=content)
        message.timestamp = 1794441600.0
        message.defer_stamp = True
        message.pack()
        reference = RNS.Packet(group, message.packed[16:])
        accepted = True
        try:
            reference.pack()
        except IOError as error:
            assert 'exceeds MTU' in str(error)
            accepted = False
        cases.append({'name': f'{key_size}_{name}', 'key_size': key_size, 'destination': group.hash.hex(),
                      'key': key.hex(), 'payload': message.packed[96:].hex(), 'tail': message.packed[16:].hex(),
                      'content_bytes': len(content.encode('utf-8')), 'expected_accept': accepted,
                      'expected_hash': message.hash.hex(), 'reference_wire_size': len(reference.raw)})
inputs = ''.join(f"encrypt {c['key']} {c['destination']} {source.hash.hex()} {bytes(range(32, 64)).hex()} {c['payload']}\n" for c in cases)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
native = subprocess.run(command, input=inputs.encode('utf-8'), capture_output=True)
stderr = native.stderr.decode('utf-8', errors='replace')
Path(args.output).with_suffix('.stderr.log').write_text(stderr, encoding='utf-8')
lines = native.stdout.decode('utf-8').splitlines()
assert native.returncode == 0 and len(lines) == len(cases), stderr
for case, line in zip(cases, lines):
    parts = line.split()
    observed = parts[0] == '1'
    match = observed == case['expected_accept']
    case['observed_accept'] = observed
    if observed:
        wire = bytes.fromhex(parts[1])
        packet = RNS.Packet(None, wire)
        assert packet.unpack()
        tail = groups[case['key_size']].decrypt(packet.data)
        message = LXMF.LXMessage.unpack_from_bytes(packet.destination_hash + tail)
        match &= (len(wire) <= RNS.Reticulum.MTU and len(wire) == case['reference_wire_size']
                  and packet.destination_type == RNS.Destination.GROUP
                  and packet.destination_hash.hex() == case['destination']
                  and tail.hex() == case['tail'] and message.signature_validated
                  and message.hash.hex() == case['expected_hash'] == parts[2])
        case['observed_wire_size'] = len(wire)
    case['compatible'] = bool(match)
clean = not any(x in stderr for x in ('ERROR: AddressSanitizer', 'runtime error:', 'LeakSanitizer', 'AddressSanitizer:DEADLYSIGNAL'))
report = {'source_revision': args.source_revision, 'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'source_manifest': manifest, 'probe_sha256': binary_hash, 'native_exit': native.returncode,
          'sanitizer_clean': clean, 'compatible': sum(c['compatible'] for c in cases), 'total': len(cases),
          'scope': 'Actual extracted ESP GROUP send method with real software AES and OpenSSL signing; independent official Packet.pack MTU boundary plus decryption/signature/hash checks. Does not certify GUI byte limits/error wording, full ingress, NVS lifecycle or hardware.',
          'cases': cases}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
limits = {str(size): {'max_accepted_content_bytes': max(c['content_bytes'] for c in cases if c['key_size'] == size and c['observed_accept']),
                      'max_accepted_wire_bytes': max(c.get('observed_wire_size', 0) for c in cases if c['key_size'] == size)} for size in groups}
print(json.dumps({'compatible': report['compatible'], 'total': report['total'], 'native_exit': native.returncode,
                  'sanitizer_clean': clean, 'sample_limits': limits}))
raise SystemExit(0 if clean and all(c['compatible'] for c in cases) else 1)
