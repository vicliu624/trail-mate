"""Complete public ESP discovery/send path with a real official RNS Link receiver."""
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile
import threading
import types
from unittest.mock import patch

import LXMF
import RNS
from RNS.vendor import umsgpack
from esp_peer_interop.reference_support import configure

run = configure()
args, root, output, binary = run.args, run.root, run.output, run.binary
manifest, before, binary_hash = run.manifest, run.before, run.binary_hash
RNS.loglevel = RNS.LOG_ERROR
RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
RNS.Transport.STAMP_DESTINATIONS = False
RNS.Transport.STAMPS_ENFORCED = False
RNS.Transport.LR_STAMPS_ENFORCED = False
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
interface = types.SimpleNamespace(HW_MTU=500, reports_phy_stats=False)
runtime = types.SimpleNamespace(is_connected_to_shared_instance=False, is_blackholed=lambda identity_hash: False,
    get_packet_rssi=lambda packet_hash: None, get_packet_snr=lambda packet_hash: None, get_packet_q=lambda packet_hash: None)
path_destination = RNS.Destination(None, RNS.Destination.OUT, RNS.Destination.PLAIN, RNS.Transport.APP_NAME, 'path', 'request')
cases = []
with tempfile.TemporaryFile() as errors:
    process = subprocess.Popen(run.command,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, text=True, encoding='utf-8')
    try:
        for text, relayed in [('A', False), ('Official Link 中文', False), ('x' * 255, False),
                              ('中' * 85, False), ('Relayed official Link', True), ('转发链路', True)]:
            with patch.object(RNS.Transport, 'register_destination', lambda destination: None):
                destination = RNS.Destination(author, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            destination.set_proof_strategy(RNS.Destination.PROVE_ALL)
            with patch('time.time', return_value=1794441600.0):
                announcement = destination.announce(app_data=umsgpack.packb([b'Official non-ratchet Link recipient', None]), path_response=True, send=False)
                if relayed:
                    announcement.header_type = RNS.Packet.HEADER_2
                    announcement.transport_type = RNS.Transport.TRANSPORT
                    announcement.transport_id = b'\x77' * 16
                    announcement.hops = 2
                    announcement.flags = announcement.get_packed_flags()
                announcement.pack()
            received_announcement = RNS.Packet(None, announcement.raw)
            assert received_announcement.unpack() and RNS.Identity.validate_announce(received_announcement)
            process.stdin.write(' '.join(('link_public', author.get_public_key().hex(), destination.hash.hex(),
                destination.hash.hex(), text.encode().hex(), announcement.raw.hex())) + '\n')
            process.stdin.flush()
            initial = process.stdout.readline().split()
            assert len(initial) == 5 and initial[:2] == ['PATH', '0'] and initial[3] == '1', initial
            request = RNS.Packet(None, bytes.fromhex(initial[4]))
            assert request.unpack() and request.destination_hash == path_destination.hash
            parsed_request = RNS.Transport.parse_path_request(request.data)
            pending = process.stdout.readline().split()
            assert len(pending) == 8 and pending[:4] == ['LINK_REQUEST', '1', '1', '0'], pending
            message_id = int(pending[4])
            native_link_id = bytes.fromhex(pending[5])
            local_public = bytes.fromhex(pending[6])
            assert parsed_request == (destination.hash, hashlib.sha256(local_public).digest()[:16], b'\x44' * 16, None)
            local_identity = RNS.Identity(create_keys=False)
            assert local_identity.load_public_key(local_public)
            local_destination = RNS.Destination(local_identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            RNS.Identity.remember(bytes(32), local_destination.hash, local_public)
            link_request = RNS.Packet(None, bytes.fromhex(pending[7]))
            assert link_request.unpack() and link_request.packet_type == RNS.Packet.LINKREQUEST
            assert RNS.Link.link_id_from_lr_packet(link_request) == native_link_id
            assert link_request.header_type == (RNS.Packet.HEADER_2 if relayed else RNS.Packet.HEADER_1)
            link_request.destination = destination
            link_request.receiving_interface = interface
            emitted = []
            def capture(packet):
                packet.pack()
                emitted.append(bytes(packet.raw))
            def received(raw, owner):
                packet = RNS.Packet(None, raw)
                assert packet.unpack()
                if isinstance(owner, RNS.Link):
                    packet.link = owner
                else:
                    packet.destination = owner
                packet.receiving_interface = interface
                return packet
            callback_done = threading.Event()
            deliveries = []
            def materialise(plaintext, packet):
                try:
                    deliveries.append(LXMF.LXMessage.unpack_from_bytes(plaintext))
                finally:
                    callback_done.set()
            with patch.object(RNS.Packet, 'send', capture), patch.object(RNS.Link, 'start_watchdog', lambda self: None), \
                 patch.object(RNS.Transport, 'register_link', lambda link: None), \
                 patch.object(RNS.Reticulum, 'get_instance', return_value=runtime), patch('time.time', return_value=1794441600.0):
                oracle_diagnostics = []
                with patch.object(RNS, 'log', lambda message, *args, **kwargs: oracle_diagnostics.append(str(message))), \
                     patch.object(RNS, 'loglevel', RNS.LOG_EXTREME):
                    link = RNS.Link.validate_request(destination, link_request.data, link_request)
                assert link is not None and link.status == RNS.Link.HANDSHAKE and len(emitted) == 1, {
                    'logs': oracle_diagnostics, 'link_is_none': link is None, 'status': getattr(link, 'status', None),
                    'expected_status': RNS.Link.HANDSHAKE, 'proofs': len(emitted), 'request_size': len(link_request.data), 'ec_size': RNS.Link.ECPUBSIZE}
                link.set_packet_callback(materialise)
                proof_wire = bytearray(emitted.pop())
                proof_wire[1] = 2 if relayed else 0  # Carrier hop metadata, outside the signed LR proof.
                process.stdin.write('PROOF ' + proof_wire.hex() + '\n')
                process.stdin.flush()
                response = process.stdout.readline().split()
                assert response[:7] == ['LINK_FRAMES', '0', '1', '1', '1', '0', '3'], response
                assert len(response) == 10
                packets = [received(bytes.fromhex(value), link) for value in response[7:]]
                assert [packet.context for packet in packets] == [RNS.Packet.LRRTT, RNS.Packet.NONE, RNS.Packet.LINKIDENTIFY]
                link.rtt_packet(packets[0])
                assert link.status == RNS.Link.ACTIVE and link.rtt == 0.5
                link.receive(packets[1])
                assert callback_done.wait(2) and len(deliveries) == 1, 'Official Link did not deliver LXMF'
                link.receive(packets[2])
                assert link.get_remote_identity().get_public_key() == local_public
                delivery = deliveries[0]
                assert delivery.signature_validated and delivery.content.decode() == text
                assert delivery.destination_hash == destination.hash and delivery.source_hash == local_destination.hash
                assert int.from_bytes(delivery.hash[-4:], 'big') == message_id
                assert len(emitted) == 1, emitted
                receipt = received(emitted[0], link)
                assert receipt.packet_type == RNS.Packet.PROOF and receipt.context == RNS.Packet.NONE
                process.stdin.write('RECEIPT ' + emitted[0].hex() + '\n')
                process.stdin.flush()
                done = process.stdout.readline().split()
                assert done == ['DONE', '0', '0', '1', '0', '1', '0', '0'], done
            cases.append({'text': text, 'relayed_header2': relayed, 'compatible': True,
                'unknown_initial_result': initial[:4], 'path_request': initial[4], 'announcement': announcement.raw.hex(),
                'link_request': pending[7], 'link_id': native_link_id.hex(), 'handshake_proof': proof_wire.hex(),
                'native_link_response': response, 'message_hash': delivery.hash.hex(), 'message_id': message_id,
                'upstream_signature_valid': delivery.signature_validated, 'upstream_body': delivery.content.decode(),
                'receipt': receipt.raw.hex(), 'native_done': done})
    finally:
        process.stdin.close()
        process.stdout.read()
        native_exit = process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode('utf-8', errors='replace')
        output.with_suffix('.stderr.log').write_text(diagnostics, encoding='utf-8')
report = {'source_revision': args.source_revision, 'native_exit': native_exit, 'compatible': len(cases), 'total': 6,
    'invocation': run.invocation, 'native_command': run.command,
    'source_stable': before == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in before},
    'binary_stable': binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(), 'probe_sha256': binary_hash,
    'source_manifest': manifest, 'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    'sanitizer_clean': not any(s in diagnostics for s in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    'scope': 'Complete actual ESP public destination/text/dispatch, path request/route, verified AnnounceIngestor/projection, directory codec/reopen/cold lookup, Link session admission/request/ID/handshake/proof/KDF/RTT/deferred flush/identify/packet proof ledger/outcome. Actual official RNS.Link receiver handshakes, decrypts, identifies, callbacks into official LXMF and generates the real delivery proof. Positive/negative proof and exactly-once outcome observations use actual production code. Carrier capture/hop metadata, clock, blob I/O, event sink and OpenSSL X25519 host port are explicit collaborators; no RF/socket/hardware durability claim. Network stamp enforcement is off and retained under G01.',
    'cases': cases}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'binary_stable', 'sanitizer_clean')}))
raise SystemExit(0 if len(cases) == 6 and native_exit == 0 and report['source_stable'] and report['binary_stable'] and report['sanitizer_clean'] else 1)
