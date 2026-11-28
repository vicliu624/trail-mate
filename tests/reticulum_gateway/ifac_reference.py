"""Generate/verify deterministic wire vectors with Python Reticulum 1.5.4.

No Reticulum instance, network connection, identity file or real credentials.
Run in an environment with rns==1.5.4; --check verifies the committed fixture.
"""
import argparse
import pathlib
import hashlib
import json
import os
import subprocess
import tempfile
import sys
import types

import RNS


def generate():
    assert RNS.__version__ == "1.5.4", "Use the pinned RNS reference version"
    profiles = [("trail", "", 8), ("", "example-passphrase", 16)]
    profiles += [("trail", "example-passphrase", n) for n in (1, 8, 16, 32, 64)]
    profiles += [("réseau", "示例密码", 16)]
    lines = ["# RNS 1.5.4: name_utf8_hex\tpass_utf8_hex\ttag_bytes\tplain_hex\twire_hex"]
    for name, password, size in profiles:
        origin = b"".join(RNS.Identity.full_hash(s.encode("utf-8"))
                          for s in (name, password) if s)
        key = RNS.Cryptography.hkdf(length=64,
            derive_from=RNS.Identity.full_hash(origin),
            salt=RNS.Reticulum.IFAC_SALT, context=None)
        interface = types.SimpleNamespace(ifac_size=size, ifac_key=key,
            ifac_identity=RNS.Identity.from_bytes(key))
        for length in (3, 19, 500):
            plain = bytes([0x14, 0x02]) + bytes(i % 256 for i in range(length - 2))
            wire = RNS.Transport.handle_outgoing_ifac(interface, plain)
            valid, decoded = RNS.Transport.handle_ifac(wire, interface)
            assert valid and decoded == plain
            lines.append("\t".join((name.encode().hex(), password.encode().hex(),
                                    str(size), plain.hex(), wire.hex())))
    return "\n".join(lines) + "\n"


def verify_carrier(command):
    """Exercise actual carrier captures with the explicitly installed 1.6 oracle."""
    assert RNS.__version__ == '1.6.0', 'Carrier mode uses the existing RNS 1.6.0 SDK explicitly'
    RNS.loglevel = RNS.LOG_CRITICAL
    binary = pathlib.Path(command[0])
    before = hashlib.sha256(binary.read_bytes()).hexdigest()
    count = 0
    violations = []
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors,
                                   text=True, encoding='utf-8')
        try:
            def profile(name, password, size):
                origin = b''.join(RNS.Identity.full_hash(value.encode()) for value in (name, password) if value)
                key = RNS.Cryptography.hkdf(length=64, derive_from=RNS.Identity.full_hash(origin),
                                           salt=RNS.Reticulum.IFAC_SALT, context=None)
                return types.SimpleNamespace(ifac_size=size, ifac_key=key, ifac_identity=RNS.Identity.from_bytes(key),
                                             ifac_violation=violations.append)

            def run(carrier, operation, name, password, size, payload, expected, accepted, capacity, parsed):
                nonlocal count
                fields = [carrier, operation, name.encode().hex() or '-', password.encode().hex() or '-', str(size * 8), payload.hex() or '-']
                process.stdin.write(' '.join(fields) + '\n')
                process.stdin.flush()
                values = process.stdout.readline().split()
                assert len(values) == 5, (carrier, operation, values, process.poll())
                actual = b'' if values[4] == '-' else bytes.fromhex(values[4])
                assert (values[0] == '1') == accepted, (carrier, operation, len(payload), size, values[:4])
                assert int(values[1]) == capacity and int(values[3]) == parsed, (carrier, operation, values[:4])
                assert actual == expected, (carrier, operation, len(payload), size)
                if carrier == 'lora' and operation == 'tx' and accepted:
                    assert int(values[2]) == (1 if len(expected) <= 254 else 2)
                count += 1

            vectors = pathlib.Path(__file__).with_name('ifac_vectors.tsv').read_text().splitlines()
            for line in vectors:
                if not line or line.startswith('#'): continue
                name_hex, pass_hex, size, plain_hex, wire_hex = line.split('\t')
                name, password = bytes.fromhex(name_hex).decode(), bytes.fromhex(pass_hex).decode()
                size, plain, frozen_wire = int(size), bytes.fromhex(plain_hex), bytes.fromhex(wire_hex)
                interface = profile(name, password, size)
                wire = RNS.Transport.handle_outgoing_ifac(interface, plain)
                assert wire == frozen_wire, 'Existing 1.5.4 vector bytes differ from this explicit 1.6 oracle'
                assert RNS.Transport.handle_ifac(wire, interface) == (True, plain)
                for carrier in ('lora', 'auto'):
                    capacity = min(500, 508 - size) if carrier == 'lora' else 500
                    fits = len(plain) <= capacity
                    run(carrier, 'tx', name, password, size, plain, wire if fits else b'', fits, capacity, 0)
                    run(carrier, 'rx', name, password, size, wire, plain if fits else b'', fits, capacity, int(fits))

            for carrier in ('lora', 'auto'):
                name, password, size = 'carrier-test', 'synthetic-pass', 64
                capacity = 444 if carrier == 'lora' else 500
                # Valid Header1 DATA bytes, including a maximum packet for the
                # actually bound carrier. Ordinary RNS parsing follows IFAC.
                plain = bytes(2) + bytes([0x33]) * 16 + bytes(1) + bytes(capacity - 19)
                interface = profile(name, password, size)
                wire = RNS.Transport.handle_outgoing_ifac(interface, plain)
                packet = RNS.Packet(None, plain)
                assert packet.unpack()
                run(carrier, 'tx', name, password, size, plain, wire, True, capacity, 0)
                run(carrier, 'rx', name, password, size, wire, plain, True, capacity, 1)
                if carrier == 'auto':
                    # The UDP port emulates bounded recvfrom truncation. A
                    # valid 564-byte private prefix plus one byte must never
                    # authenticate after truncation or reach the parser.
                    run(carrier, 'rx', name, password, size, wire + b'\x00', b'', False, capacity, 0)
                run(carrier, 'tx', name, password, size, plain + b'\x00', b'', False, capacity, 0)
                run(carrier, 'rx', name, password, size, plain, b'', False, capacity, 0)
                run(carrier, 'rx', name, 'foreign-pass', size, wire, b'', False, capacity, 0)
                for invalid in (wire[:-1], wire[:-1] + bytes([wire[-1] ^ 1])):
                    assert not RNS.Transport.handle_ifac(invalid, interface)[0]
                    run(carrier, 'rx', name, password, size, invalid, b'', False, capacity, 0)
                public = bytes(2) + bytes([0x33]) * 16 + bytes(1)
                run(carrier, 'tx', '', '', 0, public, public, True, 500, 0)
                run(carrier, 'rx', '', '', 0, public, public, True, 500, 1)
                run(carrier, 'rx', '', '', 0, wire, b'', False, 500, 0)
                queued_plain = plain[:320]
                queued_wire = RNS.Transport.handle_outgoing_ifac(interface, queued_plain)
                run(carrier, 'same_rx', name, password, size, queued_wire, queued_plain, True, capacity, 1)
                run(carrier, 'retire_rx', name, password, size, queued_wire, b'', False, capacity, 0)
            process.stdin.close()
            code = process.wait()
        finally:
            if process.poll() is None:
                process.stdin.close()
                process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode(errors='replace')
    assert code == 0, diagnostics
    assert len(violations) >= 4, 'The official negative controls must reach IFAC violation reporting'
    assert not any(marker in diagnostics for marker in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')), diagnostics
    assert hashlib.sha256(binary.read_bytes()).hexdigest() == before
    print(json.dumps({'oracle': 'RNS ' + RNS.__version__, 'carrier_controls': count, 'native_exit': code,
                      'sanitizer_clean': True, 'binary_stable': True,
                      'scope': 'Actual ESP LoRa/RNode and Auto carrier methods with software IO ports; not RF, full Link/Resource or whole Issue89 acceptance'}))


def verify_worker(binary):
    """Use the same installed oracle for real Worker captures and Link signals."""
    assert RNS.__version__ == '1.6.0', 'Worker mode explicitly requires the existing RNS 1.6.0 SDK'
    before = hashlib.sha256(binary.read_bytes()).hexdigest()
    vectors = pathlib.Path(__file__).with_name('ifac_vectors.tsv')
    command = [str(binary), '--reticulum-carrier', str(vectors)]
    native = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace',
                            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=1:halt_on_error=1',
                                 'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'})
    if native.returncode:
        sys.stderr.write(native.stdout + native.stderr)
    assert native.returncode == 0, native.returncode
    worker = [line.split() for line in native.stdout.splitlines() if line.startswith('WORKER_IFAC_CAPTURE ')]
    signals = [line.split() for line in native.stdout.splitlines() if line.startswith('MTU_SIGNAL_CAPTURE ')]
    assert len(worker) == len(signals) == 1, native.stdout
    name, password = 'worker-profile', 'worker-test-secret'
    origin = RNS.Identity.full_hash(name.encode()) + RNS.Identity.full_hash(password.encode())
    key = RNS.Cryptography.hkdf(length=64, derive_from=RNS.Identity.full_hash(origin),
                               salt=RNS.Reticulum.IFAC_SALT, context=None)
    interface = types.SimpleNamespace(ifac_size=16, ifac_key=key, ifac_identity=RNS.Identity.from_bytes(key))
    wire, plain = map(bytes.fromhex, worker[0][1:])
    assert RNS.Transport.handle_ifac(wire, interface) == (True, plain)
    assert RNS.Transport.handle_outgoing_ifac(interface, plain) == wire
    packet = RNS.Packet(None, plain)
    assert packet.unpack() and packet.packet_type == RNS.Packet.DATA and packet.destination_type == RNS.Destination.PLAIN
    view = RNS.Transport.parse_path_request(packet.data)
    assert view and view[0] == bytes([0x89]) * 16 and len(view[2]) == 16 and view[3] is None
    request_raw, proof_raw, peer_public = map(bytes.fromhex, signals[0][1:])
    request, proof = RNS.Packet(None, request_raw), RNS.Packet(None, proof_raw)
    assert request.unpack() and proof.unpack()
    assert request.packet_type == RNS.Packet.LINKREQUEST and len(request.data) == 67 and len(proof.data) == 99
    signalling = RNS.Link.signalling_bytes(444, RNS.Link.MODE_AES256_CBC)
    assert request.data[64:] == proof.data[96:] == signalling
    link_id = RNS.Link.link_id_from_lr_packet(request)
    assert proof.destination_hash == link_id
    identity = RNS.Identity(create_keys=False)
    assert identity.load_public_key(peer_public)
    assert identity.validate(proof.data[:64], link_id + proof.data[64:96] + peer_public[32:] + signalling)
    assert 'Resource delivered within444' in native.stdout
    assert not any(marker in native.stderr for marker in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')), native.stderr
    assert hashlib.sha256(binary.read_bytes()).hexdigest() == before
    print(native.stdout, end='')
    print(json.dumps({'oracle': 'RNS ' + RNS.__version__, 'native_exit': 0, 'official_worker_private_capture': 1,
                      'official_link_signal_and_signature': 1, 'negotiated_mtu': 444, 'sanitizer_clean': True,
                      'scope': 'Actual Linux radio carrier/Worker descriptor binding and native Link/Resource controls; software IO, no RF or application-store durability claim'}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument('--carrier-probe', type=pathlib.Path,
                        help='Actual software carrier target; explicitly uses the installed RNS 1.6.0 oracle')
    parser.add_argument('--worker-probe', type=pathlib.Path,
                        help='Existing Linux worker test target with the finite Reticulum carrier selection')
    args = parser.parse_args()
    if args.carrier_probe:
        assert not args.check and not args.worker_probe
        verify_carrier([str(args.carrier_probe)])
        raise SystemExit(0)
    if args.worker_probe:
        assert not args.check
        verify_worker(args.worker_probe)
        raise SystemExit(0)
    target = pathlib.Path(__file__).with_name("ifac_vectors.tsv")
    data = generate()
    if args.check:
        assert target.read_text(encoding="utf-8") == data
        print("24 IFAC vectors match Python Reticulum 1.5.4")
    else:
        target.write_text(data, encoding="utf-8")
