"""Replay preserved official corpus through borrowed and legacy payload parsers."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--corpus', required=True, action='append')
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary = Path(args.probe_local_file)
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text(encoding='utf-8'))
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe, '--payload-lines']
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
inputs, corpus_hashes = [], {}
for filename in args.corpus:
    path = Path(filename)
    corpus_hashes[str(path.resolve())] = sha(path)
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    for case in data['cases']:
        wire = bytes.fromhex(case['wire'])
        inputs.append((case['name'], wire[96:]))
result = subprocess.run(command, input=''.join(payload.hex() + '\n' for _, payload in inputs),
                        text=True, encoding='utf-8', errors='replace', capture_output=True)
lines = result.stdout.splitlines()
cases = []
for (name, payload), line in zip(inputs, lines):
    values = line.split()
    cases.append({'name': name, 'payload_sha256': hashlib.sha256(payload).hexdigest(),
                  'parsed': values[0] == '1', 'legacy_equivalent': len(values) == 2 and values[1] == '1'})
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'invocation': [sys.executable, *sys.argv],
          'native_command': command, 'native_exit': result.returncode,
          'source_manifest': manifest, 'source_stable': before == after,
          'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before,
          'corpus_sha256': corpus_hashes, 'total': len(inputs),
          'equivalent': sum(case['legacy_equivalent'] for case in cases),
          'cases': cases, 'stderr': result.stderr,
          'scope': 'Borrowed payload/component parity only; complete consumer integration is not accepted.'}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'total', 'equivalent', 'source_stable', 'binary_stable')}))
assert result.returncode == 0 and len(lines) == len(inputs)
assert before == after and binary_before == sha(binary)
assert all(case['legacy_equivalent'] for case in cases)
