"""Actual ESP PN receive/store/request path with official LXMF node deletion."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import traceback

import LXMF
import RNS
from LXMF.LXMPeer import LXMPeer
import LXMF.LXStamper as LXStamper
from RNS.Cryptography import Token
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--wsl-distribution', default='Ubuntu-24.04')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary = Path(args.probe_local_file).resolve()
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
manifest = json.loads(binary.with_name('generation_manifest.json').read_text(encoding='utf-8'))
hashes = lambda: {name: sha(root / name) for name in manifest['source_sha256']}
before = hashes()
assert before == manifest['source_sha256'], 'Rebuild changed source before running'
for name, digest in manifest['generated_files_sha256'].items():
    assert sha(binary.with_name(name)) == digest, name
binary_hash, driver_hash = sha(binary), sha(Path(__file__))
command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
    'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
RNS.loglevel = RNS.LOG_ERROR
author, recipient = RNS.Identity(create_keys=False), RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
assert recipient.load_private_key(bytes(range(0x40, 0x60)) + bytes(range(0xa0, 0xc0)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.known_ratchets[destination.hash] = None
cases, traces, exits, diagnostics, node_events = [], [], [], [], []


class OfficialNode:
    def __init__(self, directory):
        self.directory = directory
        self.directory.mkdir(parents=True, exist_ok=True)
        self.router = LXMF.LXMRouter.__new__(LXMF.LXMRouter)
        self.router.identity_allowed = lambda identity: identity.hash == recipient.hash
        self.router.propagation_entries = {}
        self.router.client_propagation_messages_served = 0

    def offer(self, encrypted):
        transient = RNS.Identity.full_hash(encrypted)
        file = self.directory / transient.hex()
        file.write_bytes(encrypted + bytes(LXStamper.STAMP_SIZE))
        self.router.propagation_entries[transient] = [destination.hash, str(file)]
        return transient

    def get(self, wanted):
        result = self.router.message_get_request(LXMPeer.MESSAGE_GET_PATH, [wanted, None, 64], bytes(16), recipient, 0)
        assert isinstance(result, list) and len(result) == len(wanted)
        return umsgpack.packb(result)

    def accept(self, frames, expected):
        haves = []
        for raw in frames:
            packet = RNS.Packet(None, raw)
            assert packet.unpack() and packet.packet_type == RNS.Packet.DATA and packet.context == RNS.Packet.REQUEST
            assert packet.destination_hash == bytes(range(16))
            request = umsgpack.unpackb(Token(bytes(range(64))).decrypt(packet.data))
            assert request[1] == RNS.Identity.truncated_hash(LXMPeer.MESSAGE_GET_PATH.encode())
            assert request[2][0] is None and sorted(request[2][1]) == sorted(expected)
            before_count = len(self.router.propagation_entries)
            response = self.router.message_get_request(LXMPeer.MESSAGE_GET_PATH, request[2], packet.getTruncatedHash(), recipient, request[0])
            assert response == []
            haves.extend(request[2][1])
            node_events.append(dict(haves=[item.hex() for item in request[2][1]], before=before_count,
                after=len(self.router.propagation_entries), request_frame=raw.hex()))
        assert sorted(haves) == sorted(expected)
        assert all(item not in self.router.propagation_entries for item in expected)


class Native:
    def __init__(self, name, preserve=False):
        self.name, self.closed, self.process, self.errors = name, False, None, None
        self.directory = Path(args.output).resolve().parent / 'state' / ('pn_' + name)
        assert self.directory.is_relative_to(root / '.tmp')
        self.directory.mkdir(parents=True, exist_ok=True)
        if not preserve:
            for suffix in ('', '-journal', '-shm', '-wal'):
                (self.directory / ('trailmate.sqlite3' + suffix)).unlink(missing_ok=True)
        state = '/mnt/' + self.directory.drive[0].lower() + self.directory.as_posix()[2:]
        try:
            self.errors = tempfile.TemporaryFile()
            self.process = subprocess.Popen([*command, state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=self.errors, text=True, encoding='utf-8')
            info = self.exchange('INFO')
            assert info == ['INFO', recipient.get_public_key().hex(), destination.hash.hex()], info
        except BaseException:
            self.close()
            raise

    def exchange(self, line):
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        values = self.process.stdout.readline().split()
        traces.append(dict(case=self.name, command=line, response=values))
        assert values, 'Native stopped'
        return values

    def state(self, operation='STATE'):
        values = self.exchange(operation)
        assert values[0] == 'STATE' and len(values) >= 16, values
        keys = ('queue', 'owners', 'pending', 'haves', 'stage', 'rows', 'hashes', 'persistent', 'rejected',
                'volatile', 'ram', 'incarnation', 'requests', 'reserved', 'frame_count')
        result = dict(zip(keys, map(int, values[1:16])))
        result['frames'] = [bytes.fromhex(raw) for raw in values[16:]]
        assert len(result['frames']) == result['frame_count'] and result['reserved'] == 0, result
        return result

    def download(self, node, wanted):
        return self.state(' '.join(('DOWNLOAD', author.get_public_key().hex(), source.hash.hex(), node.get(wanted).hex())))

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


def message(text, fields=None):
    item = LXMF.LXMessage(destination, source, text, fields=fields or {}, desired_method=LXMF.LXMessage.PROPAGATED)
    item.timestamp = 1794480000
    item.pack()
    assert LXMF.LXMessage.unpack_from_bytes(item.packed).signature_validated
    encrypted = umsgpack.unpackb(item.propagation_packed)[1][0]
    assert encrypted[:16] == destination.hash and recipient.decrypt(encrypted[16:]) == item.packed[16:]
    return item, encrypted


for scenario in ('persistent', 'message_failure', 'hash_failure', 'volatile_restart', 'duplicate_batch',
                 'reencrypted_duplicate', 'wrong_callback_expiry', 'wrong_node', 'wrong_request', 'wrong_peer',
                 'link_reuse', 'send_failure', 'restart_before_commit', 'restart_after_lost_delete',
                 'queue_capacity', 'receipt_capacity', 'bad_signature', 'fields_only', 'rejected'):
    native = None
    try:
        native = Native(scenario)
        node = OfficialNode(native.directory / 'node')
        item, encrypted = message('G03 PN ' + scenario)
        if scenario == 'bad_signature':
            corrupt = bytearray(item.packed)
            corrupt[32] ^= 1
            encrypted = destination.hash + recipient.encrypt(bytes(corrupt[16:]))
        elif scenario == 'fields_only':
            item, encrypted = message('', {0x70: b'non-business optional field'})
        transient = node.offer(encrypted)
        wanted = [transient]
        if scenario == 'duplicate_batch':
            wanted *= 2
        elif scenario in ('reencrypted_duplicate', 'receipt_capacity'):
            for _ in range(1 if scenario == 'reencrypted_duplicate' else 24):
                wanted.append(node.offer(destination.hash + recipient.encrypt(item.packed[16:])))
        elif scenario == 'queue_capacity':
            for index in range(12):
                wanted.append(node.offer(message(f'G03 queue {index}')[1]))
        received = native.download(node, wanted)
        assert not received['frames'] and received['rows'] == received['hashes'] == received['haves'] == 0
        if scenario in ('bad_signature', 'fields_only'):
            assert received['queue'] == received['owners'] == received['pending'] == received['haves'] == 0
            assert transient in node.router.propagation_entries and not received['frames']
            after = native.state('BUSINESS_OK')
            assert after['rows'] == after['hashes'] == after['haves'] == 0 and not after['frames']
        elif scenario in ('queue_capacity', 'receipt_capacity'):
            assert received['queue'] == (12 if scenario == 'queue_capacity' else 1)
            assert received['stage'] == 0 and received['pending'] == 0
            stored = native.state('BUSINESS_OK')
            while stored['queue']:
                assert not stored['frames']
                stored = native.state('BUSINESS_OK')
            assert not stored['frames'] and stored['owners'] == stored['pending'] == 0
            assert stored['rows'] == stored['hashes'] == received['queue']
            native.download(node, [transient])
            accepted = native.state('BUSINESS_OK')
            assert accepted['rows'] == accepted['hashes'] == received['queue']
            node.accept(accepted['frames'], [transient])
        else:
            assert received['queue'] == 1 and received['owners'] == received['pending'] == len(set(wanted))
            assert received['stage'] == 5 and len(node.router.propagation_entries) == len(set(wanted))
            if scenario in ('message_failure', 'hash_failure', 'link_reuse'):
                failed = native.state('BUSINESS_HASH_FAIL' if scenario == 'hash_failure' else 'BUSINESS_FAIL')
                assert not failed['frames'] and failed['rows'] == failed['hashes'] == 0 and failed['owners'] == 1
                if scenario == 'link_reuse':
                    reused = native.state('REUSE')
                    assert reused['incarnation'] > received['incarnation'] and reused['owners'] == 0
                    recovered = native.state('RECOVER')
                    assert recovered['rows'] == recovered['hashes'] == 1 and not recovered['frames']
                    native.download(node, wanted)
                accepted = native.state('RECOVER')
            elif scenario == 'volatile_restart':
                volatile = native.state('BUSINESS_RAM')
                assert volatile['ram'] == volatile['volatile'] == volatile['owners'] == volatile['pending'] == 1
                assert volatile['haves'] == volatile['rows'] == volatile['hashes'] == 0 and not volatile['frames']
                native.close()
                native = Native(scenario, preserve=True)
                empty = native.state()
                assert empty['ram'] == empty['owners'] == empty['pending'] == empty['rows'] == 0
                native.download(node, wanted)
                accepted = native.state('BUSINESS_OK')
            elif scenario == 'wrong_callback_expiry':
                native.state('HOLD')
                for field in range(6):
                    rejected = native.state(f'WRONG_COMMIT {field}')
                    assert rejected['owners'] == rejected['pending'] == 1 and rejected['haves'] == 0 and not rejected['frames']
                expired = native.state('TICK 120001')
                assert expired['owners'] == expired['pending'] == 0 and not expired['frames']
                native.download(node, wanted)
                accepted = native.state('BUSINESS_OK')
            elif scenario in ('wrong_node', 'wrong_request', 'wrong_peer'):
                native.state('HOLD')
                field = ('wrong_node', 'wrong_request', 'wrong_peer').index(scenario)
                changed = native.state(f'WRONG_CONTEXT {field}')
                assert changed['owners'] == changed['pending'] == 0 and not changed['frames']
                late = native.state('COMMIT_TRUE')
                assert late['haves'] == 0 and not late['frames']
                native.download(node, wanted)
                accepted = native.state('BUSINESS_OK')
            elif scenario == 'send_failure':
                native.state('SENDFAIL 1')
                failed = native.state('BUSINESS_OK')
                assert failed['rows'] == failed['hashes'] == 1 and failed['requests'] == 0 and not failed['frames']
                assert transient in node.router.propagation_entries
                native.state('SENDFAIL 0')
                accepted = native.state('TICK 1001')
                assert accepted['persistent'] == failed['persistent'] == 1
            elif scenario == 'rejected':
                rejected = native.state('COMMIT_FALSE')
                assert rejected['owners'] == rejected['pending'] == rejected['haves'] == 0 and not rejected['frames']
                assert transient in node.router.propagation_entries
                native.download(node, wanted)
                accepted = native.state('BUSINESS_OK')
            elif scenario.startswith('restart_'):
                if scenario == 'restart_after_lost_delete':
                    lost = native.state('BUSINESS_OK')
                    assert lost['rows'] == lost['hashes'] == 1 and len(lost['frames']) == 1
                    # Deliberately drop the actual standard request at the carrier port.
                    assert transient in node.router.propagation_entries
                native.close()
                native = Native(scenario, preserve=True)
                native.download(node, wanted)
                accepted = native.state('BUSINESS_OK')
            else:
                accepted = native.state('BUSINESS_OK')
            assert accepted['rows'] == accepted['hashes'] == 1 and accepted['owners'] == 0
            assert accepted['haves'] == len(set(wanted)) and accepted['stage'] == 7
            node.accept(accepted['frames'], list(set(wanted)))
        cases.append(dict(name=scenario, passed=True))
    except Exception as error:
        cases.append(dict(name=scenario, passed=False, error=f'{type(error).__name__}: {error}', traceback=traceback.format_exc()))
    finally:
        if native:
            native.close()
    if not cases[-1]['passed']:
        break

report = dict(source_revision=args.source_revision, source_manifest=manifest, source_stable=before == hashes(),
    binary_sha256=binary_hash, binary_stable=binary_hash == sha(binary), driver_sha256=driver_hash,
    driver_stable=driver_hash == sha(Path(__file__)), invocation=[sys.executable, *sys.argv], native_command=command,
    oracle={name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    native_exits=exits, cases=cases, traces=traces, official_node_events=node_events,
    sanitizer_clean=not any(word in ''.join(diagnostics) for word in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    scope='Complete actual ESP PN response consumer, borrowed decrypt/accept, pre-queue receipt/tracker reservation, real LinkManager incarnation, typed ChatService with SQLite or RAM, receipt pump, checked shared projection and standard get/haves Request sender. Official LXMF message_get_request performs deletion only after captured eligible request. Explicit established Link key, carrier capture and owned resource-response handoff ports. No RF/device/fresh handshake or positive split claim; no large outbound Resource request completion claim.')
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.stderr.log').write_text('\n'.join(diagnostics), encoding='utf-8')
summary = dict(total=len(cases), passed=sum(case['passed'] for case in cases), native_exits=exits,
    source_stable=report['source_stable'], binary_stable=report['binary_stable'], sanitizer_clean=report['sanitizer_clean'])
print(json.dumps(summary))
raise SystemExit(0 if cases and summary['total'] == summary['passed'] and all(code == 0 for code in exits) and
    all(report[key] for key in ('source_stable', 'binary_stable', 'driver_stable', 'sanitizer_clean')) else 1)
