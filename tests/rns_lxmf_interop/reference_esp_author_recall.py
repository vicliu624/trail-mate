"""Actual ESP path request, verified announce, durable-codec cold author recall and retry."""
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile
import types
from unittest.mock import patch
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey

import LXMF
import RNS
from RNS.vendor import umsgpack
from esp_peer_interop.reference_support import configure

run = configure(corpora=('linux',), outgoing=True)
args, root, output, binary = run.args, run.root, run.output, run.binary
args.outgoing |= args.public_sender
manifest, before, binary_before = run.manifest, run.before, run.binary_hash
RNS.loglevel = RNS.LOG_ERROR
RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
RNS.Transport.STAMP_DESTINATIONS = False
RNS.Transport.STAMPS_ENFORCED = False
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
with patch.object(RNS.Transport, 'register_destination', lambda destination: None):
    author_destination = RNS.Destination(author, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
ratchet_storage = None
if args.public_sender:
    ratchet_storage = tempfile.TemporaryDirectory(prefix='trailmate-official-ratchet-')
    assert author_destination.enable_ratchets(str(Path(ratchet_storage.name) / 'ratchets'))
    assert author_destination.enforce_ratchets()
with patch('time.time', return_value=1794441600.0):
    announcement = author_destination.announce(app_data=umsgpack.packb([b'Recall reference', None]), path_response=True, send=False)
    announcement.pack()
assert RNS.Identity.validate_announce(announcement)
request_destination = RNS.Destination(None, RNS.Destination.OUT, RNS.Destination.PLAIN, RNS.Transport.APP_NAME, 'path', 'request')
# The original peer environment uses these fixed physical key/RNG inputs.
native_public = (X25519PrivateKey.from_private_bytes(bytes(range(0x40, 0x60))).public_key().public_bytes_raw() +
                 Ed25519PrivateKey.from_private_bytes(bytes(range(0xa0, 0xc0))).public_key().public_bytes_raw())
native_transport = hashlib.sha256(native_public).digest()[:16]
corpus_path = Path(args.linux_corpus)
corpus = json.loads(corpus_path.read_text(encoding='utf-8-sig'))
cases = []
with tempfile.TemporaryFile() as errors:
    process = subprocess.Popen(run.command,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, text=True, encoding='utf-8')
    try:
        for original in corpus['cases']:
            if not original['name'].endswith(('_absent', '_nil', '_binary')):
                continue
            wire = bytes.fromhex(original['wire'])
            reference = LXMF.LXMessage.unpack_from_bytes(wire)
            assert reference.signature_validated and reference.source_hash == author_destination.hash
            for mode in (('public_outflow',) if args.public_sender else (('outflow',) if args.outgoing else ('flow', 'flow_tail'))):
                process.stdin.write(' '.join((mode, author.get_public_key().hex(), author_destination.hash.hex(),
                    wire[:16].hex(), wire.hex(), announcement.raw.hex())) + '\n')
                process.stdin.flush()
                result = process.stdout.readline().split()
                assert len(result) == (23 if args.outgoing else 18) and result[0] == ('OUTFLOW' if args.outgoing else 'FLOW'), result
                names = ('unknown_transport_consumed', 'unknown_queued', 'unknown_marked_unverified', 'path_pending_created',
                    'bad_announce_accepted', 'wrong_binding_accepted', 'verified_author_learned', 'path_pending_resolved',
                    'directory_persisted', 'hot_registry_cold_before_recall', 'retried_transport_consumed', 'verified_queued',
                    'retried_marked_unverified', 'forged_message_queued')
                observed = {name: value == '1' for name, value in zip(names, result[1:15])}
                observed['hash'] = result[15]
                observed['text'] = bytes.fromhex(result[17]).decode('utf-8') if result[17] != '-' else ''
                request = RNS.Packet(None, bytes.fromhex(result[16]))
                request_valid = bool(request.unpack() and request.packet_type == RNS.Packet.DATA and
                    request.destination_type == RNS.Destination.PLAIN and request.destination_hash == request_destination.hash and
                    RNS.Transport.parse_path_request(request.data) == (author_destination.hash, native_transport, b'\x44' * 16, None))
                expected = {name: name not in ('bad_announce_accepted', 'wrong_binding_accepted',
                    'retried_marked_unverified', 'forged_message_queued') for name in names}
                if args.outgoing:
                    expected['unknown_queued'] = expected['unknown_marked_unverified'] = False
                compatible = all(observed[name] == expected[name] for name in names)
                compatible &= request_valid and observed['hash'] == reference.hash.hex() and observed['text'] == reference.content.decode('utf-8')
                if args.outgoing:
                    observed['outgoing_built'] = result[18] == '1'
                    observed['outgoing_sent'] = result[19] == '1'
                    observed['outgoing_hash'] = result[20]
                    local_public = bytes.fromhex(result[21])
                    local_identity = RNS.Identity(create_keys=False)
                    assert local_identity.load_public_key(local_public)
                    local_destination = RNS.Destination(local_identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
                    RNS.Identity.remember(bytes(32), local_destination.hash, local_public)
                    outgoing = RNS.Packet(None, bytes.fromhex(result[22]))
                    outgoing_shape = bool(outgoing.unpack() and outgoing.packet_type == RNS.Packet.DATA and
                        outgoing.destination_type == RNS.Destination.SINGLE and outgoing.destination_hash == author_destination.hash)
                    plaintext = author_destination.decrypt(outgoing.data) if outgoing_shape else None
                    assert plaintext is not None, 'Actual outgoing ciphertext did not decrypt upstream'
                    delivery = LXMF.LXMessage.unpack_from_bytes(author_destination.hash + plaintext)
                    observed['outgoing_upstream_signature_valid'] = delivery.signature_validated
                    observed['outgoing_upstream_hash'] = delivery.hash.hex()
                    observed['outgoing_upstream_text'] = delivery.content.decode('utf-8')
                    observed['outgoing_wire'] = result[22]
                    compatible &= (observed['outgoing_built'] and observed['outgoing_sent'] and outgoing_shape and
                        delivery.signature_validated and delivery.hash.hex() == result[20] and
                        delivery.source_hash == local_destination.hash and delivery.fields == ({} if args.public_sender else reference.fields) and
                        delivery.content == reference.content)
                cases.append({'name': original['name'] + '_' + mode, 'compatible': bool(compatible),
                    'wire': wire.hex(), 'announcement': announcement.raw.hex(), 'path_request': result[16],
                    'official_path_request_valid': request_valid, 'observed': observed})
    finally:
        process.stdin.close()
        process.stdout.read()
        native_exit = process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode('utf-8', errors='replace')
        output.with_suffix('.stderr.log').write_text(diagnostics, encoding='utf-8')
report = {
    'source_revision': args.source_revision,
    'native_exit': native_exit, 'compatible': sum(case['compatible'] for case in cases), 'total': len(cases),
    'source_stable': before == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in before},
    'binary_stable': binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(), 'probe_sha256': binary_before,
    'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    'source_manifest': manifest, 'corpus_sha256': run.corpus_hashes,
    'invocation': run.invocation, 'native_command': run.command,
    'corpus_stable': all(hashlib.sha256(Path(name).read_bytes()).hexdigest() == value for name, value in run.corpus_hashes.items()),
    'sanitizer_clean': not any(s in diagnostics for s in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    'scope': 'Actual sendPathRequestForDestination/routeAndSendPacket and PathManager on a LoRa-only send collaborator; actual complete ESP AnnounceIngestor, shared AnnounceVerifier/projection and ESP C signature verifier; actual directory record/flush/serialization/reopen plus complete adapter findOrLoadPeerByDestinationHash, shared PeerDirectoryService/Core, and complete envelope retry/queue. Blob I/O is an in-memory port; signature and public keys enter the registry only through the production verified-ingestor/projection. No physical RF/socket, full announce adapter wrapper, outgoing message discovery/action, decryption or business-store durability claim.',
    'cases': cases,
}
if args.outgoing:
    report['scope'] += ' Outgoing coverage starts from an unknown destination address without receiving a message first, then actual packet signing/encryption/route sends to the verified/recalled recipient. Curve25519 is an explicitly substituted OpenSSL host port with deterministic test ephemeral bytes; actual ESP signing and shared KDF/Token/envelope code remain linked. Official RNS decrypts and LXMF verifies the final ciphertext. This mode does not cover a full link handshake.'
    if not args.public_sender:
        report['scope'] += ' Lower-level outgoing mode enters sendPathRequestForDestination directly; it does not exercise the public sender dispatcher.'
if args.public_sender:
    report['scope'] += ' Public-sender mode additionally executes the complete actual sendTextToReticulumDestination/sendTextDetailed/dispatchLxmfPayload methods. Its official recipient advertises a ratchet and enforces ratchet decryption. Active-link/propagation selections and link fallback are explicit unexecuted collaborators, not handshake coverage.'
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'binary_stable', 'sanitizer_clean')}))
for case in cases:
    if not case['compatible']:
        print(case['name'], json.dumps(case['observed']))
raise SystemExit(0 if len(cases) == (12 if args.outgoing else 24) and native_exit == 0 and report['source_stable'] and report['binary_stable'] and report['corpus_stable'] and report['sanitizer_clean'] and all(c['compatible'] for c in cases) else 1)
