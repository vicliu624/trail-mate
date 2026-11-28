"""Official RNS wire/policy comparisons for new isolated network stamp views."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import sys

import RNS
from RNS import Stamps

parser = argparse.ArgumentParser()
for name in ('probe','probe-local-file','source-revision','fixture','output'):
    parser.add_argument('--'+name,required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
fixture_path = Path(args.fixture)
fixture = json.loads(fixture_path.read_text(encoding='utf-8-sig'))
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name:hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
identity = RNS.Identity(create_keys=False)
assert identity.load_private_key(bytes(range(64)))
assert identity.get_public_key().hex() == fixture['announce']['public_key']
cases = []

def packet(raw):
    value = RNS.Packet(None,raw)
    assert value.unpack()
    return value

source = packet(bytes.fromhex(fixture['announce']['stamped_frame']))
application = bytes.fromhex(fixture['announce']['application_data'])
good_tail = source.data[-18:]
counter = 0

def announce(name,app,enabled,enforced,cost=2.25):
    global counter
    counter += 1
    prefix = source.data[:74] + counter.to_bytes(5,'big') + source.data[79:84]
    signed = source.destination_hash+prefix+app
    payload = prefix+identity.sign(signed)+app
    raw = bytes.fromhex(fixture['announce']['stamped_frame'])[:19]+payload
    parsed = packet(raw)
    RNS.Transport.STAMPS_ENABLED = enabled
    RNS.Transport.STAMPS_ENFORCED = enforced
    accepted = bool(RNS.Identity.validate_announce(parsed,required_value=cost))
    expected = dict(accepted=accepted)
    if accepted:
        expected['app_data'] = (RNS.Identity.recall_app_data(parsed.destination_hash,_no_use=True) or b'').hex()
        recalled = RNS.Identity.recall_link_cost(parsed.destination_hash)
        expected['trusted'] = recalled is not None
        expected['network_link_cost_fp'] = Stamps.cost_to_fp(recalled) if recalled is not None else 0
    cases.append(dict(name=name,input=f'network_announce {raw.hex()} {int(enabled)} {int(enforced)} {Stamps.cost_to_fp(cost)}',expected=expected))

bad_tail = packet(bytes.fromhex(fixture['announce']['bad_stamp_frame'])).data[-18:]
for enabled,enforced in ((True,True),(True,False),(False,False)):
    for label,app in (('valid',application+good_tail),('unstamped',application),('bad_stamp',application+bad_tail),
                      ('unknown_anchor',application+good_tail[:-1]+bytes([good_tail[-1]|128])),
                      ('over_cost',application+good_tail[:-2]+bytes([1,100])),('truncated',application+good_tail[:-1]),
                      ('empty_application',good_tail),('binary_application',b'\x00\xff\xc1'+good_tail),
                      ('reserved_flags',application+good_tail[:1]+b'\x7f'+good_tail[2:])):
        announce(f'announce_{label}_{enabled}_{enforced}',app,enabled,enforced)
announce('insufficient_high_cost',application+good_tail,True,True,100)
announce('insufficient_high_cost_not_enforced',application+good_tail,True,False,100)
announce('reused_destination_stamp_is_valid',application+good_tail,True,True)

valid_pr = packet(bytes.fromhex(fixture['path_request']['stamped_frame'])).data
ordinary_pr = packet(bytes.fromhex(fixture['path_request']['ordinary_frame'])).data
legacy_pr = valid_pr[:16]+valid_pr[32:48]
bad_pr = valid_pr[:50]+bytes(14)
while RNS.Transport.validate_pr_stamp(bad_pr[50:],bad_pr[:16],bad_pr[32:48],required_value=2.25):
    bad_pr = bad_pr[:50]+(int.from_bytes(bad_pr[50:],'big')+1).to_bytes(14,'big')
changed_tag = bytearray(valid_pr);changed_tag[32] ^= 1
changed_tid = bytearray(valid_pr);changed_tid[16] ^= 1
for enabled,enforced in ((True,True),(True,False),(False,False)):
    for label,payload in (('valid',valid_pr),('ordinary',ordinary_pr),('legacy',legacy_pr),('bad',bad_pr),
                          ('changed_tag',bytes(changed_tag)),('transport_not_bound',bytes(changed_tid)),
                          ('unknown_marker',valid_pr[:48]+b'\xc0'+valid_pr[49:]),
                          ('reserved_flags',valid_pr[:49]+b'\xff'+valid_pr[50:]),
                          ('truncated',valid_pr[:-1]),('extra',valid_pr+b'\x00'),('ancient',valid_pr[:16])):
        shape = len(payload) in (32,48,64)
        parsed = RNS.Transport.parse_path_request(payload) if shape else None
        stamp_ok = bool(parsed and parsed[3] and parsed[3][0] == 0xc1 and
                        RNS.Transport.validate_pr_stamp(parsed[3][2:],parsed[0],parsed[2],required_value=2.25))
        accepted = shape and (not enabled or not enforced or stamp_ok)
        expected = dict(accepted=accepted)
        if shape and enabled:
            expected['value_fp'] = round(Stamps.stamp_value(parsed[0]+parsed[2],parsed[3][2:])*256) if parsed[3] and parsed[3][0] == 0xc1 else 0
        cases.append(dict(name=f'path_{label}_{enabled}_{enforced}',input=f'network_path {payload.hex()} {int(enabled)} {int(enforced)} 576',expected=expected))

lr_raw = bytes.fromhex(fixture['link_request']['frame'])
lr = packet(lr_raw)
for enabled,enforced in ((True,True),(True,False),(False,False)):
    for label,raw in (('valid_67',lr_raw),('valid_64',lr_raw[:-3]),('bad_key',lr_raw[:19]+bytes(32)+lr.data[32:]),
                      ('changed_destination',lr_raw[:2]+bytes(16)+lr_raw[18:]),('bad_size',lr_raw[:-1])):
        parsed = packet(raw)
        shape = len(parsed.data) in (64,67)
        material = parsed.destination_hash+parsed.data[32:64]
        valid = shape and Stamps.stamp_valid(parsed.data[:32],2.25,material)
        expected = dict(accepted=shape and (not enabled or not enforced or valid))
        if shape and enabled: expected['value_fp'] = round(Stamps.stamp_value(material,parsed.data[:32])*256)
        cases.append(dict(name=f'link_{label}_{enabled}_{enforced}',input=f'network_link {raw.hex()} {int(enabled)} {int(enforced)} 576',expected=expected))

environment = dict(os.environ,ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl','-d',args.wsl_distribution,'--exec','env','ASAN_OPTIONS='+environment['ASAN_OPTIONS'],'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'],*command]
run = subprocess.run(command,env=environment,input='\n'.join(case['input'] for case in cases)+'\n',text=True,encoding='utf-8',errors='replace',capture_output=True)
assert run.returncode == 0,run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert len(observed) == len(cases)
for case,actual in zip(cases,observed):
    case['observed'] = actual
    case['compatible'] = all(actual[key] == value for key,value in case['expected'].items())
after = {name:hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision,source_sha256=before,source_stable=before==after,
    binary_sha256=binary_hash,binary_stable=binary_hash==hashlib.sha256(binary.read_bytes()).hexdigest(),
    reused_fixture_sha256=hashlib.sha256(fixture_path.read_bytes()).hexdigest(),native_exit=run.returncode,
    compatible=sum(case['compatible'] for case in cases),total=len(cases),
    sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:','AddressSanitizer','LeakSanitizer')),
    scope='New isolated phaseA network-stamp verification/views only; existing shared signature verifier executes before the announce helper. Official RNS Identity.validate_announce and PR/LR stamp APIs supply expected results; detached stamps and stamped keys are reused from the immutable original fixture, never regenerated. PR strict ingress sizes modeled from official Transport constants. No full ESP/Linux endpoint, replay state, egress job or enforcing transport/link session acceptance claim.',cases=cases)
output = Path(args.output);output.parent.mkdir(parents=True,exist_ok=True)
output.write_text(json.dumps(report,indent=2),encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout,encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr,encoding='utf-8')
print(json.dumps({key:report[key] for key in ('native_exit','compatible','total','source_stable','binary_stable','sanitizer_diagnostics_absent')}))
for case in cases:
    if not case['compatible']:print('FAIL',case)
assert all(case['compatible'] for case in cases) and report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
