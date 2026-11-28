"""Actual ESP accept allocation sweep and borrowed-parser provenance controls."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys

import LXMF
import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True, help='Native actual-consumer executable path')
parser.add_argument('--probe-local-file', required=True, help='Locally readable same executable')
parser.add_argument('--source-revision', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--author-state', choices=('known', 'unknown'), default='known')
parser.add_argument('--expect-unsafe-baseline', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest_path = binary.parent / 'generation_manifest.json'
manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256'], 'Source differs from configured probe'
for name, digest in manifest['generated_files_sha256'].items():
    assert sha(binary.parent / name) == digest, name
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
recipient = RNS.Identity(create_keys=False)
assert recipient.load_private_key(bytes(range(64, 128)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.loglevel = RNS.LOG_ERROR
cases = []
for name, content, fields in [('text', 'small useful resource text', {}),
                              ('unknown_optional', 'optional fields retained', {0x70: {'nested': [1, None, b'abc']}})]:
    message = LXMF.LXMessage(destination, source, content, title='consumer safety', fields=fields)
    message.pack()
    wire = message.packed
    reference = LXMF.LXMessage.unpack_from_bytes(wire)
    assert reference.signature_validated
    normal = subprocess.run([*command, '0'], input=f'{author.get_public_key().hex()} {wire.hex()} {args.author_state}\n',
                            text=True, encoding='utf-8', errors='replace', capture_output=True)
    if normal.returncode:
        Path(args.output).with_suffix('.launch-failure.log').write_text(normal.stderr, encoding='utf-8')
    baseline_values = normal.stdout.split()
    assert normal.returncode == 0 and len(baseline_values) == 9, (normal.returncode, normal.stderr)
    assert baseline_values[:3] == ['1', '1', '1'] and baseline_values[4] == reference.hash.hex()
    count = int(baseline_values[3])
    for failure in range(1, count + 1):
        result = subprocess.run([*command, str(failure)],
            input=f'{author.get_public_key().hex()} {wire.hex()} {args.author_state}\n', text=True, encoding='utf-8', errors='replace', capture_output=True)
        values = result.stdout.split()
        clean = (result.returncode == 0 and len(values) == 9 and values[:3] == ['0', '0', '0']
                 and values[5] == '0' and values[7] == '0' and values[8] == '0')
        cases.append({'name': name, 'allocation_failure': failure, 'native_exit': result.returncode,
                      'clean_rejection': clean, 'stdout': result.stdout, 'stderr': result.stderr,
                      'live_bytes': int(values[5]) if len(values) == 9 else None,
                      'peak_bytes': int(values[6]) if len(values) == 9 else None,
                      'reserved_bytes': int(values[7]) if len(values) == 9 else None,
                      'retry_still_filtered': values[8] == '1' if len(values) == 9 else None})
after = {name: sha(root / name) for name in before}
unsafe = sum(not case['clean_rejection'] for case in cases)
report = {'source_revision': args.source_revision,
          'stage': f'{args.author_state}-author ' + ('unsafe actual-entry baseline' if args.expect_unsafe_baseline else 'scoped actual-entry check'),
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'invocation': [sys.executable, *sys.argv], 'native_command': command,
          'source_manifest': manifest, 'source_stable': before == after,
          'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before,
          'total_faults': len(cases), 'unsafe_faults': unsafe, 'cases': cases,
          'limitations': ['Scoped author-state complete accept only; full resource/PN/production integration acceptance remains pending.',
                         'No hardware, remote CI or released firmware claim.']}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('stage', 'total_faults', 'unsafe_faults', 'source_stable', 'binary_stable')}))
assert before == after and binary_before == sha(binary)
assert unsafe > 0 if args.expect_unsafe_baseline else unsafe == 0
