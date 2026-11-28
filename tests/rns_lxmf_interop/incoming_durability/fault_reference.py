"""Actual direct/Link receipt ownership under retries and identity collisions."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import patch

import LXMF
import RNS
from RNS.Cryptography import Token
from RNS.vendor import umsgpack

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
def hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
before = hashes()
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
command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
    'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
exits, diagnostics, cases, traces = [], [], [], []

class PeerLink:
    mtu, mdu, traffic_timeout_factor, rtt = 500, 431, 6, 0.1
    type = RNS.Destination.LINK
    hash = link_id = bytes(range(16))
    def encrypt(self, data):
        return Token(bytes(range(64))).encrypt(data)
    def validate(self, signature, data):
        return self.identity.validate(signature, data)

class Native:
    def __init__(self, name, link=False, preserve=False):
        self.name, self.link, self.receipts = name, link, {}
        self.process, self.errors, self.closed = None, None, False
        state = Path(args.output).resolve().parent / 'state' / ('fault_' + name)
        assert state.is_relative_to(root / '.tmp')
        state.mkdir(parents=True, exist_ok=True)
        if not preserve:
            for suffix in ('', '-journal', '-shm', '-wal'):
                (state / ('trailmate.sqlite3' + suffix)).unlink(missing_ok=True)
        native_state = '/mnt/' + state.drive[0].lower() + state.as_posix()[2:]
        try:
            self.errors = tempfile.TemporaryFile()
            self.process = subprocess.Popen([*command, native_state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=self.errors, text=True, encoding='utf-8')
            info = self.exchange('INFO')
            assert info[0] == 'INFO', info
            self.identity = RNS.Identity(create_keys=False)
            assert self.identity.load_public_key(bytes.fromhex(info[1]))
            self.destination = RNS.Destination(self.identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            assert self.destination.hash.hex() == info[2]
            RNS.Identity.known_ratchets[self.destination.hash] = None
            self.peer = PeerLink()
            self.peer.identity = self.identity
        except BaseException:
            self.close()
            raise

    def exchange(self, line):
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        values = self.process.stdout.readline().split()
        traces.append(dict(case=self.name, command=line, response=values))
        assert values, f'Native stopped: {self.name}'
        return values

    def message(self, text):
        message = LXMF.LXMessage(self.destination, source, text, desired_method=LXMF.LXMessage.OPPORTUNISTIC)
        message.timestamp = 1794480000
        message.pack()
        verified = LXMF.LXMessage.unpack_from_bytes(message.packed)
        assert verified.signature_validated
        return message

    def validate(self, frames):
        delivered = []
        for frame in frames:
            proof = RNS.Packet(None, frame)
            assert proof.unpack() and proof.packet_type == RNS.Packet.PROOF and proof.context == RNS.Packet.NONE
            if self.link:
                key = proof.data[:32]
                proof.link = self.peer
            else:
                matches = [key for key in self.receipts if key[:16] == proof.destination_hash]
                assert len(matches) == 1, matches
                key = matches[0]
            assert key in self.receipts and self.receipts[key].validate_proof_packet(proof)
            assert self.receipts[key].get_status() == RNS.PacketReceipt.DELIVERED
            delivered.append(key.hex())
        return delivered

    def send(self, operation, message, validate=True):
        packet = RNS.Packet(self.peer if self.link else self.destination,
                            message.packed if self.link else message.packed[16:])
        packet.pack()
        with patch.object(RNS.Reticulum, 'get_instance', return_value=SimpleNamespace(get_first_hop_timeout=lambda _: 1)):
            self.receipts[packet.get_hash()] = RNS.PacketReceipt(packet)
        values = self.exchange(' '.join((operation, author.get_public_key().hex(), source.hash.hex(), packet.raw.hex())))
        assert values[0] == 'RX', values
        count = int(values[6])
        frames = [bytes.fromhex(value) for value in values[7:7 + count]]
        db = list(map(int, values[8 + count:13 + count]))
        own = values.index('OWN')
        result = dict(handled=int(values[1]), before=int(values[2]), after=int(values[3]),
            before_commit=int(values[5]), frames=frames, rows=db[0], hashes=db[1], callbacks=db[2:4],
            filtered=db[4], pending=int(values[own + 1]), incarnation=int(values[own + 2]))
        if validate:
            self.validate(frames)
        return packet.get_hash(), result

    def frames(self, command='FRAMES'):
        values = self.exchange(command)
        assert values[0] == 'FRAMES', values
        count = int(values[1])
        frames = [bytes.fromhex(value) for value in values[2:2 + count]]
        own = values.index('OWN')
        return self.validate(frames), int(values[own + 1])

    def close(self):
        if self.closed:
            return
        self.closed = True
        try:
            if self.process is not None:
                try:
                    self.process.stdin.close()
                except BrokenPipeError:
                    pass
                self.process.stdout.read()
                self.process.stdout.close()
                exits.append(self.process.wait())
        finally:
            if self.errors is not None:
                self.errors.seek(0)
                diagnostics.append(self.errors.read().decode('utf-8', errors='replace'))
                self.errors.close()

collision_contents = None
for is_link in (False, True):
    prefix = 'link_' if is_link else 'direct_'
    for scenario in ('send_failure', 'pending_capacity', 'full_hash_collision', 'callback_scope_expiry', 'link_reuse', 'restart_after_lost_proof', 'volatile'):
        if scenario == 'link_reuse' and not is_link:
            continue
        native = None
        name = prefix + scenario
        try:
            native = Native(name, is_link)
            message = native.message('G03 ' + name)
            if scenario == 'send_failure':
                assert native.exchange('SENDFAIL 1') == ['CONTROL', '1']
                key, result = native.send('BUSINESS_OK', message)
                assert result['rows'] == result['hashes'] == result['pending'] == 1
                assert not result['frames'] and result['before_commit'] == 0
                assert native.receipts[key].get_status() == RNS.PacketReceipt.SENT
                assert native.exchange('SENDFAIL 0') == ['CONTROL', '0']
                delivered, pending = native.frames('TICK 1001')
                assert delivered == [key.hex()] and pending == 0
                assert native.frames('TICK 1001') == ([], 0)
            elif scenario == 'pending_capacity':
                accepted = []
                for index in range(25):
                    key, result = native.send('ENQUEUE', message)
                    assert not result['frames'] and result['before_commit'] == 0 and result['after'] == 1
                    if index < 24:
                        assert result['handled'] == 1 and result['pending'] == index + 1
                        accepted.append(key.hex())
                    else:
                        assert result['handled'] == 0 and result['pending'] == 24 and result['filtered'] == 0
                committed = native.exchange('BUSINESS_DRAIN')
                assert committed[:5] == ['STATE', '1', '1', '1', '0'], committed
                delivered, pending = native.frames()
                assert sorted(delivered) == sorted(accepted) and pending == 0
                assert native.receipts[key].get_status() == RNS.PacketReceipt.SENT
            elif scenario == 'full_hash_collision':
                if collision_contents is None:
                    seen = {}
                    for index in range(500000):
                        content = f'G03 collision {index}'
                        payload = umsgpack.packb([1794480000, b'', content.encode(), {}])
                        digest = RNS.Identity.full_hash(native.destination.hash + source.hash + payload)
                        short = digest[28:]
                        if short in seen:
                            collision_contents = (seen[short], content)
                            break
                        seen[short] = content
                    assert collision_contents, 'No deterministic collision found'
                first, second = (native.message(text) for text in collision_contents)
                assert first.hash != second.hash and first.hash[28:] == second.hash[28:]
                _, one = native.send('BUSINESS_OK', first)
                _, two = native.send('BUSINESS_OK', second)
                assert one['rows'] == one['hashes'] == 1 and two['rows'] == two['hashes'] == 2
                assert one['callbacks'] == [1, 0] and two['callbacks'] == [2, 0]
                assert len(one['frames']) == len(two['frames']) == 1
            elif scenario == 'callback_scope_expiry':
                original, result = native.send('STORE_DEFER', message)
                assert result['pending'] == 1 and not result['frames']
                for field in range(5):
                    assert native.exchange(f'WRONG_COMMIT {field}') == ['WRONG', '0', '1']
                assert native.frames('TICK 120001') == ([], 0)
                replacement, retry = native.send('BUSINESS_OK', message)
                assert retry['rows'] == retry['hashes'] == 1 and len(retry['frames']) == 1
                assert native.receipts[original].get_status() == RNS.PacketReceipt.SENT
                assert native.receipts[replacement].get_status() == RNS.PacketReceipt.DELIVERED
            elif scenario == 'link_reuse':
                original, result = native.send('BUSINESS_FAIL', message)
                assert result['pending'] == 1 and not result['frames']
                reused = native.exchange('REUSE')
                assert reused[0] == 'LINK' and int(reused[2]) > int(reused[1]) and reused[3] == '0'
                recovered = native.exchange('RECOVER')
                assert recovered[:6] == ['STATE', '1', '1', '1', '0', '0'], recovered
                replacement, retry = native.send('BUSINESS_OK', message)
                assert retry['rows'] == retry['hashes'] == 1 and len(retry['frames']) == 1
                assert native.receipts[original].get_status() == RNS.PacketReceipt.SENT
                assert native.receipts[replacement].get_status() == RNS.PacketReceipt.DELIVERED
            elif scenario == 'restart_after_lost_proof':
                _, result = native.send('BUSINESS_OK', message, validate=False)
                assert result['rows'] == result['hashes'] == 1 and len(result['frames']) == 1
                native.close()
                native = Native(name, is_link, preserve=True)
                _, retried = native.send('BUSINESS_OK', message)
                assert retried['rows'] == retried['hashes'] == 1 and len(retried['frames']) == 1
            else:
                _, result = native.send('BUSINESS_RAM', message)
                assert result['rows'] == result['hashes'] == 0 and result['pending'] == 0 and len(result['frames']) == 1
                assert native.exchange('RAMSTATE') == ['RAM', '1', '1', '0'], 'Volatile acceptance must not invoke PN custody commit'
                native.close()
                native = Native(name, is_link, preserve=True)
                assert native.exchange('RAMSTATE') == ['RAM', '0', '0', '0']
            cases.append(dict(name=name, passed=True))
        except Exception as error:
            cases.append(dict(name=name, passed=False, error=f'{type(error).__name__}: {error}'))
        finally:
            if native:
                native.close()
        if not cases[-1]['passed']:
            break
    if cases and not cases[-1]['passed']:
        break

report = dict(source_revision=args.source_revision, source_manifest=manifest, source_stable=before == hashes(),
    oracle={name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    invocation=[sys.executable, *sys.argv], native_command=command, native_exits=exits,
    binary_sha256=binary_hash, binary_stable=binary_hash == hashlib.sha256(binary.read_bytes()).hexdigest(),
    driver_sha256=driver_hash, driver_stable=driver_hash == hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
    sanitizer_clean=not any(word in ''.join(diagnostics) for word in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    collision_contents=collision_contents, cases=cases, traces=traces,
    scope='Actual complete ESP direct/ordinary Link receive, signed borrowed accept, fixed queues, typed ChatService/SQLite or actual RAM store, receipt commit/pump/proof and real LinkManager incarnation. Callback-scope controls alter callback metadata after actual signature verification, never forge a signed wire. Lost-proof restart deliberately drops a captured standard proof at the carrier port. No device/RF/power-loss or whole-router locking claim.')
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.stderr.log').write_text('\n'.join(diagnostics), encoding='utf-8')
summary = dict(total=len(cases), passed=sum(case['passed'] for case in cases), native_exits=exits,
    source_stable=report['source_stable'], binary_stable=report['binary_stable'], sanitizer_clean=report['sanitizer_clean'])
print(json.dumps(summary))
raise SystemExit(0 if cases and summary['total'] == summary['passed'] and all(code == 0 for code in exits) and
    all(report[key] for key in ('source_stable', 'binary_stable', 'driver_stable', 'sanitizer_clean')) else 1)
