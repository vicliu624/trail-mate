"""Exercise bounded native generation and validate products with official RNS."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import sys

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey
from RNS import Stamps

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'output'):
    parser.add_argument('--'+name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
cases = []
for kind, size in (('announce', 90), ('path', 32), ('link', 48)):
    material = bytes(range(size))
    costs = [0, 1, 1.5, 2.25, 8]
    if kind == 'path': costs += [15.8]
    if kind == 'link': costs += [12.5]
    for cost in costs:
        cases.append(dict(kind=kind, material=material.hex(), cost_fp=Stamps.cost_to_fp(cost)))
environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
               'ASAN_OPTIONS='+environment['ASAN_OPTIONS'], 'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'], *command]
run = subprocess.run(command, env=environment,
    input='\n'.join(f"{case['kind']} {case['material']} {case['cost_fp']}" for case in cases)+'\n',
    text=True, encoding='utf-8', errors='replace', capture_output=True)
assert run.returncode == 0, run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
state = observed.pop(0)
assert state['kind'] == 'state' and state['checks'] >= 28 and state['job_storage_bytes'] <= 2048
assert len(observed) == len(cases)
for case, actual in zip(cases, observed):
    assert all(actual[key] == value for key, value in case.items())
    material, stamp = bytes.fromhex(case['material']), bytes.fromhex(actual['stamp'])
    expected_value = round(Stamps.stamp_value(material, stamp)*256)
    valid = Stamps.stamp_valid(stamp, case['cost_fp']/256, material)
    paired = True
    if case['kind'] == 'link':
        private = X25519PrivateKey.from_private_bytes(bytes.fromhex(actual['private_key']))
        paired = private.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw) == stamp
    case.update(observed=actual, compatible=bool(valid and paired and actual['value_fp'] == expected_value))
after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision, invocation=[sys.executable, *sys.argv],
    oracle=importlib.metadata.version('rns'), source_sha256=before, source_stable=before == after,
    binary_sha256=binary_hash, binary_stable=binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(),
    native_exit=run.returncode, compatible=sum(case['compatible'] for case in cases), total=len(cases),
    state=state, sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    scope='New isolated four-slot native jobs only. Actual native search products are verified by official RNS stamp_valid/stamp_value and X25519 pair derivation. Deterministic RNG is a test port; the clock is driven synthetically. Includes PR15.8 and LR12.5 products, but no default destination25 latency, ESP timing, persistence, live endpoint, retry/floor or bound-session acceptance claim.', cases=cases)
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr, encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'state', 'source_stable', 'binary_stable', 'sanitizer_diagnostics_absent')}))
assert all(case['compatible'] for case in cases) and report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
