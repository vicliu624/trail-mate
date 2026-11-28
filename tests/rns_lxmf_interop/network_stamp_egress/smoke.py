"""Record native invariants/cold-proof cases without accepting whole G01."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--build', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
root, build, output = args.root.resolve(), args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
manifest = json.loads((build / 'esp/generation_manifest.json').read_text())
paths = {root / name for name in manifest['source_sha256']}
paths.add(Path(__file__).resolve())
deps = subprocess.run(['ninja', '-C', str(build / 'build'), '-t', 'deps'], capture_output=True, check=True, text=True)
(output / 'compiler-dependencies.txt').write_text(deps.stdout, encoding='utf-8')
for line in deps.stdout.splitlines():
    if line.startswith('    '):
        path = Path(line.strip())
        if path.is_file() and path.is_relative_to(root) and not path.is_relative_to(build): paths.add(path)

def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
before = {path.relative_to(root).as_posix(): digest(path) for path in sorted(paths)}
for name, value in manifest['source_sha256'].items(): assert before[name] == value, name
environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
runs = []

def run(name, target, *arguments):
    binary = build / 'build' / target
    binary_hash = digest(binary)
    child = subprocess.run([str(binary), *map(str, arguments)], capture_output=True, env=environment)
    (output / f'{name}.stdout.log').write_bytes(child.stdout)
    (output / f'{name}.stderr.log').write_bytes(child.stderr)
    record = {'name': name, 'command': [str(binary), *map(str, arguments)], 'exit': child.returncode,
              'binary_sha256': binary_hash, 'binary_stable': digest(binary) == binary_hash,
              'stdout': child.stdout.decode(errors='replace'), 'stderr_empty': not child.stderr}
    runs.append(record)
    assert child.returncode == 0 and record['binary_stable'], record
    assert not any(marker in child.stderr for marker in (b'AddressSanitizer', b'LeakSanitizer', b'runtime error:')), record

run('owner', 'network_stamp_egress_owner')
run('esp', 'network_stamp_actual_esp', output / 'esp-emitted-frames.json')
run('linux_announce_radio', 'network_stamp_linux_announce', output / 'linux-announce-frame.json')
run('linux_links_calls', 'network_stamp_linux_links')
run('default_cadence', 'network_stamp_cadence')
store = output / 'proof-store'
run('proof_write', 'network_stamp_egress_owner', '--write', store)
run('proof_cold_read', 'network_stamp_egress_owner', '--read', store)
record_file = store / '0.proof'
original = record_file.read_bytes()
assert len(original) == 64
material = bytes(range(1, 91))
invalid = {'empty': b'', 'truncated63': original[:63], 'oversized65': original + b'\0'}
bad = bytearray(original); bad[56] ^= 1; invalid['checksum'] = bytes(bad)
bad = bytearray(original); bad[4] ^= 1; bad[56:] = hashlib.sha256(bad[:56]).digest()[:8]; invalid['material'] = bytes(bad)
bad = bytearray(original); bad[50:52] = (575).to_bytes(2, 'big'); bad[56:] = hashlib.sha256(bad[:56]).digest()[:8]; invalid['target'] = bytes(bad)
counter = 0
while True:
    proof = counter.to_bytes(14, 'big')
    # Every digest with its top bit set is insufficient for cost2.25. This
    # creates a checksum-consistent bad proof, not merely a corrupt record.
    if hashlib.sha256(material + proof).digest()[0] & 0x80: break
    counter += 1
bad = bytearray(original); bad[36:50] = proof; bad[56:] = hashlib.sha256(bad[:56]).digest()[:8]; invalid['insufficient_proof'] = bytes(bad)
for name, data in invalid.items():
    record_file.write_bytes(data)
    run('proof_invalid_' + name, 'network_stamp_egress_owner', '--read-invalid', store)
record_file.write_bytes(original)
run('proof_restored_read', 'network_stamp_egress_owner', '--read', store)
after = {name: digest(root / name) for name in before}
report = {'scope': __doc__, 'status': 'owner component evidence; independent final acceptance remains open',
          'source_sha256': before, 'source_stable': before == after,
          'generation_manifest_sha256': digest(build / 'esp/generation_manifest.json'),
          'compiler_dependencies_sha256': digest(output / 'compiler-dependencies.txt'),
          'invalid_public_proof_cases': list(invalid), 'runs': runs}
(output / 'native-receipt.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({'runs': len(runs), 'all_native_zero': all(item['exit'] == 0 for item in runs),
                  'source_files': len(before), 'source_stable': report['source_stable']}))
assert report['source_stable']
