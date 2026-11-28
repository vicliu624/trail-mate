"""ResourcePart -> actual accept -> business queue/store/proof OOM controls."""
import argparse
import hashlib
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
assert before == manifest['source_sha256']
for name, digest in manifest['generated_files_sha256'].items():
    assert sha(manifest_path.parent / name) == digest, name
binary_before = sha(binary)
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.loglevel = RNS.LOG_ERROR
output.parent.mkdir(parents=True, exist_ok=True)

class PeerLink:
    mtu, mdu, traffic_timeout_factor, rtt = 500, 431, 6, 0.1
    type = RNS.Destination.LINK
    hash = link_id = bytes(range(16))
    def encrypt(self, data):
        return Token(bytes(range(64))).encrypt(data)
    def resource_concluded(self, resource):
        self.concluded = resource.hash

def trial(name, failure, fields):
    with tempfile.TemporaryDirectory(prefix='resource_consumer_', dir=output.parent) as directory, tempfile.TemporaryFile() as errors:
        state = Path(directory).resolve()
        assert state.is_relative_to(output.parent.resolve())
        native_state = str(state)
        if args.wsl_distribution:
            native_state = '/mnt/' + state.drive[0].lower() + state.as_posix()[2:]
        process = subprocess.Popen([*command, native_state], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=errors, text=True, encoding='utf-8', errors='replace')
        wire_records = []
        def exchange(line):
            process.stdin.write(line + '\n')
            process.stdin.flush()
            answer = process.stdout.readline().split()
            if not answer: raise RuntimeError('native stopped')
            return answer
        observed, proof_count, compatible = [], 0, False
        failure_error = None
        try:
            info = exchange('INFO')
            recipient = RNS.Identity(create_keys=False)
            assert recipient.load_public_key(bytes.fromhex(info[1]))
            destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            message = LXMF.LXMessage(destination, source, 'Resource consumer useful text', fields=fields)
            message.timestamp = 1794480000
            message.pack()
            link = PeerLink()
            resource = RNS.Resource(message.packed, link, advertise=False, auto_compress=False)
            advertisement = RNS.Packet(link, ResourceAdvertisement(resource).pack(), context=RNS.Packet.RESOURCE_ADV)
            advertisement.pack()
            prefix = 'ENQUEUE ' + author.get_public_key().hex() + ' ' + source.hash.hex() + ' '
            exchange(prefix + advertisement.raw.hex())
            for index, part in enumerate(resource.parts):
                packet = RNS.Packet(link, part.data, context=RNS.Packet.RESOURCE)
                packet.pack()
                if index == len(resource.parts) - 1: exchange('FAULT ' + str(failure))
                observed = exchange(prefix + packet.raw.hex())
                wire_records.append(packet.raw.hex())
                # These small fixtures fit the advertised initial receive window.
            count = int(observed[6])
            frames = [bytes.fromhex(value) for value in observed[7:7 + count]]
            proof_count = 0
            for frame in frames:
                packet = RNS.Packet(None, frame)
                assert packet.unpack()
                proof_count += packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.RESOURCE_PRF
            own = observed.index('OWN')
            mem = observed.index('MEM')
            queued = int(observed[3])
            if failure:
                compatible = queued == 0 and proof_count == 0 and observed[own + 1] == '0' and observed[own + 3] == '0'
                state_values = exchange('STATE')
                compatible &= state_values[1:3] == ['0', '0']
            else:
                compatible = queued == 1 and proof_count == 0 and observed[own + 1] == '1' and observed[own + 3] == '0'
                business = exchange('BUSINESS_DRAIN')
                emitted = exchange('FRAMES')
                compatible &= business[1:3] == ['1', '1']
                final_proofs = []
                for frame in emitted[2:2 + int(emitted[1])]:
                    packet = RNS.Packet(None, bytes.fromhex(frame))
                    assert packet.unpack()
                    if packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.RESOURCE_PRF:
                        final_proofs.append(packet)
                compatible &= len(final_proofs) == 1 and final_proofs[0].data == resource.hash + resource.expected_proof
                if final_proofs:
                    resource.validate_proof(final_proofs[0].data)
                    compatible &= resource.status == RNS.Resource.COMPLETE
        except (RuntimeError, BrokenPipeError) as error:
            failure_error = type(error).__name__
        finally:
            try: process.stdin.close()
            except BrokenPipeError: pass
            process.stdout.read()
            native_exit = process.wait()
            errors.seek(0)
            diagnostics = errors.read().decode('utf-8', errors='replace')
        return {'name': name, 'fault': failure, 'compatible': bool(compatible and native_exit == 0),
            'native_exit': native_exit, 'observed': observed, 'stderr': diagnostics, 'error': failure_error,
            'final_packet': wire_records[-1] if wire_records else None,
            'fault_calls': int(observed[observed.index('MEM') + 1]) if 'MEM' in observed else None}

cases = []
for name, fields in [('small', {}), ('optional_resource', {0x70: bytes(1200)})]:
    normal = trial(name, 0, fields)
    cases.append(normal)
    if normal['fault_calls'] is not None:
        for failure in range(1, normal['fault_calls'] + 1):
            cases.append(trial(name + '_fault_' + str(failure), failure, fields))
after = {name: sha(root / name) for name in before}
report = {'source_revision': args.source_revision, 'source_manifest': manifest, 'source_stable': before == after,
    'binary_stable': binary_before == sha(binary), 'probe_sha256': binary_before, 'native_command': command,
    'invocation': [sys.executable, *sys.argv], 'total': len(cases), 'compatible': sum(case['compatible'] for case in cases),
    'cases': cases, 'scope': 'Actual resource final-packet receive/consumer + real ChatService/SQLite + official ResourcePrf; host carrier, heap and UI ports are explicit.'}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('total', 'compatible', 'source_stable', 'binary_stable')}))
assert before == after and binary_before == sha(binary)
assert (report['compatible'] < report['total']) if args.expect_unsafe_baseline else all(case['compatible'] for case in cases)
