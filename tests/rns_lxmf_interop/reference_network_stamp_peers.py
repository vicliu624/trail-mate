"""Official enforcement boundaries for new native job/codec output, not endpoints."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
from unittest.mock import patch

import RNS
from RNS import Stamps

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'fixture', 'output'):
    parser.add_argument('--'+name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
fixture_path = Path(args.fixture)
fixture = json.loads(fixture_path.read_text(encoding='utf-8-sig'))
identity = RNS.Identity(create_keys=False)
assert identity.load_private_key(bytes(range(64)))

def packet(raw):
    value = RNS.Packet(None, raw)
    assert value.unpack()
    return value

source = packet(bytes.fromhex(fixture['announce']['stamped_frame']))
link_source = packet(bytes.fromhex(fixture['link_request']['frame']))
path_source = packet(bytes.fromhex(fixture['path_request']['stamped_frame']))
path_view = RNS.Transport.parse_path_request(path_source.data)
materials = dict(announce=source.destination_hash+source.data[:74],
                 path=path_view[0]+path_view[2], link=link_source.destination_hash+link_source.data[32:64])
environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
               'ASAN_OPTIONS='+environment['ASAN_OPTIONS'], 'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'], *command]
run = subprocess.run(command, env=environment, input='\n'.join(f'{kind} {material.hex()} 576' for kind, material in materials.items())+'\n',
    text=True, encoding='utf-8', errors='replace', capture_output=True)
assert run.returncode == 0, run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert observed.pop(0)['kind'] == 'state'
products = {item['kind']: item for item in observed}
assert len(products) == 3
cases = []

def record(name, expected, accepted, **evidence):
    cases.append(dict(name=name, expected=expected, accepted=accepted, compatible=expected == accepted, **evidence))

# Native extension bytes become part of the complete original signature domain.
app = bytes.fromhex(fixture['announce']['application_data'])
tail = bytes.fromhex(products['announce']['wire'])
assert len(tail) == 18 and tail[-2:] == bytes.fromhex('8001')
bad_tail = packet(bytes.fromhex(fixture['announce']['bad_stamp_frame'])).data[-18:]
assert not Stamps.stamp_valid(bad_tail[2:16], 2.25, materials['announce'])
for enforce in (True, False):
    for label, extension, expected in (('valid', tail, True), ('missing', b'', not enforce),
            ('insufficient', bad_tail, not enforce), ('unknown_anchor', tail[:17]+bytes([0x81]), not enforce)):
        payload = source.data[:84]
        signed = source.destination_hash+payload+app+extension
        raw = source.raw[:19]+payload+identity.sign(signed)+app+extension
        parsed = packet(raw)
        RNS.Identity._reset_validation_caches() # Independent fresh-peer/policy cases.
        with patch.object(RNS.Transport, 'STAMPS_ENABLED', True), patch.object(RNS.Transport, 'STAMPS_ENFORCED', enforce):
            accepted = bool(RNS.Identity.validate_announce(parsed, required_value=2.25))
        record(f'announce_{label}_enforce{enforce}', expected, accepted, original_signature_valid=identity.validate(parsed.data[84:148], signed))

# Execute actual Transport preprocessing through its PR enforcement and replay
# checks. Only the later dispatch/queue is an explicit observer port.
class Interface:
    HW_MTU = 500
    ifac_size = 0
    pr_cost = 2.25
    def __init__(self): self.received = []; self.violations = []
    def received_path_request(self, size): self.received.append(size)
    def should_ingress_limit_pr(self): return False
    def protocol_violation(self, message, **kwargs): self.violations.append(message)
    def packet_filter_hit(self): raise AssertionError('Unexpected filter rejection')

pr = bytes.fromhex(products['path']['wire'])
for enforce in (True, False):
    for label, raw, expected in (('valid', pr, True), ('missing', pr[:-16], not enforce),
            ('insufficient', pr[:-14]+bytes(14), not enforce), ('truncated', pr[:-1], False), ('excess', pr+b'\0', False)):
        received = []
        interface = Interface()
        with patch.multiple(RNS.Transport, create=True, ready=True, identity=identity, owner=SimpleNamespace(is_connected_to_shared_instance=False),
                pr_destination_hash=packet(pr).destination_hash, STAMPS_ENABLED=True, STAMPS_ENFORCED=enforce,
                USE_INBOUND_QUEUE=False, discovery_pr_tags=set(), discovery_pr_tags_prev=set(), inflight_path_requests={},
                discovery_path_requests={}, _inbound=lambda value: received.append(value)):
            RNS.Transport.preprocess_inbound(raw, interface)
            if label == 'valid':
                RNS.Transport.preprocess_inbound(raw, interface)
                assert len(received) == 1 # Exact replay cannot dispatch twice.
        record(f'path_{label}_enforce{enforce}', expected, len(received) == 1,
               dispatches=len(received), admitted_interface_events=len(interface.received), protocol_violations=interface.violations)

# Execute the real Link.validate_request constructor, mode/MTU, X25519 handshake,
# HKDF and proof signature. Packet transmission, registration and watchdog launch
# are explicit ports; no network listener, link thread or external send is used.
owner = SimpleNamespace(hash=link_source.destination_hash, identity=identity, get_link_cost=lambda: 2.25)
lr = bytes.fromhex(products['link']['wire'])
assert len(packet(lr).data) == 67
counter = 0
while True:
    counter += 1
    bad_public = RNS.Cryptography.X25519PrivateKey.from_private_bytes(counter.to_bytes(32, 'big')).public_key().public_bytes()
    if not Stamps.stamp_valid(bad_public, 2.25, materials['link']): break
for enforce in (True, False):
    for label, raw, expected in (('valid67', lr, True), ('valid64', lr[:-3], True),
            ('insufficient', lr[:19]+bad_public+lr[51:], not enforce),
            ('low_order_key', lr[:19]+bytes(32)+lr[51:], False), ('truncated', lr[:-1], False)):
        parsed = packet(raw)
        parsed.destination = owner
        parsed.rssi = parsed.snr = parsed.q = 0
        registered, proofs = [], []
        def send_proof(proof):
            proof.pack()
            proofs.append(proof)
        with patch.object(RNS.Transport, 'LR_STAMPS_ENFORCED', enforce), patch.object(RNS.Transport, 'register_link', lambda link: registered.append(link)), \
                patch.object(RNS.Packet, 'send', send_proof), patch.object(RNS.Link, 'start_watchdog', lambda link: None):
            link = RNS.Link.validate_request(owner, parsed.data, parsed)
        proof_valid = False
        if link:
            assert len(registered) == 1 and len(proofs) == 1 and len(link.derived_key) == 64
            assert link.link_id == RNS.Link.link_id_from_lr_packet(parsed)
            proof = proofs[0]
            proof_valid = identity.validate(proof.data[:64], link.link_id+proof.data[64:96]+identity.get_public_key()[32:]+proof.data[96:])
            assert proof_valid
        record(f'link_{label}_enforce{enforce}', expected, link is not None, registrations=len(registered), proof_packets=len(proofs), proof_signature_valid=proof_valid)

after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision, invocation=[sys.executable, *sys.argv], oracle=importlib.metadata.version('rns'),
    source_sha256=before, source_stable=before == after, binary_sha256=binary_hash,
    binary_stable=binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(), native_exit=run.returncode,
    fixture_sha256=hashlib.sha256(fixture_path.read_bytes()).hexdigest(), compatible=sum(case['compatible'] for case in cases), total=len(cases),
    sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    scope='New native generation/codec output only. Real official Identity.validate_announce, Transport.preprocess_inbound PR enforcement/replay, and Link.validate_request/handshake/proof execute. Announce signing is an official fixture-identity port; PR post-validation dispatch, Link register/send/watchdog are explicit isolated ports. Existing ESP/Linux production ingress/egress and session/clock/retry/persistence paths remain unconnected and unaccepted.', cases=cases)
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr, encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'binary_stable', 'sanitizer_diagnostics_absent')}))
for case in cases:
    if not case['compatible']: print('FAIL', case)
assert all(case['compatible'] for case in cases) and report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
