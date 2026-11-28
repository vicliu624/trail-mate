"""Official RNS wires through complete ESP resource handlers and real storage."""
import hashlib
import hmac
import importlib.metadata
import json
from pathlib import Path
import subprocess

import RNS
from RNS.Cryptography import Token
from RNS.Resource import ResourceAdvertisement
from RNS.vendor import umsgpack
from resource_admission.reference_support import configure

assert importlib.metadata.version('rns') == '1.6.0'
assert importlib.metadata.version('lxmf') == '1.3.0'

reference_run = configure(esp=True)
args, root, binary, output = reference_run.args, reference_run.root, reference_run.binary, reference_run.output
manifest, sources, binary_before = reference_run.manifest, reference_run.before, reference_run.binary_hash
key = bytes(range(64))
cases = []

class ReferenceLink:
    # Explicit link collaborator; Resource/Packet construction, encryption,
    # compression, advertisements, parts and proofs are upstream RNS code.
    mtu = 500
    mdu = 431
    traffic_timeout_factor = 6
    rtt = 0.1
    type = RNS.Destination.LINK
    hash = bytes(range(16))
    link_id = hash
    def encrypt(self, data): return Token(key).encrypt(data)

def resource(data=b'small LXMF message', *, compressed=False, salt=0, **changes):
    reference = RNS.Resource(data, ReferenceLink(), advertise=False, auto_compress=compressed,
                             request_id=changes.get('q'), is_response=bool(changes.get('f', 0) & 16))
    parts = [part.data for part in reference.parts]
    fields = dict(ResourceAdvertisement(reference).__dict__)
    fields['expected_proof'] = reference.expected_proof
    fields.update(changes)
    adv = ResourceAdvertisement()
    adv.__dict__.update(fields)
    wire = adv.pack()
    assert ResourceAdvertisement.unpack(wire).h == fields['h']
    return wire, parts, fields

def add(name, actions, **expected):
    cases.append(dict(name=name, actions=actions, expected=expected, expected_peak_max_bytes=3*1024*1024))

def adv(wire, link=0): return f'adv {link} {wire.hex()}'
def parts_actions(parts, link=0): return [f'part {link} {part.hex()}' for part in parts]

wire, parts, fields = resource()
add('zero_byte_lease_rejected', ['zero_lease 0 0'], resources=0, requests=0, reserved=0, live=0)
add('supported_small_message', [adv(wire)] + parts_actions(parts), resources=0, proofs=1, deliveries=1, completes=1, reserved=0, live=0, proof=(fields['h'] + fields['expected_proof']).hex())
large_wire, large_parts, large_fields = resource(bytes(range(256))*256)
# Full 64 KiB supported without truncating the crypto framing allowance.
hmu = large_fields['h'] + umsgpack.packb([1, large_fields['m'][74*4:]])
add('supported_64k_with_hmu', [adv(large_wire), 'hmu 0 ' + hmu.hex()] + parts_actions(large_parts), resources=0, proofs=1, deliveries=1, completes=1, reserved=0, live=0, proof=(large_fields['h'] + large_fields['expected_proof']).hex())
add('large_admission_control', [adv(large_wire)], resources=1, requests=1, rejects=0)
add('partial_large_cancel', [adv(large_wire)] + parts_actions(large_parts[:2]) + ['cancel 0 ' + large_fields['h'].hex()], resources=0, reserved=0, live=0, proofs=0)
zip_wire, zip_parts, zip_fields = resource(b'Useful Nomad small page\n'*200, compressed=True)
add('supported_compressed_page_payload', [adv(zip_wire)] + parts_actions(zip_parts), resources=0, proofs=1, deliveries=1, completes=1, reserved=0, live=0, proof=(zip_fields['h'] + zip_fields['expected_proof']).hex())
request_id = bytes(range(16))
page = umsgpack.packb([request_id, '#!c=0\nUseful Nomad page'])
page_wire, page_parts, _ = resource(page, f=17, q=request_id)
add('supported_nomad_response', ['pending 0 ' + request_id.hex(), adv(page_wire)] + parts_actions(page_parts), resources=0, proofs=1, deliveries=0, ready=1)
add('ready_nomad_close_releases', ['pending 0 ' + request_id.hex(), adv(page_wire)] + parts_actions(page_parts) + ['close 0 0'], resources=0, ready=0, reserved=0, resource_live=0)
pn_response = umsgpack.packb([request_id, [1.0, [bytes(300), bytes(500)]]])
pn_wire, pn_parts, pn_fields = resource(pn_response, f=19, q=request_id, compressed=True)
add('supported_pn_response', ['pn_pending 0 ' + request_id.hex(), adv(pn_wire)] + parts_actions(pn_parts), resources=0, proofs=1, ready=1, deliveries=0, proof=(pn_fields['h'] + pn_fields['expected_proof']).hex())
add('unsolicited_response_rejected', [adv(page_wire)], resources=0, requests=0, rejects=1, reserved=0, live=0)
wrong_page = umsgpack.packb([bytes(16), '#!c=0\nWrong request'])
wrong_wire, wrong_parts, _ = resource(wrong_page, f=17, q=request_id)
add('response_request_id_mismatch', ['pending 0 ' + request_id.hex(), adv(wrong_wire)] + parts_actions(wrong_parts), resources=0, proofs=0, ready=0, rejects=1, reserved=0)
request_data = umsgpack.packb([1.0, bytes(16), None])
request_hash = RNS.Identity.truncated_hash(request_data)
request_wire, request_parts, _ = resource(request_data, f=9, q=request_hash)
add('supported_resource_request', [adv(request_wire)] + parts_actions(request_parts), resources=0, proofs=1, rejects=0, reserved=0, live=0)
wrong_request_wire, wrong_request_parts, _ = resource(request_data, f=9, q=bytes(16))
add('request_hash_mismatch', [adv(wrong_request_wire)] + parts_actions(wrong_request_parts), resources=0, proofs=0, rejects=1, reserved=0, live=0)

for name, changes in (
    ('decoded_size_over_limit', dict(d=65537)), ('wire_size_over_limit', dict(t=65633)),
    ('incoherent_parts', dict(n=8192)), ('split', dict(f=5, l=2)),
    ('hidden_split_total', dict(l=2)), ('zero_segment', dict(i=0)), ('metadata', dict(f=33)),
    ('changed_original', dict(o=bytes(32))), ('request_without_id', dict(f=9)),
    ('id_without_request_flags', dict(q=bytes(16), f=1)), ('short_request_id', dict(f=9, q=b'x')),
    ('conflicting_request_flags', dict(f=25, q=bytes(16))), ('unknown_flag', dict(f=129)),
    ('unencrypted', dict(f=0)), ('zero_data', dict(d=0)), ('incoherent_wire', dict(t=64)),
):
    attack, _, _ = resource(**changes)
    add(name, [adv(attack)], resources=0, requests=0, starts=0, rejects=1, reserved=0, live=0)
add('trailing_msgpack', [adv(wire + b'\x00')], resources=0, requests=0, starts=0, reserved=0, live=0)
decoded = umsgpack.unpackb(wire)
duplicate = b'\x8c' + wire[1:] + umsgpack.packb('d') + umsgpack.packb(3)
add('duplicate_field', [adv(duplicate)], resources=0, requests=0, starts=0, reserved=0, live=0)
changed, _, _ = resource(h=fields['h'], o=fields['h'], d=12)
add('changed_duplicate_identity', [adv(wire), adv(changed)], resources=0, requests=1, rejects=1, reserved=0, live=0)
add('identical_duplicate', [adv(wire), adv(wire)], resources=1, requests=1, rejects=0)

wires = [resource(salt=i)[0] for i in range(8)]
add('session_count_budget', [adv(w) for w in wires[:3]], resources=2, requests=2, rejects=1)
add('cross_link_count_budget', [adv(w, i) for i,w in enumerate(wires[:5])], resources=4, requests=4, rejects=1)
zips = [resource(b'Useful Nomad small page\n'*200, compressed=True, salt=i)[0] for i in range(2)]
add('cross_link_workspace_budget', [adv(zips[0]), adv(zips[1], 1)], resources=1, requests=1, rejects=1)
add('cancel_releases_and_readmit', [adv(wire), 'cancel 0 ' + fields['h'].hex(), adv(wires[1])], resources=1, requests=2, rejects=0)
add('cancel_releases_all', [adv(wire), 'cancel 0 ' + fields['h'].hex()], resources=0, reserved=0, live=0)
add('timeout_releases_all', [adv(wire), 'cull 0 60002'], resources=0, reserved=0, live=0)
add('link_close_releases_all', [adv(wire), 'close 0 0'], resources=0, reserved=0, live=0)
add('send_failure_releases_all', ['sendfail 0 1', adv(wire)], resources=0, requests=1, rejects=1, reserved=0, live=0)
add('delivery_rejection_no_proof', ['deliveryfail 0 1', adv(wire)] + parts_actions(parts), resources=0, deliveries=0, proofs=0, completes=0, reserved=0, live=0)
bad_hmu = fields['h'] + umsgpack.packb([0, b'xxxx'])
add('hmu_identity_change', [adv(wire), 'hmu 0 ' + bad_hmu.hex()], resources=0, requests=1, rejects=1, reserved=0, live=0)
# A matching hash with an incoherent part length must reject, never truncate.
short = parts[0][:-1]
bad_fields = dict(fields, m=RNS.Identity.full_hash(short + fields['r'])[:4])
bad_adv = ResourceAdvertisement(); bad_adv.__dict__.update(bad_fields)
add('matching_short_part', [adv(bad_adv.pack())] + parts_actions([short]), resources=0, rejects=1, proofs=0, deliveries=0, reserved=0, live=0)
bad_token = parts[0][:-1] + bytes([parts[0][-1]^1])
bad_fields = dict(fields, m=RNS.Identity.full_hash(bad_token + fields['r'])[:4])
bad_adv.__dict__.update(bad_fields)
add('hmac_failure', [adv(bad_adv.pack())] + parts_actions([bad_token]), resources=0, rejects=1, proofs=0, deliveries=0, reserved=0, live=0)
# Alter the IV, preserve HMAC, and force invalid padding in a one-block token.
pad_wire, pad_parts, pad_fields = resource(b'pad')
bad = bytearray(pad_parts[0]); bad[15] ^= 1
bad[-32:] = hmac.new(key[:32], bytes(bad[:-32]), 'sha256').digest()
pad_fields['m'] = RNS.Identity.full_hash(bytes(bad) + pad_fields['r'])[:4]
bad_adv.__dict__.update(pad_fields)
add('authenticated_padding_failure', [adv(bad_adv.pack())] + parts_actions([bytes(bad)]), resources=0, rejects=1, proofs=0, deliveries=0, reserved=0, live=0)
for name, mode, token, accepted in (
    ('scratch_exact_output_success', 0, parts[0], 1),
    ('scratch_disjoint_output_success', 4, parts[0], 1),
    ('short_scratch_rejected', 1, parts[0], 0),
    ('token_scratch_overlap_rejected', 2, parts[0], 0),
    ('short_output_rejected', 3, parts[0], 0),
    ('scratch_hmac_failure', 0, bad_token, 0),
    ('scratch_padding_failure', 0, bytes(bad), 0),
):
    add(name, [f'token {mode} {token.hex()}'], token_ok=accepted, resources=0, proofs=0, deliveries=0, reserved=0, live=0)

def execute(selected):
    commands = '\n'.join('\n'.join([case['name'], *case['actions'], 'end']) for case in selected) + '\n'
    run = subprocess.run(reference_run.command, env=reference_run.environment, input=commands,
        text=True, encoding='utf-8', errors='replace', capture_output=True)
    assert run.returncode == 0, run.stderr
    observations = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
    assert len(observations) == len(selected)
    for case, actual in zip(selected, observations):
        case['observed'] = actual
        case['pass'] = all(actual[k] == v for k,v in case['expected'].items())
        case['pass'] &= actual['peak'] <= case['expected_peak_max_bytes']
    return run

run = execute(cases)
# Exhaust every real admission allocation, then every completion/bzip allocation.
admit = next(c for c in cases if c['name'] == 'identical_duplicate')['observed']['calls']
zip_total = next(c for c in cases if c['name'] == 'supported_compressed_page_payload')['observed']['calls']
page_total = next(c for c in cases if c['name'] == 'supported_nomad_response')['observed']['calls'] - 2
large_admit = next(c for c in cases if c['name'] == 'large_admission_control')['observed']['calls']
for index in range(admit):
    add(f'admission_oom_{index}', [f'fail 0 {index}', adv(wire)], resources=0, requests=0, rejects=1, reserved=0, live=0)
for index in range(zip_total):
    add(f'compressed_lifecycle_oom_{index}', [f'fail 0 {index}', adv(zip_wire)] + parts_actions(zip_parts), resources=0, deliveries=0, proofs=0, completes=0, reserved=0, live=0)
for index in range(page_total):
    add(f'nomad_owner_handoff_oom_{index}', ['pending 0 ' + request_id.hex(), f'fail 0 {index}', adv(page_wire)] + parts_actions(page_parts), resources=0, ready=0, proofs=0, reserved=0, resource_live=0)
for index in range(large_admit):
    add(f'large_admission_oom_{index}', [f'fail 0 {index}', adv(large_wire)], resources=0, requests=0, rejects=1, reserved=0, live=0)
run = execute(cases)
reference_run.native_log.write_text(run.stdout, encoding='utf-8')
reference_run.stderr_log.write_text(run.stderr, encoding='utf-8')
after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in sources}
report = dict(oracle=dict(rns=importlib.metadata.version('rns'), lxmf=importlib.metadata.version('lxmf')),
    source_revision=args.source_revision, invocation=reference_run.invocation, build_provenance=reference_run.build_provenance,
    head=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
    native_exit=run.returncode, source_stable=sources == after, source_sha256=sources,
    binary_stable=binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(), binary_sha256=binary_before,
    generated_sha256=manifest['generated_sha256'], compatible=sum(c['pass'] for c in cases), total=len(cases),
    sanitizer_diagnostics_absent=not any(s in run.stderr for s in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    memory=dict(decoded_data_cap_bytes=65536, wire_cap_bytes=65536+96,
        reserved_receive_budget_bytes=3*1024*1024, included_bzip_workspace_cap_bytes=2500*1024,
        expected_peak_max_bytes=3*1024*1024, observed_heap_caps_peak_bytes=max(c['observed']['peak'] for c in cases),
        physical_psram_capacity_claimed=False,
        scope='Native heap_caps allocations in real resource storage/decode/bzip and pending-owner handoff; no claim that an ESP board has this capacity. Every checked allocation may fail. External OpenSSL/application-port malloc allocations are outside this counter.'),
    scope='Complete production ESP Adv/window/HMU/Part and incoming-cancel branch, actual LinkManager close/cull and ESP-selected fallible resource storage/lease. Official RNS Resource/Packet/Token generation and proof comparison; crypto TU uses actual shared OpenSSL backend. Nomad/PN resource response decoding and final pending-response owner adoption are real. Delivery acceptVerifiedEnvelope, final sends, UI and page/propagation application handlers are explicit ports. Does not execute downstream Delivery DecodedEnvelope/signed_part/DecodedTextPayload allocations or PN processPropagationSyncResponse message-list callback allocations; those paths are NOT OOM-certified by this probe. Does not certify ESP firmware, physical PSRAM, link authentication or durable page caching.',
    cases=cases)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({k: report[k] for k in ('native_exit','source_stable','binary_stable','compatible','total','sanitizer_diagnostics_absent')}))
for case in cases:
    if not case['pass']: print('FAIL', case['name'], case['expected'], case['observed'])
raise SystemExit(0 if all(c['pass'] for c in cases) and sources == after and report['binary_stable'] and report['sanitizer_diagnostics_absent'] else 1)
