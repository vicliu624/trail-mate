"""Run platform entry coverage and retain exact current-source evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file')
parser.add_argument('--generation-manifest', required=True)
parser.add_argument('--source-revision')
parser.add_argument('--output', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary = Path(args.probe_local_file or args.probe)
manifest_path = Path(args.generation_manifest)
manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
before = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256'], 'Source changed since extraction; rebuild first'
for name, expected in manifest['generated_files_sha256'].items():
    assert hashlib.sha256((manifest_path.parent / name).read_bytes()).hexdigest() == expected, name
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
revision = args.source_revision or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
native = subprocess.run(command, cwd=root, text=True, encoding='utf-8', errors='replace', capture_output=True)
cases = [json.loads(line) for line in native.stdout.splitlines() if line.startswith('{')]
total = re.search(r'TOTAL (\d+) FAILURES (\d+)', native.stdout)
report = {
    'source_revision': revision, 'source_manifest': manifest,
    'invocation': [sys.executable, *sys.argv], 'native_command': command, 'native_exit': native.returncode,
    'probe_sha256': binary_before,
    'binary_stable': binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(),
    'source_stable': before == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in before},
    'sanitizer_clean': not any(value in native.stderr for value in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    'total': len(cases), 'compatible': sum(bool(case['compatible']) for case in cases),
    'case_count_valid': bool(total) and int(total[1]) == len(cases) and int(total[2]) == sum(not case['compatible'] for case in cases),
    'cases': cases, 'native_stdout': native.stdout, 'native_stderr': native.stderr,
    'scope': manifest['scope'],
}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'total', 'compatible', 'source_stable', 'binary_stable', 'sanitizer_clean')}))
for case in cases:
    if not case['compatible']:
        print('Failure:', case['name'])
raise SystemExit(0 if cases and report['case_count_valid'] and report['compatible'] == len(cases) and native.returncode == 0 and
                 report['source_stable'] and report['binary_stable'] and report['sanitizer_clean'] else 1)
