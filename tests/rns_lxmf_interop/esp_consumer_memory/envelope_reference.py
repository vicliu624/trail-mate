"""Complete actual accept replay of preserved official canonical/field corpus."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

import RNS
import LXMF

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--corpus', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary, corpus = Path(args.probe_local_file), Path(args.corpus)
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text())
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe, '--envelope-lines']
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.loglevel = RNS.LOG_ERROR
original = json.loads(corpus.read_text(encoding='utf-8-sig'))['cases']
lines = []
expected = []
for case in original:
    wire = bytes.fromhex(case['wire'])
    tail = case['name'].endswith('_tail')
    mode = case['name'].rsplit('_', 2)[-2]
    assert mode in ('known', 'unknown', 'link', 'group')
    reference = None
    try:
        reference = LXMF.LXMessage.unpack_from_bytes(wire)
    except Exception:
        pass
    lines.append(' '.join((mode, author.get_public_key().hex(), wire[16:32].hex(), wire[:16].hex(), (wire[16:] if tail else wire).hex())))
    expected.append((case, mode, wire, reference))
result = subprocess.run(command, input='\n'.join(lines) + '\n',
    text=True, encoding='utf-8', errors='replace', capture_output=True)
cases = []
for (case, mode, wire, reference), observed in zip(expected, result.stdout.splitlines()):
    values = observed.split()
    compatible = len(values) == 10 and (values[2] == '1') == case['expected_queue'] and values[9] == '0'
    if compatible and case['expected_queue']:
        compatible = reference is not None and values[:3] == ['1', '1', '1'] and values[3] == str(int(mode == 'unknown')) and values[4] == '1'
        compatible &= values[5] == reference.hash.hex() and values[6] == reference.hash.hex()
        compatible &= values[7] == (wire[:16] if mode == 'group' else wire[16:32]).hex()
        compatible &= values[8] == (reference.content.hex() if reference.content else '-')
    elif compatible:
        compatible &= values[1] == '0' and values[8] == '-'
    cases.append({'name': case['name'], 'expected_queue': case['expected_queue'], 'observed': observed, 'compatible': bool(compatible)})
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'invocation': [sys.executable, *sys.argv], 'native_command': command,
    'source_manifest': manifest, 'source_stable': before == after, 'probe_sha256': binary_before,
    'binary_stable': binary_before == sha(binary), 'corpus_sha256': sha(corpus),
    'native_exit': result.returncode, 'total': len(original), 'compatible': sum(case['compatible'] for case in cases),
    'cases': cases, 'stderr': result.stderr,
    'scope': 'Complete actual accept canonical/hash/identity/content replay; allocator sweep and PN/resource entry acceptance remain separate.'}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'total', 'compatible', 'source_stable', 'binary_stable')}))
assert result.returncode == 0 and len(cases) == len(original) and all(case['compatible'] for case in cases)
assert before == after and binary_before == sha(binary)
