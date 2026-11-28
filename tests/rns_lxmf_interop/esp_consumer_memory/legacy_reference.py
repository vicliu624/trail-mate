"""Linux default public wire API reverse controls against official LXMF."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import LXMF
import RNS

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'output', 'corpus'):
    parser.add_argument('--' + name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary, corpus = Path(args.probe_local_file), Path(args.corpus)
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text())
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.loglevel = RNS.LOG_ERROR
original = json.loads(corpus.read_text(encoding='utf-8-sig'))['cases']
inputs = [author.get_public_key().hex() + ' ' + case['wire'] for case in original]
result = subprocess.run(command, input='\n'.join(inputs) + '\n', text=True, encoding='utf-8', errors='replace', capture_output=True)
cases = []
for case, line in zip(original, result.stdout.splitlines()):
    values = line.split()
    reference = None
    try:
        reference = LXMF.LXMessage.unpack_from_bytes(bytes.fromhex(case['wire']))
    except Exception:
        pass
    compatible = len(values) == 4
    if compatible and reference is not None:
        compatible &= values[2] == reference.hash.hex()
        compatible &= values[1] == str(int(reference.signature_validated))
        if case['expected_queue']:
            compatible &= values[0] == '1' and values[3] == (reference.content.hex() if reference.content else '-')
    elif compatible:
        compatible &= values[0] == '0' or values[1] == '0'
    cases.append({'name': case['name'], 'observed': values, 'compatible': bool(compatible)})
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'source_manifest': manifest, 'source_stable': before == after,
    'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before, 'corpus_sha256': sha(corpus),
    'invocation': [sys.executable, *sys.argv], 'native_command': command, 'native_exit': result.returncode,
    'total': len(original), 'compatible': sum(case['compatible'] for case in cases), 'cases': cases, 'stderr': result.stderr,
    'scope': 'Default public wire APIs, Linux configuration, no ESP define and no borrowed consumer API; full C/C++ ASan/UBSan.'}
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('total', 'compatible', 'source_stable', 'binary_stable')}))
assert result.returncode == 0 and len(cases) == len(original) and all(case['compatible'] for case in cases)
assert before == after and binary_before == sha(binary)
