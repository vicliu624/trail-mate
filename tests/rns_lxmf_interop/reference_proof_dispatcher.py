"""Official proofs through carrier queues, complete dispatcher and ESP verifier."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import types

import RNS
from RNS.Interfaces.TCPInterface import HDLC

RNS.loglevel = RNS.LOG_ERROR
root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
binary = Path(args.probe_local_file)
build = binary.parent
output = Path(args.output)
manifest = json.loads((build / 'generation_manifest.json').read_text(encoding='utf-8'))
for name, digest in manifest['source_sha256'].items():
    assert hashlib.sha256((root / name).read_bytes()).hexdigest() == digest, name + ' changed after compile generation'
receiver = RNS.Identity(create_keys=False)
assert receiver.load_private_key(bytes(range(64)))
destination = RNS.Destination(receiver, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.known_ratchets[destination.hash] = None
original = RNS.Packet(destination, b'Independent TCP pending DirectPacket receipt')
original.pack()
packet_hash = original.get_hash()
proof_destination = original.generate_proof_destination()
signature = receiver.sign(packet_hash)

def proof(data, context=RNS.Packet.NONE):
    packet = RNS.Packet(proof_destination, data, packet_type=RNS.Packet.PROOF, context=context)
    packet.pack()
    return packet.raw

implicit, explicit = proof(signature), proof(packet_hash + signature)
forged = proof(bytes([signature[0] ^ 1]) + signature[1:])
wrong_hash = proof(bytes([packet_hash[0] ^ 1]) + packet_hash[1:] + signature)
wrong_destination = bytearray(implicit)
wrong_destination[2] ^= 1

def oracle_wire(raw, mode):
    if mode == 2:
        return raw  # AutoInterface data datagrams carry ordinary RNS wire.
    if mode:
        origin = b''.join(RNS.Identity.full_hash(text.encode('utf-8'))
                          for text in ('trail-proof', 'reference-ifac-proof'))
        key = RNS.Cryptography.hkdf(length=64, derive_from=RNS.Identity.full_hash(origin),
                                    salt=RNS.Reticulum.IFAC_SALT, context=None)
        interface = types.SimpleNamespace(ifac_size=64, ifac_key=key, ifac_identity=RNS.Identity.from_bytes(key))
        protected = RNS.Transport.handle_outgoing_ifac(interface, raw)
        valid, decoded = RNS.Transport.handle_ifac(protected, interface)
        assert valid and decoded == raw
    else:
        protected = raw
    return bytes([HDLC.FLAG]) + HDLC.escape(protected) + bytes([HDLC.FLAG])

cases = []
for mode in (0, 1, 2):
    for name, first, final, pending, admitted, handled in [
        ('implicit', implicit, implicit, 1, 1, 1),
        ('explicit', explicit, explicit, 1, 1, 1),
        ('forged_then_valid', forged, implicit, 1, 1, 0),
        ('wrong_hash_then_valid', wrong_hash, explicit, 1, 1, 0),
        ('malformed_then_valid', proof(b'xx'), implicit, 1, 1, 0),
        ('unsolicited', implicit, explicit, 0, 0, 0),
        ('wrong_destination', bytes(wrong_destination), implicit, 1, 0, 0),
        ('wrong_context', proof(signature, RNS.Packet.RESOURCE), implicit, 1, 0, 0),
    ]:
        cases.append({'name': ('auto_udp_' if mode == 2 else 'tcp_ifac_' if mode else 'tcp_public_') + name,
                      'first': first, 'final': final, 'pending': pending, 'mode': mode,
                      'first_admitted': admitted, 'first_handled': handled})
second_original = RNS.Packet(destination, b'Independent second pending receipt')
second_original.pack()
second_hash = second_original.get_hash()
second_proof = RNS.Packet(second_original.generate_proof_destination(), second_hash + receiver.sign(second_hash),
                          packet_type=RNS.Packet.PROOF, context=RNS.Packet.NONE)
second_proof.pack()
for mode in (0, 1, 2):
    cases.append({'name': ('auto_udp_' if mode == 2 else 'tcp_ifac_' if mode else 'tcp_public_') + 'other_pending_survives',
                  'first': implicit, 'final': bytes(second_proof.raw), 'pending': 2, 'mode': mode,
                  'first_admitted': 1, 'first_handled': 1, 'secondary_hash': second_hash})
expanded = []
own_transport = b'\x44' + bytes(15)
RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=False)
RNS.Transport.identity = types.SimpleNamespace(hash=own_transport)
for mode in (0, 1, 2):
    for name, transport in (('header1_transport_control', None), ('own_transport', own_transport),
                            ('other_transport_then_valid', bytes([0x99]) * 16)):
        raw = explicit
        if transport is not None:
            RNS.Transport.identity.hash = transport
            raw = RNS.Transport.mangle_hops(raw, 0, transport_insert=True)
            RNS.Transport.identity.hash = own_transport
        parsed = RNS.Packet(None, raw)
        assert parsed.unpack()
        allowed = int(bool(RNS.Transport.packet_filter(parsed)))
        assert allowed == int(transport is None or transport == own_transport)
        cases.append({'name': f'transport_{mode}_{name}', 'first': raw, 'final': explicit,
                      'pending': 1, 'mode': mode, 'first_admitted': allowed, 'first_handled': allowed})
for phase in ('screen', 'sleep', 'saver', 'nomad', 'call'):
    for original_case in cases:
        item = dict(original_case)
        item['name'] = phase + '_' + item['name']
        item['phase'] = phase
        expanded.append(item)
cases = expanded
request = ''.join(f"{receiver.get_public_key()[32:].hex()} {packet_hash.hex()} {case['first'].hex()} {case['final'].hex()} {case['pending']} {case['mode']} {oracle_wire(case['first'], case['mode']).hex()} {oracle_wire(case['final'], case['mode']).hex()} {case.get('secondary_hash', b'').hex() or '-'} {case['phase']}\n" for case in cases)
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
native = subprocess.run(command,
                        input=request, text=True, encoding='utf-8', errors='replace', capture_output=True)
output.with_suffix('.stderr.log').write_text(native.stderr, encoding='utf-8')
if native.returncode:
    output.write_text(json.dumps({'native_exit': native.returncode, 'diagnostics': native.stderr}, indent=2), encoding='utf-8')
    raise SystemExit(native.returncode)
observations = [json.loads(line) for line in native.stdout.splitlines() if line.startswith('{')]
assert len(observations) == len(cases), native.stdout
results = []
for case, observed in zip(cases, observations):
    expected = {'first_admitted': case['first_admitted'], 'first_handled': case['first_handled'],
                'pending_after_first': case['pending'] - case['first_handled'],
                'final_admitted': int(bool(case['pending'] and not case['first_handled'])),
                'final_handled': int(bool(case['pending'] and not case['first_handled'])),
                'delivered': case['pending'], 'message_id': 99 if case['pending'] else 0,
                'pending': 0, 'replay_admitted': 0}
    if case['pending'] == 2:
        expected.update(final_admitted=1, final_handled=1, message_id=100)
    results.append({'name': case['name'], 'observed': observed, 'expected': expected, 'compatible': observed == expected})
for name, digest in manifest['source_sha256'].items():
    assert hashlib.sha256((root / name).read_bytes()).hexdigest() == digest, name + ' changed during replay'
assert binary_before == hashlib.sha256(binary.read_bytes()).hexdigest()
clean = not any(marker in native.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
report = {'source_revision': args.source_revision, 'head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
          'oracle': {'rns': importlib.metadata.version('rns')}, 'source_manifest': manifest,
          'probe_sha256': binary_before, 'native_exit': native.returncode, 'source_stable': True,
          'compatible': sum(case['compatible'] for case in results), 'total': len(results), 'sanitizer_diagnostics_absent': clean,
          'sanitizer_scope': 'C++ transport/queue/proof code ASan+UBSan; legacy C Ed25519 ASan only, separate strict-shift UBSan limitation retained.',
          'native_call_filter_controls': 24,
          'observation_fields': 'admitted fields are Wi-Fi gate eligibility with the selected budget; handled fields are actual complete dispatcher results. The dispatcher always runs, independently of the gate observation.',
          'scope': 'Actual Arduino TCP send HDLC/IFAC, socket-read, priority classifier, RingBuffer enqueue/poll; actual Auto UDP receiveData and queue/poll for a discovered peer; Wi-Fi gate, DirectPacket receipt branch, real ledger and ESP LxmfIdentity::verify/C backend. Socket readiness/bytes/time, Auto bootstrap/discovery and final notifier are collaborators. No C6 TCP, physical network or durable application-store certification.',
          'cases': results}
report['scope'] += ' Actual full processOneRadioPacket, RuntimeBudget policy, shared parser/router/production-sized packet filter; call/sleep/saver/nomad/screen UI state and unrelated business/discovery handlers are collaborators. Twenty-four native filter controls preserve current-call Link traffic and reject unrelated Link, non-Proof, non-Single, other receipt-kind and foreign-transport Link traffic, while preserving the Announce transport exception. Announce handlers in these native filter controls are collaborators. '
report['scope'] += ' Product outgoing full TCP bytes match official RNS1.6 IFAC+HDLC encoding; receive injects independently official-encoded frames.'
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'sanitizer_diagnostics_absent')}))
raise SystemExit(0 if clean and all(case['compatible'] for case in results) else 1)
