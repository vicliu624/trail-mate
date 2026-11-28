"""Official single-resource wires through the complete ESP receive/commit path."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import LXMF
import RNS
from RNS.Cryptography import Token
from RNS.Resource import ResourceAdvertisement

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution', default='Ubuntu-24.04')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary = Path(args.probe_local_file).resolve()
manifest = json.loads(binary.with_name('generation_manifest.json').read_text(encoding='utf-8'))
def source_hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
before = source_hashes()
assert before == manifest['source_sha256'], 'Source changed since configuration'
for name, digest in manifest['generated_files_sha256'].items():
    assert hashlib.sha256(binary.with_name(name).read_bytes()).hexdigest() == digest, name
driver_hash = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
RNS.loglevel = RNS.LOG_ERROR
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())

class PeerLink:
    mtu, mdu, traffic_timeout_factor, rtt = 500, 431, 6, 0.1
    type = RNS.Destination.LINK
    hash = link_id = bytes(range(16))
    def encrypt(self, data):
        return Token(bytes(range(64))).encrypt(data)
    def resource_concluded(self, resource):
        self.concluded = resource.hash

command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
    'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
cases, exits, diagnostics, wire_records = [], [], [], []
def exchange(process, line):
    process.stdin.write(line + '\n')
    process.stdin.flush()
    answer = process.stdout.readline().split()
    assert answer, f'Native stopped after {line[:60]}'
    return answer

def frames_from_rx(values):
    assert values[0] == 'RX', values
    count = int(values[6])
    assert values[7 + count] == 'DB' and values[13 + count] == 'OWN', values
    return [bytes.fromhex(value) for value in values[7:7 + count]]

def resource_proofs(frames):
    packets = []
    for frame in frames:
        packet = RNS.Packet(None, frame)
        assert packet.unpack()
        if packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.RESOURCE_PRF:
            packets.append(packet)
    return packets

for scenario in ('STORE_DEFER', 'COMMIT_FALSE', 'BUSINESS_FAIL', 'BUSINESS_HASH_FAIL', 'BUSINESS_OK', 'SEND_FAILURE', 'SPLIT_REJECT'):
    state_root = Path(args.output).resolve().parent / 'state' / ('resource_' + scenario)
    assert state_root.is_relative_to(root / '.tmp')
    state_root.mkdir(parents=True, exist_ok=True)
    for suffix in ('', '-journal', '-shm', '-wal'):
        (state_root / ('trailmate.sqlite3' + suffix)).unlink(missing_ok=True)
    native_state = '/mnt/' + state_root.drive[0].lower() + state_root.as_posix()[2:]
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen([*command, native_state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=errors, text=True, encoding='utf-8')
        failed = None
        try:
            info = exchange(process, 'INFO')
            assert info[0] == 'INFO' and len(info) == 3, info
            identity = RNS.Identity(create_keys=False)
            assert identity.load_public_key(bytes.fromhex(info[1]))
            destination = RNS.Destination(identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            assert destination.hash.hex() == info[2]
            message = LXMF.LXMessage(destination, source, 'G03 resource ' + scenario)
            message.timestamp = 1794480000
            message.pack()
            verified = LXMF.LXMessage.unpack_from_bytes(message.packed)
            assert verified.signature_validated
            link = PeerLink()
            resource = RNS.Resource(message.packed, link, advertise=False, auto_compress=False)
            assert resource.expected_proof == RNS.Identity.full_hash(message.packed + resource.hash)
            advertisement = ResourceAdvertisement(resource)
            if scenario == 'SPLIT_REJECT':
                advertisement.f |= 4
                advertisement.l = 2
            adv_packet = RNS.Packet(link, advertisement.pack(), context=RNS.Packet.RESOURCE_ADV)
            adv_packet.pack()
            adv_result = exchange(process, ' '.join(('ENQUEUE', author.get_public_key().hex(), source.hash.hex(), adv_packet.raw.hex())))
            adv_frames = frames_from_rx(adv_result)
            assert not resource_proofs(adv_frames)
            wire_records.append(dict(name=scenario + '_advertisement', wire=adv_packet.raw.hex(), result=adv_result))
            if scenario == 'SPLIT_REJECT':
                cases.append(dict(name=scenario, passed=int(adv_result[2]) == 0 and adv_result[-1] == '0', observed=adv_result))
                continue
            for index, part in enumerate(resource.parts):
                last = index == len(resource.parts) - 1
                if scenario == 'SEND_FAILURE' and last:
                    assert exchange(process, 'SENDFAIL 1') == ['CONTROL', '1']
                part_packet = RNS.Packet(link, part.data, context=RNS.Packet.RESOURCE)
                part_packet.pack()
                operation = ('BUSINESS_OK' if scenario == 'SEND_FAILURE' else scenario) if last else 'ENQUEUE'
                result = exchange(process, ' '.join((operation, author.get_public_key().hex(), source.hash.hex(), part_packet.raw.hex())))
                frames = frames_from_rx(result)
                proofs = resource_proofs(frames)
                assert int(result[5]) == 0, 'Resource proof preceded business callback'
                wire_records.append(dict(name=scenario + f'_part_{index}', wire=part_packet.raw.hex(), result=result))
            rows, hashes, true_callbacks, false_callbacks, _ = map(int, result[8 + int(result[6]):13 + int(result[6])])
            pending = int(result[-3])
            if scenario == 'BUSINESS_OK':
                assert (rows, hashes, true_callbacks, false_callbacks, pending) == (1, 1, 1, 0, 0)
                assert len(proofs) == 1
            else:
                assert not proofs
                if scenario == 'COMMIT_FALSE':
                    assert pending == 0
                elif scenario == 'SEND_FAILURE':
                    assert (rows, hashes, true_callbacks, pending) == (1, 1, 1, 1)
                else:
                    assert (rows, hashes, true_callbacks, pending) == (0, 0, 0, 1)
            if scenario in ('BUSINESS_FAIL', 'BUSINESS_HASH_FAIL'):
                recovered = exchange(process, 'RECOVER')
                assert recovered[:5] == ['STATE', '1', '1', '1', '0'], recovered
                ready = exchange(process, 'FRAMES')
                proofs = resource_proofs([bytes.fromhex(value) for value in ready[2:2 + int(ready[1])]])
                assert len(proofs) == 1 and ready[-3] == '0', ready
            if scenario == 'SEND_FAILURE':
                assert exchange(process, 'SENDFAIL 0') == ['CONTROL', '0']
                ready = exchange(process, 'TICK 1001')
                proofs = resource_proofs([bytes.fromhex(value) for value in ready[2:2 + int(ready[1])]])
                assert len(proofs) == 1 and ready[-3] == '0', ready
            if proofs:
                proof = proofs[0]
                assert proof.destination_hash == link.hash
                assert proof.data == resource.hash + resource.expected_proof
                resource.validate_proof(proof.data)
                assert resource.status == RNS.Resource.COMPLETE
            if scenario == 'STORE_DEFER':
                reused = exchange(process, 'REUSE')
                assert reused[0] == 'LINK' and int(reused[2]) > int(reused[1]) and reused[3] == '0', reused
            cases.append(dict(name=scenario, passed=True, rows=rows, durable_hashes=hashes,
                proof_hash=resource.hash.hex(), expected_proof=resource.expected_proof.hex(),
                official_resource_complete=resource.status == RNS.Resource.COMPLETE,
                observed=result, proof_wires=[proof.raw.hex() for proof in proofs]))
        except Exception as error:
            failed = f'{type(error).__name__}: {error}'
            cases.append(dict(name=scenario, passed=False, error=failed))
        finally:
            process.stdin.close()
            process.stdout.read()
            exits.append(process.wait())
            errors.seek(0)
            diagnostics.append(errors.read().decode('utf-8', errors='replace'))
        if failed:
            break

def extended_resource_scenario(scenario):
    state_root = Path(args.output).resolve().parent / 'state' / ('resource_' + scenario)
    assert state_root.is_relative_to(root / '.tmp')
    state_root.mkdir(parents=True, exist_ok=True)
    for suffix in ('', '-journal', '-shm', '-wal'):
        (state_root / ('trailmate.sqlite3' + suffix)).unlink(missing_ok=True)
    native_state = '/mnt/' + state_root.drive[0].lower() + state_root.as_posix()[2:]
    process = errors = None
    resources = {}

    def finish():
        nonlocal process, errors
        if process is None:
            return
        process.stdin.close()
        process.stdout.read()
        exits.append(process.wait())
        errors.seek(0)
        diagnostics.append(errors.read().decode('utf-8', errors='replace'))
        errors.close()
        process = errors = None

    def start():
        nonlocal process, errors
        errors = tempfile.TemporaryFile()
        process = subprocess.Popen([*command, native_state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=errors, text=True, encoding='utf-8')
        info = exchange(process, 'INFO')
        assert info[0] == 'INFO', info
        identity = RNS.Identity(create_keys=False)
        assert identity.load_public_key(bytes.fromhex(info[1]))
        destination = RNS.Destination(identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
        assert destination.hash.hex() == info[2]
        return PeerLink(), destination

    def transfer(message, operation):
        resource = RNS.Resource(message.packed, link, advertise=False, auto_compress=False)
        resources[resource.hash] = resource
        advertisement = RNS.Packet(link, ResourceAdvertisement(resource).pack(), context=RNS.Packet.RESOURCE_ADV)
        advertisement.pack()
        result = exchange(process, ' '.join(('ENQUEUE', author.get_public_key().hex(), source.hash.hex(), advertisement.raw.hex())))
        assert not resource_proofs(frames_from_rx(result))
        for index, part in enumerate(resource.parts):
            packet = RNS.Packet(link, part.data, context=RNS.Packet.RESOURCE)
            packet.pack()
            action = operation if index + 1 == len(resource.parts) else 'ENQUEUE'
            result = exchange(process, ' '.join((action, author.get_public_key().hex(), source.hash.hex(), packet.raw.hex())))
            wire_records.append(dict(name=scenario, wire=packet.raw.hex(), result=result))
            assert int(result[5]) == 0
        assert result[result.index('OWN') + 3] == '0', 'Completed transfer retained an admission lease'
        return resource, result, resource_proofs(frames_from_rx(result))

    def validate(proofs):
        concluded = []
        for proof in proofs:
            key = proof.data[:32]
            assert key in resources and proof.destination_hash == link.hash
            resource = resources[key]
            assert proof.data == key + resource.expected_proof
            resource.validate_proof(proof.data)
            assert resource.status == RNS.Resource.COMPLETE
            concluded.append(key)
        return concluded

    try:
        link, destination = start()
        def message(text):
            value = LXMF.LXMessage(destination, source, text)
            value.timestamp = 1794480000
            value.pack()
            assert LXMF.LXMessage.unpack_from_bytes(value.packed).signature_validated
            return value
        original = message('G03 resource ' + scenario)
        if scenario in ('QUEUE_FULL', 'PENDING_CAPACITY'):
            expected = []
            limit = 13 if scenario == 'QUEUE_FULL' else 25
            for index in range(limit):
                value = message(f'G03 queued resource {index}') if scenario == 'QUEUE_FULL' else original
                resource, result, proofs = transfer(value, 'ENQUEUE')
                assert not proofs
                own = result.index('OWN')
                if index + 1 < limit:
                    assert int(result[3]) == (index + 1 if scenario == 'QUEUE_FULL' else 1)
                    assert int(result[own + 1]) == index + 1
                    expected.append(resource.hash)
                else:
                    assert int(result[3]) == (12 if scenario == 'QUEUE_FULL' else 1)
                    assert int(result[own + 1]) == limit - 1
                    rejected = resource
            all_concluded = []
            for _ in range(3 if scenario == 'QUEUE_FULL' else 1):
                state = exchange(process, 'BUSINESS_DRAIN')
                frames = exchange(process, 'FRAMES')
                all_concluded += validate(resource_proofs([bytes.fromhex(value) for value in frames[2:2 + int(frames[1])]]))
            assert sorted(all_concluded) == sorted(expected)
            assert state[:3] == ['STATE', '12' if scenario == 'QUEUE_FULL' else '1', '12' if scenario == 'QUEUE_FULL' else '1']
            assert state[state.index('OWN') + 1] == '0'
            assert rejected.status != RNS.Resource.COMPLETE
        elif scenario == 'VOLATILE_RESTART':
            _, result, proofs = transfer(original, 'BUSINESS_RAM')
            assert len(validate(proofs)) == 1
            assert exchange(process, 'RAMSTATE') == ['RAM', '1', '1', '0']
            finish()
            link, destination = start()
            assert exchange(process, 'RAMSTATE') == ['RAM', '0', '0', '0']
            assert exchange(process, 'STATE')[:3] == ['STATE', '0', '0']
        elif scenario in ('RESTART_BEFORE_COMMIT', 'RESTART_AFTER_LOST_PROOF'):
            resource, result, proofs = transfer(original, 'BUSINESS_FAIL' if scenario == 'RESTART_BEFORE_COMMIT' else 'BUSINESS_OK')
            assert len(proofs) == (0 if scenario == 'RESTART_BEFORE_COMMIT' else 1)
            # Deliberately drop the captured proof at the carrier port.
            assert resource.status != RNS.Resource.COMPLETE
            finish()
            link, destination = start()
            retried, result, proofs = transfer(original, 'BUSINESS_OK')
            assert result[8 + int(result[6]):10 + int(result[6])] == ['1', '1']
            assert validate(proofs) == [retried.hash]
        else:
            resource, result, proofs = transfer(original, 'STORE_DEFER')
            assert not proofs
            for field in range(5):
                assert exchange(process, f'WRONG_COMMIT {field}') == ['WRONG', '0', '1']
            expired = exchange(process, 'TICK 120001')
            assert expired[:2] == ['FRAMES', '0'] and expired[expired.index('OWN') + 1] == '0'
            retried, result, proofs = transfer(original, 'BUSINESS_OK')
            assert validate(proofs) == [retried.hash] and resource.status != RNS.Resource.COMPLETE
        cases.append(dict(name=scenario, passed=True))
    except Exception as error:
        cases.append(dict(name=scenario, passed=False, error=f'{type(error).__name__}: {error}'))
    finally:
        finish()

if cases and all(case['passed'] for case in cases):
    for scenario in ('QUEUE_FULL', 'PENDING_CAPACITY', 'VOLATILE_RESTART', 'RESTART_BEFORE_COMMIT', 'RESTART_AFTER_LOST_PROOF', 'SCOPE_AND_EXPIRY'):
        extended_resource_scenario(scenario)
        if not cases[-1]['passed']:
            break

report = dict(source_revision=args.source_revision, source_manifest=manifest, source_stable=before == source_hashes(),
    oracle={name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    invocation=[sys.executable, *sys.argv], native_command=command, native_exits=exits,
    binary_sha256=binary_hash, binary_stable=binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(),
    driver_sha256=driver_hash, driver_stable=driver_hash == hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
    sanitizer_clean=not any(word in ''.join(diagnostics) for word in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    compile_commands=json.loads(binary.with_name('compile_commands.json').read_text(encoding='utf-8')),
    link_command=(binary.parent / 'CMakeFiles/esp_incoming_resource.dir/link.txt').read_text(encoding='utf-8'),
    cases=cases, wires=wire_records,
    scope='Complete actual ESP resource advertisement/window/part decode, full signed borrowed envelope/business queue, typed ChatService/SQLite commit and standard ResourcePrf pump. ESP ResourceStorage/admission enabled with host heap/progress ports; OpenSSL crypto host port. Explicit established Link keys; no RF, handshake or device power-loss claim. Split is rejected, not supported-positive coverage.')
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.stderr.log').write_text('\n'.join(diagnostics), encoding='utf-8')
summary = dict(total=len(cases), passed=sum(case['passed'] for case in cases), native_exits=exits,
    source_stable=report['source_stable'], binary_stable=report['binary_stable'], sanitizer_clean=report['sanitizer_clean'])
print(json.dumps(summary))
raise SystemExit(0 if cases and summary['total'] == summary['passed'] and all(code == 0 for code in exits) and
    all(report[key] for key in ('source_stable', 'binary_stable', 'driver_stable', 'sanitizer_clean')) else 1)
