"""Full scoped PN receive/publication fault sweep with official node deletion."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import LXMF
import LXMF.LXStamper as LXStamper
from LXMF.LXMPeer import LXMPeer
import RNS
from RNS.Cryptography import Token
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'output'):
    parser.add_argument('--' + name, required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--expect-unsafe-baseline', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
binary, output = Path(args.probe_local_file), Path(args.output)
manifest_path = binary.parent / 'resource_consumer/generation_manifest.json'
manifest = json.loads(manifest_path.read_text())
sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256'], 'Source differs from configured actual PN fixture'
for name, digest in manifest['generated_files_sha256'].items():
    assert sha(manifest_path.parent / name) == digest, name
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
output.parent.mkdir(parents=True, exist_ok=True)
RNS.loglevel = RNS.LOG_ERROR
author, recipient = RNS.Identity(create_keys=False), RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
assert recipient.load_private_key(bytes(range(0x40, 0x60)) + bytes(range(0xa0, 0xc0)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.Identity.known_ratchets[destination.hash] = None

def make_message(text, fields=None):
    message = LXMF.LXMessage(destination, source, text, fields=fields or {}, desired_method=LXMF.LXMessage.PROPAGATED)
    message.timestamp = 1794480000
    message.pack()
    assert LXMF.LXMessage.unpack_from_bytes(message.packed).signature_validated
    return message, umsgpack.unpackb(message.propagation_packed)[1][0]

item, small = make_message('Scoped PN consumer text')
_, optional = make_message('Useful text with optional bytes', {0x70: bytes(32000)})
_, fields_only = make_message('', {0x70: 1})
_, invalid_custom = make_message('critical custom field must reject', {0xfb: 3, 0xfc: b'data'})
bad_signature_plain = item.packed[16:32] + bytes([item.packed[32] ^ 1]) + item.packed[33:]
bad_signature = destination.hash + destination.encrypt(bad_signature_plain)
bad_token = small[:-1] + bytes([small[-1] ^ 1])
reencrypted = destination.hash + destination.encrypt(item.packed[16:])
raw = b'\x95\x01\xc4\0' + umsgpack.packb(b'canonical expansion') + b'\x81\x70\xdc' + struct.pack('>H', 8000)
raw += (b'\xca' + struct.pack('>f', 1.25)) * 8000 + b'\xc0'
canonical = umsgpack.packb(umsgpack.unpackb(raw)[:4])
assert len(raw) < 65536 < len(canonical)
domain = destination.hash + source.hash + canonical
expanded_wire = destination.hash + source.hash + author.sign(domain + RNS.Identity.full_hash(domain)) + raw
assert LXMF.LXMessage.unpack_from_bytes(expanded_wire).signature_validated
expanded = destination.hash + destination.encrypt(expanded_wire[16:])

class Node:
    def __init__(self, directory, messages):
        directory.mkdir()
        self.router = LXMF.LXMRouter.__new__(LXMF.LXMRouter)
        self.router.identity_allowed = lambda identity: identity.hash == recipient.hash
        self.router.propagation_entries = {}
        self.router.client_propagation_messages_served = 0
        self.ids = []
        for data in messages:
            transient = RNS.Identity.full_hash(data)
            file = directory / transient.hex()
            file.write_bytes(data + bytes(LXStamper.STAMP_SIZE))
            self.router.propagation_entries[transient] = [destination.hash, str(file)]
            self.ids.append(transient)
        self.deleted = set()
    def response(self):
        messages = self.router.message_get_request(LXMPeer.MESSAGE_GET_PATH, [self.ids, None, 64], bytes(16), recipient, 0)
        return umsgpack.packb(messages)
    def consume(self, frames, allowed):
        for wire in frames:
            packet = RNS.Packet(None, wire)
            assert packet.unpack() and packet.packet_type == RNS.Packet.DATA and packet.context == RNS.Packet.REQUEST
            request = umsgpack.unpackb(Token(bytes(range(64))).decrypt(packet.data))
            assert request[1] == RNS.Identity.truncated_hash(LXMPeer.MESSAGE_GET_PATH.encode())
            assert request[2][0] is None and set(request[2][1]).issubset(allowed)
            self.router.message_get_request(LXMPeer.MESSAGE_GET_PATH, request[2], packet.getTruncatedHash(), recipient, request[0])
            self.deleted.update(request[2][1])

def trial(name, messages, valid_indexes, queued_expected, phase, failure):
    with tempfile.TemporaryDirectory(prefix='pn_consumer_', dir=output.parent) as directory, tempfile.TemporaryFile() as errors:
        state = Path(directory).resolve()
        assert state.is_relative_to(output.parent.resolve())
        native_state = str(state) if not args.wsl_distribution else '/mnt/' + state.drive[0].lower() + state.as_posix()[2:]
        node = Node(state / 'node', messages)
        allowed = {node.ids[index] for index in valid_indexes}
        response = node.response()
        process = subprocess.Popen([*command, native_state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=errors, text=True, encoding='utf-8', errors='replace')
        observations, compatible, error, calls = [], True, None, 0
        def exchange(line):
            process.stdin.write(line + '\n')
            process.stdin.flush()
            values = process.stdout.readline().split()
            if not values: raise RuntimeError('native stopped')
            if values[0] != 'STATE': return values
            keys = ('queue', 'owners', 'pending', 'haves', 'stage', 'rows', 'hashes', 'persistent', 'rejected', 'volatile', 'ram', 'incarnation', 'requests', 'reserved', 'frame_count')
            result = dict(zip(keys, map(int, values[1:16])))
            result['frames'] = [bytes.fromhex(value) for value in values[16:16 + result['frame_count']]]
            mem = values.index('MEM')
            result.update(zip(('fault_calls', 'live', 'peak'), map(int, values[mem + 1:mem + 4])))
            assert result['reserved'] == 0
            observations.append({**result, 'frames': [frame.hex() for frame in result['frames']]})
            return result
        try:
            assert exchange('INFO') == ['INFO', recipient.get_public_key().hex(), destination.hash.hex()]
            exchange('FAULT ' + str(failure if phase == 'receive' else 0))
            received = exchange(' '.join(('DOWNLOAD', author.get_public_key().hex(), source.hash.hex(), response.hex())))
            calls = received['fault_calls']
            compatible &= received['rows'] == 0 and received['hashes'] == 0 and received['haves'] == 0 and not received['frames']
            if failure and phase == 'receive':
                compatible &= received['queue'] <= queued_expected
                if len(messages) == 1: compatible &= received['queue'] == 0 and received['owners'] == 0 and received['pending'] == 0
            else:
                compatible &= received['queue'] == queued_expected
            if phase == 'publish':
                exchange('FAULT ' + str(failure))
                published = exchange('BUSINESS_OK')
                calls = published['fault_calls']
                compatible &= published['rows'] == published['hashes'] == queued_expected
                node.consume(published['frames'], allowed if published['rows'] else set())
                exchange('FAULT 0')
                for _ in range(2):
                    retry = exchange('TICK 1001')
                    node.consume(retry['frames'], allowed if retry['rows'] else set())
                compatible &= node.deleted == allowed
            elif not failure:
                exchange('FAULT 0')
                rejected = exchange('BUSINESS_RAM')
                compatible &= rejected['rows'] == 0 and rejected['haves'] == 0 and not rejected['frames']
        except (RuntimeError, BrokenPipeError, AssertionError) as caught:
            compatible = False
            error = type(caught).__name__ + ': ' + str(caught)
        finally:
            try: process.stdin.close()
            except BrokenPipeError: pass
            process.stdout.read()
            native_exit = process.wait()
            errors.seek(0)
            diagnostics = errors.read().decode('utf-8', errors='replace')
        clean = not any(text in diagnostics for text in ('ERROR: AddressSanitizer', 'LeakSanitizer', 'runtime error:'))
        return {'name': name, 'phase': phase, 'fault': failure, 'native_exit': native_exit, 'compatible': bool(compatible and native_exit == 0 and clean),
            'fault_calls': calls, 'observations': observations, 'error': error, 'stderr': diagnostics,
            'official_deleted': [value.hex() for value in node.deleted], 'input_owner_bytes': len(response)}

cases = []
vectors = [('small', [small], [0], 1), ('optional', [optional], [0], 1),
    ('canonical_expansion', [expanded], [0], 1), ('duplicate', [small, small], [0], 1),
    ('reencrypted', [small, reencrypted], [0, 1], 1), ('partial', [small, bad_token], [0], 1),
    ('bad_signature', [bad_signature], [], 0), ('fields_only', [fields_only], [], 0), ('invalid_custom', [invalid_custom], [], 0)]
for name, messages, valid, queued in vectors:
    for phase in ('receive', 'publish'):
        control = trial(name, messages, valid, queued, phase, 0)
        cases.append(control)
        if control['compatible'] and queued:
            for failure in range(1, control['fault_calls'] + 1):
                cases.append(trial(name, messages, valid, queued, phase, failure))
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'source_manifest': manifest, 'source_stable': before == after,
    'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before, 'native_command': command,
    'invocation': [sys.executable, *sys.argv], 'total': len(cases), 'compatible': sum(case['compatible'] for case in cases), 'cases': cases,
    'scope': 'Complete actual PN response/decrypt/queue/token-aware commit/pump/get sender. malloc/new injection on consumer or post-SQL publication/send; carrier capture and test setup excluded; official node performs real get/haves deletion.'}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('total', 'compatible', 'source_stable', 'binary_stable')}))
assert before == after and binary_before == sha(binary)
assert (report['compatible'] < report['total']) if args.expect_unsafe_baseline else all(case['compatible'] for case in cases)
