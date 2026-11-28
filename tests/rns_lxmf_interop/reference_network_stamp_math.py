"""Compare native fixed-point math to official RNS1.6.0 APIs, no work search."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import sys
from unittest.mock import patch

import RNS
from RNS import Stamps

parser = argparse.ArgumentParser()
for name in ('probe','probe-local-file','source-revision','output'):
    parser.add_argument('--'+name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name:hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
cases = []
# Cover every fractional mantissa at low, production-range and maximum costs;
# compare the exact target and its two adjacent digests, including equality.
costs = sorted(set([0,25600,25601,65535] + list(range(1,257)) + list(range(23*256,24*256)) + list(range(99*256,100*256))))
for fp in costs:
    target = Stamps.target_from_fp(fp) if fp <= 25600 else None
    digests = (0,(1<<256)-1) if target is None else (max(0,target-1),min(target,(1<<256)-1),min(target+1,(1<<256)-1))
    for number in sorted(set(digests)):
        digest = number.to_bytes(32,'big')
        with patch.object(RNS.Identity,'full_hash',return_value=digest):
            value_fp = round(Stamps.stamp_value(b'',b'')*256)
        cases.append(dict(input=f'math {digest.hex()} {fp}', expected=dict(kind='math',valid=target is not None,
            target=(min(target,(1<<256)-1) if target is not None else 0).to_bytes(32,'big').hex(),
            meets=target is not None and number <= target,value_fp=value_fp)))
for value in ('0','1','1.5','2.25','15.8','23.5','25','100','0.001953125','1.998046875','-1','100.1','nan','inf','-inf'):
    numeric = float(value)
    valid = 0 <= numeric <= 100
    expected = Stamps.cost_to_fp(numeric) if valid else 0
    cases.append(dict(input='cost '+value,expected=dict(kind='cost',valid=valid,cost_fp=expected)))
command = [args.probe]
environment = dict(os.environ,ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
if args.wsl_distribution:
    command = ['wsl','-d',args.wsl_distribution,'--exec','env','ASAN_OPTIONS='+environment['ASAN_OPTIONS'],'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'],*command]
run = subprocess.run(command,env=environment,input='\n'.join(case['input'] for case in cases)+'\n',text=True,encoding='utf-8',errors='replace',capture_output=True)
assert run.returncode == 0,run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert len(observed) == len(cases)
for case,result in zip(cases,observed):
    case['observed'] = result
    case['compatible'] = result == case['expected']
after = {name:hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision,invocation=[sys.executable,*sys.argv],oracle=importlib.metadata.version('rns'),
    source_sha256=before,source_stable=before==after,binary_sha256=binary_hash,binary_stable=binary_hash==hashlib.sha256(binary.read_bytes()).hexdigest(),
    native_exit=run.returncode,compatible=sum(case['compatible'] for case in cases),total=len(cases),
    sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:','AddressSanitizer','LeakSanitizer')),
    scope='New isolated Q8.8 math component only. Exact authoritative RNS target_from_fp and stamp_value API comparisons; stamp_value hash input is explicitly patched to inspect digest boundaries. No stamp generator, production ingress/egress, scheduling or enforcement-peer acceptance claim.',cases=cases)
output = Path(args.output);output.parent.mkdir(parents=True,exist_ok=True)
output.write_text(json.dumps(report,indent=2),encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout,encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr,encoding='utf-8')
print(json.dumps({key:report[key] for key in ('native_exit','compatible','total','source_stable','binary_stable','sanitizer_diagnostics_absent')}))
for case in cases:
    if not case['compatible']: print('FAIL',case)
assert all(case['compatible'] for case in cases) and report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
