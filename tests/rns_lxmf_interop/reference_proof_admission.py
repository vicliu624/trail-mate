"""Official RNS proof bytes through the ESP admission and receipt branches."""
import argparse
import importlib.metadata
import json
from pathlib import Path
import subprocess
import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
args = parser.parse_args()
receiver = RNS.Identity(create_keys=False)
assert receiver.load_private_key(bytes(range(64)))
destination = RNS.Destination(receiver, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.known_ratchets[destination.hash] = None  # Explicit no-ratchet peer; no live transport/store.
original = RNS.Packet(destination, b'Official pending DirectPacket proof admission')
original.pack()
packet_hash = original.get_hash()
proof_destination = original.generate_proof_destination()
signature = receiver.sign(packet_hash)

def proof(data, context=RNS.Packet.NONE):
    packet = RNS.Packet(proof_destination, data, packet_type=RNS.Packet.PROOF, context=context)
    packet.pack()
    return packet.raw

implicit = proof(signature)
explicit = proof(packet_hash + signature)
forged = proof(bytes([signature[0] ^ 1]) + signature[1:])
wrong_hash = proof(bytes([packet_hash[0] ^ 1]) + packet_hash[1:] + signature)
wrong_destination = bytearray(implicit)
wrong_destination[2] ^= 1
wrong_context = proof(signature, RNS.Packet.RESOURCE)
cases = []
for bearer in (1, 2):
    for name, first, final, pending, first_admitted, first_handled in [
        ('implicit', implicit, implicit, 1, 1, 1),
        ('explicit', explicit, explicit, 1, 1, 1),
        ('forged_then_valid', forged, implicit, 1, 1, 0),
        ('wrong_hash_then_valid', wrong_hash, explicit, 1, 1, 0),
        ('malformed_then_valid', proof(b'xx'), implicit, 1, 1, 0),
        ('unsolicited', implicit, explicit, 0, 0, 0),
        ('wrong_destination', bytes(wrong_destination), implicit, 1, 0, 0),
        ('wrong_context', wrong_context, implicit, 1, 0, 0),
    ]:
        cases.append({'name': ('tcp' if bearer == 1 else 'auto') + '_' + name,
                      'first': first, 'final': final, 'pending': pending, 'bearer': bearer,
                      'first_admitted': first_admitted, 'first_handled': first_handled})
request = ''.join(f"{receiver.get_public_key()[32:].hex()} {packet_hash.hex()} {c['first'].hex()} {c['final'].hex()} {c['pending']} {c['bearer']}\n" for c in cases)
command = [args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
process = subprocess.run(command, input=request, text=True, encoding='utf-8', errors='replace', capture_output=True, check=True)
Path(args.output + '.stderr.log').write_text(process.stderr, encoding='utf-8')
observations = [json.loads(line) for line in process.stdout.splitlines()]
assert len(observations) == len(cases)
results = []
for case, observed in zip(cases, observations):
    expected = {'first_admitted': case['first_admitted'], 'first_handled': case['first_handled'],
                'pending_after_first': case['pending'] - case['first_handled'],
                'final_admitted': int(bool(case['pending'] and not case['first_handled'])),
                'final_handled': int(bool(case['pending'] and not case['first_handled'])),
                'delivered': case['pending'], 'message_id': 99 if case['pending'] else 0,
                'pending': 0, 'replay_admitted': 0}
    results.append({'name': case['name'], 'observed': observed, 'expected': expected,
                    'compatible': observed == expected})
report = {'source_revision': args.source_revision, 'oracle': {'rns': importlib.metadata.version('rns')},
          'scope': 'Actual ESP Wi-Fi gate and DirectPacket receipt handler branch, real delivery ledger and OpenSSL signature verifier. Tests both bearer enum values. TCP/Auto socket framing, target ESP Ed25519 backend and hardware are not exercised.',
          'compatible': sum(c['compatible'] for c in results), 'total': len(results), 'cases': results}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: value for key, value in report.items() if key != 'cases'}, indent=2))
raise SystemExit(0 if all(c['compatible'] for c in results) else 1)
