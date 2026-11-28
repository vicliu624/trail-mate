"""Official encrypted PN get responses through complete actual ESP consumer."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import struct
import sys

import LXMF
import RNS
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--expect-unsafe-baseline', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary = Path(args.probe_local_file)
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text())
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe, '--pn']
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
author = RNS.Identity(create_keys=False)
recipient = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
assert recipient.load_private_key(bytes(range(0x40, 0x60)) + bytes(range(0xa0, 0xc0)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
# Explicit current-key, no-ratchet fixture; avoid requiring a live RNS daemon.
RNS.Identity.known_ratchets[destination.hash] = None
RNS.loglevel = RNS.LOG_ERROR

def message(text, fields=None):
    item = LXMF.LXMessage(destination, source, text, fields=fields or {}, desired_method=LXMF.LXMessage.PROPAGATED)
    item.pack()
    encrypted = umsgpack.unpackb(item.propagation_packed)[1][0]
    assert encrypted[:16] == destination.hash
    assert recipient.decrypt(encrypted[16:]) == item.packed[16:]
    return encrypted

small = message('small PN inbox text')
large = message('large optional field with useful small text', {0x70: bytes(32000)})
corrupt = small[:-1] + bytes([small[-1] ^ 1])
# A legal sub-64-KiB stamped wire can expand beyond 64 KiB when upstream
# canonicalisation promotes its float32 optional-field values to float64.
raw = b'\x95\x01\xc4\x00' + umsgpack.packb(b'canonical expansion') + b'\x81\x70\xdc' + struct.pack('>H', 8000)
raw += (b'\xca' + struct.pack('>f', 1.25)) * 8000 + b'\xc0'
canonical = umsgpack.packb(umsgpack.unpackb(raw)[:4])
assert len(raw) < 65536 < len(canonical)
domain = destination.hash + source.hash + canonical
expanded_wire = destination.hash + source.hash + author.sign(domain + RNS.Identity.full_hash(domain)) + raw
assert LXMF.LXMessage.unpack_from_bytes(expanded_wire).signature_validated
expanded = destination.hash + destination.encrypt(expanded_wire[16:])
vectors = [('small', umsgpack.packb([small]), 1),
           ('large_optional', umsgpack.packb([large]), 1),
           ('canonical_expansion', umsgpack.packb([expanded]), 1),
           ('replayed_batch', umsgpack.packb([small, small]), 2),
           ('partial_batch', umsgpack.packb([small, corrupt]), 1),
           ('bad_ciphertext', umsgpack.packb([corrupt]), 0),
           ('truncated_list', umsgpack.packb([small])[:-1], 0),
           ('trailing_bytes', umsgpack.packb([small]) + b'\0', 0)]
cases = []
for name, response, expected_queue in vectors:
    for operation in ('hold', 'persist', 'reject'):
        result = subprocess.run([*command, '0'], input=f'{author.get_public_key().hex()} {response.hex()} {operation}\n',
            text=True, encoding='utf-8', errors='replace', capture_output=True)
        values = result.stdout.split()
        compatible = result.returncode == 0 and len(values) == 10 and int(values[0]) == expected_queue and values[7] == '0' and values[9] == '0'
        if compatible and operation != 'persist':
            compatible &= values[3:5] == ['0', '0']
        elif compatible:
            expected_haves = 1 if expected_queue else 0
            compatible &= values[3:5] == [str(expected_haves), str(expected_haves)]
        cases.append({'name': name + '_' + operation, 'native_exit': result.returncode, 'observed': values,
                      'compatible': bool(compatible), 'stderr': result.stderr})
        if operation != 'hold' or not expected_queue or result.returncode or len(values) != 10:
            continue
        for failure in range(1, int(values[6]) + 1):
            fault = subprocess.run([*command, str(failure)], input=f'{author.get_public_key().hex()} {response.hex()} hold\n',
                text=True, encoding='utf-8', errors='replace', capture_output=True)
            observed = fault.stdout.split()
            partial = len(umsgpack.unpackb(response)) > 1
            clean = (fault.returncode == 0 and len(observed) == 10
                     and int(observed[0]) <= expected_queue and (partial or observed[0] == '0')
                     and int(observed[2]) <= int(observed[0]) and observed[3:5] == ['0', '0']
                     and observed[5] == '0' and observed[7] == '0' and observed[9] == '0')
            cases.append({'name': name + '_fault_' + str(failure), 'fault': failure, 'native_exit': fault.returncode,
                          'observed': observed, 'compatible': bool(clean), 'stderr': fault.stderr,
                          'prior_valid_message_allowed': partial, 'input_owner_bytes': len(response),
                          'combined_heap_peak': len(response) + int(observed[8]) if len(observed) == 10 else None})
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'source_manifest': manifest,
    'source_stable': before == after, 'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before,
    'invocation': [sys.executable, *sys.argv], 'native_command': command,
    'total': len(cases), 'compatible': sum(case['compatible'] for case in cases), 'cases': cases,
    'scope': 'Actual PN pending-response and decrypt/accept consumers. Network send and business commit callback are explicit ports; G03 independently accepts persistence/proof behavior.'}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('total', 'compatible', 'source_stable', 'binary_stable')}))
assert before == after and binary_before == sha(binary)
assert (report['compatible'] < report['total']) if args.expect_unsafe_baseline else all(case['compatible'] for case in cases)
