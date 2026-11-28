"""Compare actual ESP/Linux announce ingress with pinned RNS 1.6.0."""
from pathlib import Path
import hashlib
import importlib.metadata
import json
import os
import subprocess
import sys
import RNS
from RNS import Stamps

root = Path(__file__).resolve().parents[3]
cache = root/'.codex-build/rns-acceptance/network_stamp_ingress'
evidence = root/'.tmp/20261112-rns-acceptance/network_stamp_ingress'
binary = cache/'build/network_stamp_ingress'
fixture_path = root/'.tmp/20261112-rns-acceptance/current-network-stamp-reference-results.json'
fixture = json.loads(fixture_path.read_text(encoding='utf-8-sig'))
assert importlib.metadata.version('rns') == '1.6.0'
identity = RNS.Identity(create_keys=False)
assert identity.load_private_key(bytes(range(64)))
assert identity.get_public_key().hex() == fixture['announce']['public_key']

def packet(raw):
    parsed = RNS.Packet(None, raw)
    assert parsed.unpack()
    return parsed

source = packet(bytes.fromhex(fixture['announce']['stamped_frame']))
application = bytes.fromhex(fixture['announce']['application_data'])
good = source.data[-18:]
bad = packet(bytes.fromhex(fixture['announce']['bad_stamp_frame'])).data[-18:]
cases = []
for enabled, enforced in ((True, True), (True, False), (False, False)):
    for name, app in (('valid', application+good), ('missing', application), ('insufficient', application+bad),
                      ('unknown_anchor', application+good[:-1]+bytes([good[-1]|128])),
                      ('truncated', application+good[:-1]), ('empty', good), ('binary', b'\0\xff\xc1'+good),
                      ('reserved_flags', application+good[:1]+b'\x7f'+good[2:])):
        cases.append((name, app, enabled, enforced, 2.25, False))
cases += [('required100', application+good, True, True, 100, False),
          ('unsigned_tail_mutation', application+good, True, True, 2.25, True)]
commands, expectations = [], []
for index, (name, app, enabled, enforced, cost, tamper) in enumerate(cases, 1):
    prefix = source.data[:74]+index.to_bytes(5, 'big')+source.data[79:84]
    payload = prefix+identity.sign(source.destination_hash+prefix+app)+app
    raw = bytes.fromhex(fixture['announce']['stamped_frame'])[:19]+payload
    if tamper:
        raw = raw[:-1]+bytes([raw[-1]^1])
    RNS.Transport.STAMPS_ENABLED = enabled
    RNS.Transport.STAMPS_ENFORCED = enforced
    accepted = bool(RNS.Identity.validate_announce(packet(raw), required_value=cost))
    expected = {'accepted': accepted, 'linux_accepted': accepted}
    if accepted:
        expected['app_data'] = (RNS.Identity.recall_app_data(source.destination_hash, _no_use=True) or b'').hex()
        recalled = RNS.Identity.recall_link_cost(source.destination_hash)
        expected['trusted'] = expected['linux_trusted'] = recalled is not None
        expected['network_link_cost_fp'] = expected['linux_cost_fp'] = Stamps.cost_to_fp(recalled) if recalled is not None else 0
    commands.append(f'announce {raw.hex()} {int(enabled)} {int(enforced)} {Stamps.cost_to_fp(cost)}')
    expectations.append({'name': f'{name}_{enabled}_{enforced}', 'expected': expected})
env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
run = subprocess.run([str(binary), '--wire'], input='\n'.join(commands)+'\n', capture_output=True, text=True, env=env)
rows = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{') and 'accepted' in line]
assert run.returncode == 0, (run.returncode, run.stderr)
assert len(rows) == len(expectations), (len(rows), len(expectations), run.stdout)
for case, observed in zip(expectations, rows):
    case['observed'] = observed
    case['passed'] = all(observed.get(key) == value for key, value in case['expected'].items())
report = {'rns_version': importlib.metadata.version('rns'), 'native_exit': run.returncode,
          'binary_sha256': hashlib.sha256(binary.read_bytes()).hexdigest(),
          'fixture_sha256': hashlib.sha256(fixture_path.read_bytes()).hexdigest(),
          'oracle_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
          'input_freeze_sha256': hashlib.sha256((cache/'input-freeze.json').read_bytes()).hexdigest(),
          'cases': expectations, 'stderr': run.stderr}
(evidence/'oracle.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
assert all(case['passed'] for case in expectations), [case for case in expectations if not case['passed']]
print(json.dumps({'cases': len(expectations), 'passed': len(expectations)}))
