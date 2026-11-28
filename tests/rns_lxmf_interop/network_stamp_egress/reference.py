"""Pinned official enforcement of bytes emitted by the actual B consumers."""
import argparse
import hashlib
import importlib.metadata
import json
import sys
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import RNS
from RNS import Stamps

def f02_frames():
    """Check current actual ESP plain ANN and ordinary ratchet ciphertext."""
    import LXMF
    from RNS.Cryptography import X25519PrivateKey, X25519PublicKey, Token
    arguments = argparse.ArgumentParser()
    arguments.add_argument('--f02-frames', type=Path, required=True)
    arguments.add_argument('--output', type=Path, required=True)
    options = arguments.parse_args()
    assert importlib.metadata.version('rns') == '1.6.0'
    assert importlib.metadata.version('lxmf') == '1.3.0'
    data = {key: bytes.fromhex(value) for key, value in json.loads(options.f02_frames.read_text()).items()}
    announce = RNS.Packet(None, data['f02_announce'])
    assert announce.unpack()
    RNS.Identity._reset_validation_caches()
    with patch.object(RNS.Transport, 'STAMPS_ENABLED', False), patch.object(RNS.Transport, 'STAMPS_ENFORCED', False):
        assert RNS.Identity.validate_announce(announce)
    app_data = RNS.Identity.recall_app_data(announce.destination_hash, _no_use=True)
    display_name = LXMF.display_name_from_app_data(app_data)
    stamp_cost = LXMF.stamp_cost_from_app_data(app_data)
    assert display_name == 'B actual emitter'
    assert stamp_cost is None
    corrupted = bytearray(data['f02_announce'])
    corrupted[-1] ^= 1
    invalid = RNS.Packet(None, bytes(corrupted))
    assert invalid.unpack()
    RNS.Identity._reset_validation_caches()
    with patch.object(RNS.Transport, 'STAMPS_ENABLED', False), patch.object(RNS.Transport, 'STAMPS_ENFORCED', False):
        assert not RNS.Identity.validate_announce(invalid)

    packet = RNS.Packet(None, data['f02_message'])
    assert packet.unpack()
    recipient = RNS.Identity(create_keys=False)
    recipient.load_public_key(data['f02_recipient_public'])
    expected_destination = RNS.Destination.hash_from_name_and_identity('lxmf.delivery', recipient)
    assert packet.destination_hash == expected_destination
    ratchet = X25519PrivateKey.from_private_bytes(data['f02_ratchet_private'])
    shared = ratchet.exchange(X25519PublicKey.from_public_bytes(packet.data[:32]))
    key = RNS.Cryptography.hkdf(length=RNS.Identity.DERIVED_KEY_LENGTH, derive_from=shared,
                                salt=recipient.get_salt(), context=recipient.get_context())
    tail = Token(key).decrypt(packet.data[32:])
    source = RNS.Identity(create_keys=False)
    source.load_public_key(data['f02_source_public'])
    source_destination = RNS.Destination.hash_from_name_and_identity('lxmf.delivery', source)
    RNS.Identity.remember(packet_hash=bytes(32), destination_hash=source_destination,
                          public_key=data['f02_source_public'])
    message = LXMF.LXMessage.unpack_from_bytes(packet.destination_hash + tail)
    assert message.signature_validated and message.content == b'r' * 200 + b' current ratchet'
    assert message.stamp is None
    damaged = bytearray(packet.destination_hash + tail)
    damaged[32] ^= 1
    assert not LXMF.LXMessage.unpack_from_bytes(bytes(damaged)).signature_validated
    result = {'scope': 'Current actual ESP plain announce and ordinary opportunistic bytes; native ports and fixture identities only; no MeshchatX/Ratspeak reproduction',
              'rns': importlib.metadata.version('rns'), 'lxmf': importlib.metadata.version('lxmf'),
              'frames_sha256': hashlib.sha256(options.f02_frames.read_bytes()).hexdigest(),
              'announce_app_data': {'display_name': display_name, 'stamp_cost': stamp_cost},
              'checks': {'announce': True, 'damaged_announce_rejected': True, 'current_ratchet_decrypt': True,
                         'lxmf_signature_and_content': True, 'damaged_lxmf_rejected': True,
                         'announce_display_name': True, 'announce_stamp_cost': True}}
    options.output.write_text(json.dumps(result, indent=2))
    print(json.dumps(result))

if '--f02-frames' in sys.argv:
    f02_frames()
    raise SystemExit(0)

parser = argparse.ArgumentParser()
parser.add_argument('--esp-frames', type=Path, required=True)
parser.add_argument('--linux-frames', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--rns-source', action='store_true', help='Validate RNS ANN/PR/LR frames without the separately retained call integration')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
frames = json.loads(args.esp_frames.read_text())
linux_frames = json.loads(args.linux_frames.read_text())
cases = []

def packet(raw):
    value = RNS.Packet(None, raw)
    assert value.unpack()
    return value

def record(name, expected, accepted, **facts):
    cases.append(dict(name=name, expected=expected, accepted=accepted, compatible=expected == accepted, **facts))

for name, raw, required, lr_cost in (
        ('esp', bytes.fromhex(frames['announce']), 2.25, 1.5),
        ('linux', bytes.fromhex(linux_frames['announce']), 2.25, 1.5)):
    parsed = packet(raw)
    identity = RNS.Identity(create_keys=False)
    identity.load_public_key(parsed.data[:64])
    signed = parsed.destination_hash + parsed.data[:84] + parsed.data[148:]
    assert identity.validate(parsed.data[84:148], signed)
    for enforce in (True, False):
        RNS.Identity._reset_validation_caches()
        with patch.object(RNS.Transport, 'STAMPS_ENABLED', True), patch.object(RNS.Transport, 'STAMPS_ENFORCED', enforce):
            accepted = bool(RNS.Identity.validate_announce(parsed, required_value=required))
        record(f'{name}_actual_announce_enforce{enforce}', True, accepted, signature_complete=True)
    assert parsed.data[-18] == 0xC1
    assert parsed.data[-2:] == bytes((128, 1))
    assert Stamps.stamp_valid(parsed.data[-16:-2], required, parsed.destination_hash + parsed.data[:74])
    assert RNS.Identity.recall_link_cost(parsed.destination_hash) == lr_cost

class Interface:
    HW_MTU = 500
    ifac_size = 0
    pr_cost = 2.25
    def __init__(self): self.received = []; self.violations = []
    def received_path_request(self, size): self.received.append(size)
    def should_ingress_limit_pr(self): return False
    def protocol_violation(self, message, **kwargs): self.violations.append(message)
    def packet_filter_hit(self): raise AssertionError('unexpected filter rejection')

pr = bytes.fromhex(frames['path'])
assert len(packet(pr).data) == 64
path_view = RNS.Transport.parse_path_request(packet(pr).data)
path_material = path_view[0] + path_view[2]
bad_counter = 0
while True:
    insufficient_path = bad_counter.to_bytes(14, 'big')
    if hashlib.sha256(path_material + insufficient_path).digest()[0] & 0x80: break
    bad_counter += 1
assert not Stamps.stamp_valid(insufficient_path, 2.25, path_material)
identity = RNS.Identity()
for enforce in (True, False):
    for label, raw, expected in (
            ('valid', pr, True), ('missing', pr[:-16], not enforce),
            ('insufficient', pr[:-14] + insufficient_path, not enforce),
            ('truncated', pr[:-1], False), ('excess', pr + b'\0', False)):
        received, interface = [], Interface()
        with patch.multiple(RNS.Transport, create=True, ready=True, identity=identity,
                owner=SimpleNamespace(is_connected_to_shared_instance=False),
                pr_destination_hash=packet(pr).destination_hash, STAMPS_ENABLED=True, STAMPS_ENFORCED=enforce,
                USE_INBOUND_QUEUE=False, discovery_pr_tags=set(), discovery_pr_tags_prev=set(),
                inflight_path_requests={}, discovery_path_requests={}, _inbound=lambda value: received.append(value)):
            RNS.Transport.preprocess_inbound(raw, interface)
            if label == 'valid':
                RNS.Transport.preprocess_inbound(raw, interface)
                assert len(received) == 1
        record(f'actual_path_{label}_enforce{enforce}', expected, len(received) == 1,
               dispatches=len(received), violations=interface.violations)

# The official receiving peer owns its identity, registration, send and watchdog
# ports here. Actual outgoing bytes/keys/Link ID are untouched. This validates
# receiver enforcement/handshake, not the sender's return-proof integration.
peer_identity = RNS.Identity()
direct = packet(bytes.fromhex(frames['link']))
routed = packet(bytes.fromhex(frames['link_routed']))
assert RNS.Link.link_id_from_lr_packet(direct) == RNS.Link.link_id_from_lr_packet(routed)
for name in (('link', 'link_routed') if args.rns_source else ('link', 'link_routed', 'call_link')):
    raw = bytes.fromhex(frames[name])
    source = packet(raw)
    cost = 0 if name == 'call_link' else 1.5
    owner = SimpleNamespace(hash=source.destination_hash, identity=peer_identity, get_link_cost=lambda: cost)
    material = source.destination_hash + source.data[32:64]
    assert len(source.data) == 67 and Stamps.stamp_valid(source.data[:32], cost, material)
    for enforce in (True, False):
        for label, tested, expected in (('valid67', raw, True), ('valid64', raw[:-3], True), ('truncated', raw[:-1], False)):
            parsed = packet(tested)
            parsed.destination = owner
            parsed.rssi = parsed.snr = parsed.q = 0
            registered, proofs = [], []
            def send(proof): proof.pack(); proofs.append(proof)
            with patch.object(RNS.Transport, 'LR_STAMPS_ENFORCED', enforce), \
                    patch.object(RNS.Transport, 'register_link', lambda link: registered.append(link)), \
                    patch.object(RNS.Packet, 'send', send), patch.object(RNS.Link, 'start_watchdog', lambda link: None):
                link = RNS.Link.validate_request(owner, parsed.data, parsed)
            if link:
                assert len(registered) == len(proofs) == 1 and len(link.derived_key) == 64
                assert link.link_id == RNS.Link.link_id_from_lr_packet(parsed)
                proof = proofs[0]
                assert peer_identity.validate(proof.data[:64], link.link_id + proof.data[64:96] + peer_identity.get_public_key()[32:] + proof.data[96:])
            record(f'actual_{name}_{label}_enforce{enforce}', expected, link is not None,
                   registrations=len(registered), proof_packets=len(proofs))

report = dict(oracle=importlib.metadata.version('rns'), cases=cases,
              call_integration_included=not args.rns_source,
              compatible=sum(case['compatible'] for case in cases), total=len(cases),
              inputs_sha256={str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in (args.esp_frames, args.linux_frames)},
              scope='Actual ESP B ANN/PR/noncallLR/callLR and Linux ANN emitted bytes. Real official Identity signature+stamp/cost validation, Transport PR enforcement/replay and Link LR enforcement/X25519/HKDF/proof run. Hardware/interface I/O is native fixture ports; official receiving identity/register/send/watchdog are isolated ports. No whole sender return-proof, sockets, device, timing or aggregate memory acceptance.')
args.output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('oracle', 'compatible', 'total')}))
assert all(case['compatible'] for case in cases)
