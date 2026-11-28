"""Official RNS/LXMF direct-wire oracle for actual ESP receive/commit timing.

Baseline mode records an existing bug as reproduced, not accepted production
behaviour. The STORE_DEFER operation withholds the callback, modelling the port
boundary only; it does not claim to execute ChatService or a disk failure.
"""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
from unittest.mock import patch

import LXMF
import RNS
from RNS.Cryptography import Token

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--expect-premature-proof', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
manifest = json.loads(binary.with_name('generation_manifest.json').read_text(encoding='utf-8'))
def hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
before = hashes()
assert before == manifest['source_sha256'], 'Sources changed since configuration'
oracle_script_hash = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
for name, digest in manifest['generated_files_sha256'].items():
    assert hashlib.sha256(binary.with_name(name).read_bytes()).hexdigest() == digest, name
versions = {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')}
for line in (Path(__file__).with_name('requirements-reference.txt')).read_text().splitlines():
    if line.strip() and not line.startswith('#'):
        name, version = line.split('==')
        assert importlib.metadata.version(name) == version, line
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
RNS.loglevel = RNS.LOG_ERROR
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
cases, exits = [], []
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
diagnostics = ''
class ResourceLink:
    """Explicit Link crypto collaborator; resource construction stays official."""
    mtu, mdu, traffic_timeout_factor, rtt = 500, 431, 6, 0.1
    type = RNS.Destination.LINK
    hash = link_id = bytes(range(16))
    def encrypt(self, data):
        return Token(bytes(range(64))).encrypt(data)
    def validate(self, signature, data):
        return self.identity.validate(signature, data)

resource_data = b'G03 independent resource identity'
resource = RNS.Resource(resource_data, ResourceLink(),
                        advertise=False, auto_compress=False)
assert resource.expected_proof == RNS.Identity.full_hash(resource_data + resource.hash)
assert len(resource.hash) == len(resource.expected_proof) == 32
assert resource.hash != resource.expected_proof
resource_contract = dict(resource_hash=resource.hash.hex(), expected_proof=resource.expected_proof.hex(),
    standard_resource_prf_payload=(resource.hash + resource.expected_proof).hex(), independent=True)
direct_scenarios = ('STORE_DEFER', 'COMMIT_FALSE', 'COMMIT_TRUE', 'QUEUE_FULL', 'RESTART',
                    'BUSINESS_FAIL', 'BUSINESS_HASH_FAIL', 'BUSINESS_OK', 'BUSINESS_PRESSURE')
for scenario in (*direct_scenarios, *('LINK_' + name for name in direct_scenarios)):
    core_scenario = scenario.removeprefix('LINK_')
    is_link = scenario.startswith('LINK_')
    state_root = (Path(args.output).resolve().parent / 'state' / scenario)
    assert state_root.is_relative_to(root / '.tmp'), 'State must stay in dedicated repository scratch'
    state_root.mkdir(parents=True, exist_ok=True)
    for suffix in ('', '-journal', '-shm', '-wal'):
        (state_root / ('trailmate.sqlite3' + suffix)).unlink(missing_ok=True)
    native_state = ('/mnt/' + state_root.drive[0].lower() + state_root.as_posix()[2:]
                    if args.wsl_distribution else str(state_root))
    active_command = [*command, native_state]
    scenario_error = None
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(active_command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=errors, text=True, encoding='utf-8')
        try:
            process.stdin.write('INFO\n')
            process.stdin.flush()
            info = process.stdout.readline().split()
            assert len(info) == 3 and info[0] == 'INFO', info
            recipient = RNS.Identity(create_keys=False)
            assert recipient.load_public_key(bytes.fromhex(info[1]))
            destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            # Explicit non-ratcheted direct fixture; retain official encryption.
            RNS.Identity.known_ratchets[destination.hash] = None
            assert destination.hash.hex() == info[2]
            peer_link = ResourceLink()
            peer_link.identity = recipient
            for number in range(13 if core_scenario == 'QUEUE_FULL' else 10 if core_scenario == 'BUSINESS_PRESSURE' else 1):
                lxmf = LXMF.LXMessage(destination, source, f'G03 {scenario} {number}', desired_method=LXMF.LXMessage.OPPORTUNISTIC)
                lxmf.timestamp = 1794480000 + number
                lxmf.pack()
                verified = LXMF.LXMessage.unpack_from_bytes(lxmf.packed)
                assert verified.signature_validated
                packet = RNS.Packet(peer_link if is_link else destination, lxmf.packed if is_link else lxmf.packed[16:])
                packet.pack()
                # Explicit timeout environment port; proof validation and receipt
                # state transitions are complete official PacketReceipt methods.
                with patch.object(RNS.Reticulum, 'get_instance', return_value=SimpleNamespace(get_first_hop_timeout=lambda _: 1)):
                    receipt = RNS.PacketReceipt(packet)
                operation = 'ENQUEUE' if core_scenario in ('QUEUE_FULL', 'RESTART') else core_scenario
                process.stdin.write(' '.join((operation, author.get_public_key().hex(), source.hash.hex(), packet.raw.hex())) + '\n')
                process.stdin.flush()
                values = process.stdout.readline().split()
                assert len(values) >= 7 and values[0] == 'RX', values
                handled, depth_before, depth_after, popped, precommit, total = map(int, values[1:7])
                frames = [bytes.fromhex(value) for value in values[7:7 + total]]
                assert len(frames) == total
                assert values[7 + total] == 'DB', values
                rows, dedup, true_commits, false_commits, filtered = map(int, values[8 + total:13 + total])
                valid = []
                for frame in frames:
                    proof = RNS.Packet(None, frame)
                    assert proof.unpack() and proof.packet_type == RNS.Packet.PROOF
                    assert proof.destination_hash == (peer_link.hash if is_link else packet.get_hash()[:16])
                    if is_link:
                        proof.link = peer_link
                    valid.append(receipt.validate_proof_packet(proof))
                full = core_scenario == 'QUEUE_FULL' and number == 12
                expected = (handled == (0 if full else 1) and
                            depth_after == (12 if full else depth_before + 1) and all(valid))
                if full:
                    expected &= total == 0 and filtered == 0
                else:
                    expected &= precommit == (1 if args.expect_premature_proof else 0)
                    if not args.expect_premature_proof:
                        expected &= total == (1 if core_scenario in ('COMMIT_TRUE', 'BUSINESS_OK') else 0)
                if core_scenario.startswith('BUSINESS_'):
                    if core_scenario == 'BUSINESS_OK':
                        expected &= (rows, dedup, true_commits, false_commits) == (1, 1, 1, 0)
                    else:
                        expected &= (rows, dedup, true_commits, false_commits) == (0, 0, 0, max(0, number - 7))
                cases.append(dict(name=f'{scenario}_{number}', expected_observation=bool(expected),
                    handled=bool(handled), queue_before=depth_before, queue_after=depth_after,
                    popped=bool(popped), proofs_before_commit=precommit, proofs_after=total,
                    official_signature_valid=valid, packet_hash=packet.get_hash().hex(),
                    lxmf_hash=verified.hash.hex(), wire=packet.raw.hex(), proofs=[frame.hex() for frame in frames],
                    stored_messages=rows, durable_hashes=dedup, true_callbacks=true_commits,
                    false_callbacks=false_commits, packet_filter_retained=bool(filtered),
                    official_sender_delivered=receipt.get_status() == RNS.PacketReceipt.DELIVERED))
            if core_scenario in ('BUSINESS_FAIL', 'BUSINESS_HASH_FAIL'):
                process.stdin.write('RECOVER\n')
                process.stdin.flush()
                recovered = process.stdout.readline().split()
                assert recovered[0] == 'STATE', recovered
                cases.append(dict(name=scenario + '_recover', observed=recovered,
                    expected_observation=list(map(int, recovered[1:5])) == [1, 1, 1, 0]))
                if not args.expect_premature_proof:
                    process.stdin.write('FRAMES\n')
                    process.stdin.flush()
                    delivered = process.stdout.readline().split()
                    assert delivered[0] == 'FRAMES' and int(delivered[1]) == 1, delivered
                    proof = RNS.Packet(None, bytes.fromhex(delivered[2]))
                    assert proof.unpack()
                    if is_link:
                        proof.link = peer_link
                    cases.append(dict(name=scenario + '_recovery_proof',
                        expected_observation=receipt.validate_proof_packet(proof) and receipt.get_status() == RNS.PacketReceipt.DELIVERED,
                        proof=delivered[2]))
            if core_scenario == 'BUSINESS_OK':
                duplicate_packet = RNS.Packet(peer_link if is_link else destination, lxmf.packed if is_link else lxmf.packed[16:])
                duplicate_packet.pack()
                assert duplicate_packet.get_hash() != packet.get_hash()
                process.stdin.write(' '.join(('BUSINESS_OK', author.get_public_key().hex(), source.hash.hex(), duplicate_packet.raw.hex())) + '\n')
                process.stdin.flush()
                duplicate = process.stdout.readline().split()
                duplicate_total = int(duplicate[6])
                duplicate_db = list(map(int, duplicate[8 + duplicate_total:12 + duplicate_total]))
                cases.append(dict(name=scenario + '_durable_duplicate', observed=duplicate_db,
                    expected_observation=duplicate_db == [1, 1, 2, 0]))
        except Exception as error:
            scenario_error = f'{type(error).__name__}: {error}'
            cases.append(dict(name=scenario + '_native_or_oracle_failure',
                              expected_observation=False, error=scenario_error))
        finally:
            process.stdin.close()
            process.stdout.read()
            exits.append(process.wait())
            errors.seek(0)
            diagnostics += errors.read().decode('utf-8', errors='replace')
    if scenario_error:
        break
    if core_scenario in ('BUSINESS_OK', 'BUSINESS_FAIL', 'RESTART'):
        restarted = subprocess.run(active_command, input='STATE\n', text=True, encoding='utf-8', errors='replace', capture_output=True)
        exits.append(restarted.returncode)
        diagnostics += restarted.stderr
        values = restarted.stdout.split()
        expected_rows = 0 if core_scenario == 'RESTART' else 1
        cases.append(dict(name=scenario + '_restart', observed=values,
            expected_observation=values[:6] == ['STATE', str(expected_rows), str(expected_rows), '0', '0', '0']))
after = hashes()
report = dict(source_revision=args.source_revision, oracle=versions, invocation=[sys.executable, *sys.argv],
    native_command=command, native_exits=exits, baseline_only=args.expect_premature_proof,
    source_stable=before == after and oracle_script_hash == hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
    source_manifest=manifest, oracle_script_sha256=oracle_script_hash,
    probe_sha256=binary_before, binary_stable=binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(),
    sanitizer_clean=not any(word in diagnostics for word in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    total=len(cases), matched=sum(case['expected_observation'] for case in cases), cases=cases,
    compile_commands=json.loads(binary.with_name('compile_commands.json').read_text(encoding='utf-8')),
    link_command=(binary.parent / 'CMakeFiles/esp_incoming_durability.dir/link.txt').read_text(encoding='utf-8'),
    official_resource_contract=resource_contract,
    limitations=['Actual complete direct receive/accept/commit/proof methods; carrier/clock/identity host ports.',
        'BUSINESS cases execute actual ChatService/ledger/Linux SQLite store; SQLite message/dedup trigger aborts inject transaction failure.',
        'STORE_DEFER separately withholds the callback. No ESP SD physical I/O/power-loss claim.',
        'Restart terminates a process holding only volatile queue state after capturing its proof.',
        'Queue pressure enters the actual method directly; outer radio dedup filter not exercised.',
        'Link receive/decrypt/proof uses explicit established-session keys and official Token/Packet/PacketReceipt; no full handshake or close/resource-entry coverage in this target.',
        'Production integration and independent acceptance remain pending.'])
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.stderr.log').write_text(diagnostics, encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exits', 'baseline_only', 'total', 'matched', 'source_stable', 'binary_stable', 'sanitizer_clean')}))
raise SystemExit(0 if cases and all(code == 0 for code in exits) and report['source_stable'] and
    report['binary_stable'] and report['sanitizer_clean'] and report['matched'] == report['total'] else 1)
