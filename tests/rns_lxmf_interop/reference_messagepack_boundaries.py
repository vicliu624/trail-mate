"""Independent malformed-map and extra-element LXM parser differential."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import struct
import subprocess

import LXMF
import RNS
from RNS.vendor import umsgpack as mp

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
RNS.loglevel = RNS.LOG_ERROR
author = RNS.Identity(create_keys=False)
recipient = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
assert recipient.load_private_key(bytes(range(64, 128)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.Identity.remember(bytes(32), destination.hash, recipient.get_public_key())

def mapping(entries):
    assert len(entries) < 16
    return bytes([0x80 | len(entries)]) + b''.join(key + value for key, value in entries)

optional = mp.packb(0x7fff)
duplicate = mapping([(optional, mp.packb('first')), (optional, mp.packb('second'))])
numeric_duplicate = mapping([(mp.packb(32767), mp.packb('first')),
                             (b'\xcb' + struct.pack('>d', 32767.0), mp.packb('second'))])
nested_duplicate = mapping([(optional, mapping([(mp.packb('key'), mp.packb(1)),
                                               (mp.packb('key'), mp.packb(2))]))])
unhashable = mapping([(b'\x80', mp.packb('value'))])
invalid_utf8 = mapping([(optional, b'\xa2\xc0\x80')])
distinct = mapping([(mp.packb('key'), mp.packb(1)), (mp.packb(b'key'), mp.packb(2))])
array_key = mapping([(mp.packb([1, 2]), mp.packb('value'))])
fields_cases = [('empty', b'\x80'), ('distinct_bin_string_keys', distinct), ('array_key', array_key),
                ('duplicate_key', duplicate), ('numeric_equivalent_duplicate', numeric_duplicate),
                ('nested_duplicate_key', nested_duplicate), ('unhashable_map_key', unhashable),
                ('invalid_utf8_optional_string', invalid_utf8)]
prefix = destination.hash + source.hash
first_three = mp.packb(1.5) + mp.packb(b'Title') + mp.packb(b'Body')
cases = []
for name, fields in fields_cases:
    raw_four = b'\x94' + first_three + fields
    digest = RNS.Identity.full_hash(prefix + raw_four)
    signature = author.sign(prefix + raw_four + digest)
    for length in (4, 5):
        payload = raw_four if length == 4 else b'\x95' + raw_four[1:] + b'\xc0'
        wire = prefix + signature + payload
        reference_error = None
        try:
            reference = LXMF.LXMessage.unpack_from_bytes(wire)
            reference_accepts = reference.signature_validated
            reference_hash = reference.hash.hex()
        except Exception as error:
            reference_accepts = False
            reference_hash = None
            reference_error = type(error).__name__
        cases.append({'name': f'{name}_{length}', 'wire': wire.hex(),
                      'upstream_accepts': reference_accepts, 'upstream_error': reference_error,
                      'upstream_hash': reference_hash})

raw_four = b'\x94' + first_three + b'\x80'
digest = RNS.Identity.full_hash(prefix + raw_four)
signature = author.sign(prefix + raw_four + digest)
for tail in ([None, {'future': 1}], [None, {'future': 1}, [2, 3]]):
    payload = bytes([0x90 | (4 + len(tail))]) + raw_four[1:] + b''.join(mp.packb(value) for value in tail)
    wire = prefix + signature + payload
    reference = LXMF.LXMessage.unpack_from_bytes(wire)
    assert reference.signature_validated
    cases.append({'name': f'upstream_extra_elements_{4 + len(tail)}', 'wire': wire.hex(),
                  'upstream_accepts': True, 'upstream_error': None, 'upstream_hash': reference.hash.hex()})

input_text = ''.join(author.get_public_key()[32:].hex() + ' ' + case['wire'] + '\n' for case in cases)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
native = subprocess.run(command, input=input_text, text=True, encoding='utf-8', errors='replace', capture_output=True)
Path(args.output).with_suffix('.stderr.log').write_text(native.stderr, encoding='utf-8')
assert native.returncode == 0, native.stderr
outputs = [json.loads(line) for line in native.stdout.splitlines() if line.startswith('{')]
assert len(outputs) == len(cases)
for case, output in zip(cases, outputs):
    case['native'] = output
    case['compatible'] = output['signature_valid'] == case['upstream_accepts']
    if case['upstream_accepts'] and output['signature_valid']:
        case['compatible'] &= output['hash'] == case['upstream_hash']
report = {'source_revision': args.source_revision, 'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'probe_sha256': hashlib.sha256(Path(args.probe_local_file).read_bytes()).hexdigest(),
          'probe_exit': native.returncode, 'compatible': sum(case['compatible'] for case in cases),
          'total': len(cases), 'cases': cases,
          'scope': 'Actual production LXM parse/signature-domain probe; OpenSSL verifier, no full ingress, business commit, carrier or device evidence.'}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('probe_exit', 'compatible', 'total', 'probe_sha256')}))
for case in cases:
    if not case['compatible']:
        print(case['name'], 'upstream=' + str(case['upstream_accepts']),
              'error=' + str(case['upstream_error']), 'native=' + str(case['native']['signature_valid']))
raise SystemExit(0 if all(case['compatible'] for case in cases) else 1)
