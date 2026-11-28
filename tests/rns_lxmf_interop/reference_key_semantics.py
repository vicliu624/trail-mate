"""Independent Python map-key equality/hashability controls for the pending reader fix."""
import argparse
import hashlib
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
prefix = destination.hash + source.hash
first_three = mp.packb(1.5) + mp.packb(b'Title') + mp.packb(b'Body')
nan1 = b'\xcb' + bytes.fromhex('7ff8000000000001')
nan2 = b'\xcb' + bytes.fromhex('7ff8000000000002')
key_pairs = [
    ('bool_integer_duplicate', mp.packb(True), mp.packb(1), False),
    ('bool_float_duplicate', mp.packb(True), mp.packb(1.0), False),
    ('negative_zero_integer_duplicate', mp.packb(-0.0), mp.packb(0), False),
    ('false_negative_zero_duplicate', mp.packb(False), mp.packb(-0.0), False),
    ('large_integer_float_distinct', mp.packb(2**53 + 1), mp.packb(float(2**53)), True),
    ('large_negative_float_distinct', mp.packb(-(2**53 + 1)), mp.packb(float(-(2**53))), True),
    ('uint64_max_float_distinct', mp.packb(2**64 - 1), mp.packb(float(2**64)), True),
    ('uint64_exact_float_duplicate', mp.packb(2**63), mp.packb(float(2**63)), False),
    ('identical_nan_keys_distinct', nan1, nan1, True),
    ('different_nan_keys_distinct', nan1, nan2, True),
    ('extension_duplicate', mp.packb(mp.Ext(42, b'x')), mp.packb(mp.Ext(42, b'x')), False),
    ('extension_type_distinct', mp.packb(mp.Ext(42, b'x')), mp.packb(mp.Ext(43, b'x')), True),
    ('binary_string_distinct', mp.packb(b'key'), mp.packb('key'), True),
    ('nested_array_key_distinct', mp.packb([1, [b'a']]), mp.packb([1, ['a']]), True),
    # Upstream's list-to-tuple branch assigns equal array keys without its
    # primitive duplicate check; the canonical fifth-field domain must reflect
    # the resulting dictionary. Record this behavior rather than assuming it.
    ('identical_array_keys_upstream_last_wins', mp.packb([1, 2]), mp.packb([1, 2]), True),
    ('equal_numeric_array_keys_upstream_last_wins', mp.packb([1]), mp.packb([True]), True),
    ('array_containing_map_unhashable', mp.packb([{}]), mp.packb('other'), False),
    ('nil_duplicate', mp.packb(None), mp.packb(None), False),
]
cases = []
for name, key1, key2, expected in key_pairs:
    raw_four = b'\x94' + first_three + b'\x82' + key1 + mp.packb('first') + key2 + mp.packb('second')
    for length in (4, 5):
        payload = raw_four if length == 4 else b'\x95' + raw_four[1:] + b'\xc0'
        try:
            unpacked = mp.unpackb(payload)
            assert expected, name
            signed_payload = payload if length == 4 else mp.packb(unpacked[:4])
        except (mp.UnpackException, TypeError):
            assert not expected, name
            signed_payload = raw_four
        digest = RNS.Identity.full_hash(prefix + signed_payload)
        wire = prefix + author.sign(prefix + signed_payload + digest) + payload
        reference_error = None
        try:
            reference = LXMF.LXMessage.unpack_from_bytes(wire)
            reference_accepts = reference.signature_validated
            reference_hash = reference.hash.hex()
        except Exception as error:
            reference_accepts = False
            reference_hash = None
            reference_error = type(error).__name__
        assert reference_accepts == expected, (name, reference_error)
        cases.append({'name': f'{name}_{length}', 'wire': wire.hex(), 'upstream_accepts': reference_accepts,
                      'upstream_hash': reference_hash, 'upstream_error': reference_error})
binary_hash_before = hashlib.sha256(Path(args.probe_local_file).read_bytes()).hexdigest()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
inputs = ''.join(author.get_public_key()[32:].hex() + ' ' + case['wire'] + '\n' for case in cases)
native = subprocess.run(command, input=inputs, text=True, encoding='utf-8', errors='replace', capture_output=True)
Path(args.output).with_suffix('.stderr.log').write_text(native.stderr, encoding='utf-8')
assert native.returncode == 0, native.stderr
outputs = [json.loads(line) for line in native.stdout.splitlines() if line.startswith('{')]
assert len(outputs) == len(cases)
for case, observed in zip(cases, outputs):
    case['native'] = observed
    case['compatible'] = observed['signature_valid'] == case['upstream_accepts']
    if case['upstream_accepts'] and observed['signature_valid']:
        case['compatible'] &= observed['hash'] == case['upstream_hash']
binary_hash_after = hashlib.sha256(Path(args.probe_local_file).read_bytes()).hexdigest()
assert binary_hash_before == binary_hash_after, 'Shared probe changed during replay; discard result'
clean = not any(marker in native.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
report = {'source_revision': args.source_revision, 'probe_sha256': binary_hash_after,
          'probe_exit': native.returncode, 'compatible': sum(case['compatible'] for case in cases),
          'total': len(cases), 'sanitizer_clean': clean, 'cases': cases,
          'scope': 'Shared production LXM parser/signature-domain with OpenSSL verifier. Official key semantics, no full carrier ingress or device claim.'}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('probe_exit', 'compatible', 'total', 'probe_sha256', 'sanitizer_clean')}))
for case in cases:
    if not case['compatible']:
        print(case['name'], 'upstream=' + str(case['upstream_accepts']), 'native=' + str(case['native']['signature_valid']))
raise SystemExit(0 if clean and all(case['compatible'] for case in cases) else 1)
