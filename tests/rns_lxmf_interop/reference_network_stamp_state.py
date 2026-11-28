"""Source-bound local policy checks for the bounded network state owner."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'output'):
    parser.add_argument('--'+name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
               'ASAN_OPTIONS='+environment['ASAN_OPTIONS'], 'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'], *command]
run = subprocess.run(command, env=environment, text=True, encoding='utf-8', errors='replace', capture_output=True)
assert run.returncode == 0, run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert len(observed) == 1 and observed[0]['checks'] >= 80 and observed[0]['aggregate_bytes'] <= 8192
after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision, invocation=[sys.executable, *sys.argv],
    source_sha256=before, source_stable=before == after, binary_sha256=binary_hash,
    binary_stable=binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(), native_exit=run.returncode,
    state=observed[0], sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    scope='Isolated local bounded-state policy only:32 live PR destination+tag guards,60s TTL/full refusal;16 material/policy-bound verified network-cost entries,10min TTL/oldest eviction. Tests are native state transitions, not an official peer/session acceptance comparison and not upstream16000-tag capacity equivalence. Caller must enforce stamp/context and fresh accepted route before observation; LR incarnation/replay ownership remains with the existing session layer.')
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr, encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'state', 'source_stable', 'binary_stable', 'sanitizer_diagnostics_absent')}))
assert report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
