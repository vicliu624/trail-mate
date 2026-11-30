"""Official signed ticket -> real Worker auth/commit -> cold Worker -> enforcer.

The only injected collaborators are physical packet-radio transport, UTC,
SDK registration/watchdog isolation, and wire forwarding. No native storage
insertion, authenticated-observer call, or production cryptographic replacement.
"""
import argparse
import hashlib
import importlib
import importlib.metadata
import json
import os
from pathlib import Path
import select
import shlex
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import types
from unittest.mock import patch

import LXMF
import RNS
from LXMF.LXMRouter import LXMRouter
from LXMF.Storage import LXMFStore
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument('--probe', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--source-root', type=Path, required=True)
provenance = parser.add_mutually_exclusive_group(required=True)
provenance.add_argument('--source-manifest', type=Path)
provenance.add_argument('--build-result', type=Path)
provenance.add_argument('--runtime-build', type=Path,
                        help='Ordinary CI check of the actual runtime build; no FULL handoff qualification')
parser.add_argument('--compile-commands', type=Path, required=True)
args = parser.parse_args()
root = args.source_root.resolve()
ci_build = args.runtime_build.resolve() if args.runtime_build is not None else None
ordinary = args.build_result is not None or ci_build is not None
binding_path = ci_build / 'compile_commands.json' if ci_build else (args.build_result if ordinary else args.source_manifest)
handoff = {} if ci_build else json.loads(binding_path.read_text())
if ci_build:
    qualification = {'mode': 'ordinary_ci_runtime_build', 'full_qualified': False,
                     'producer_revision_recorded': False,
                     'limit': 'Actual compiler dependencies and object timestamps plus run-boundary hashes; no historical pre-build closure or FULL producer qualification'}
elif ordinary:
    assert handoff['build']['exit'] == 0
    assert handoff['changed_actual_dependencies'] == []
    assert handoff['packages_stable'] is True
    missing = handoff['missing_prebuild_dependency_baselines']
    assert len(missing) == len(set(missing)) == 106
    assert all(Path(name).is_relative_to('/usr/include/c++/13') and
               Path(name).suffix in ('', '.tcc') for name in missing)
    qualification = {'mode': 'ordinary_build_result', 'full_qualified': False,
                     'missing_prebuild_dependency_baselines': missing,
                     'producer_source_stable': handoff['source_stable'],
                     'producer_workflow_exit': handoff['workflow_exit'],
                     'limit': 'Successful common build with 106 standard-library prehash gaps; not FULL replay qualification'}
else:
    assert handoff.get('eligible_for_replay') is True
    qualification = {'mode': 'full_source_manifest', 'full_qualified': True}
revision = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()
tree = subprocess.check_output(['git', 'rev-parse', 'HEAD^{tree}'], cwd=root, text=True).strip()
if not ordinary:
    assert revision == handoff['source_revision'] and tree == handoff['source_tree']


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def material_path(value):
    value = str(value).replace('\\', '/')
    if len(value) > 2 and value[1:3] == ':/':
        value = '/mnt/' + value[0].lower() + value[2:]
    path = Path(value)
    return path if path.is_absolute() else root / path


def check_artifact(binding, sized=False):
    path = material_path(binding['path'])
    assert path.is_file() and digest(path) == binding['sha256'], str(path)
    if sized:
        assert isinstance(binding['bytes'], int)
    if 'bytes' in binding:
        assert path.stat().st_size == binding['bytes']
    return path


if ci_build:
    # CI reaches this driver only after its real CMake build succeeds. Bind
    # the existing outputs directly; do not invent an eligible handoff or the
    # historical producer's 106 missing standard-library pre-build hashes.
    catalog = json.loads(binding_path.read_text())
    actual_sources = {}
    dependency_cache = {}
    for entry in catalog:
        command = entry.get('arguments') or shlex.split(entry['command'])
        output = command[command.index('-o') + 1]
        if not any('CMakeFiles/' + name + '.dir/' in output for name in ('linux_ratchet_runtime', 'f02_ticket_vertical')):
            continue
        obj = Path(entry['directory']) / output
        depfile = obj.with_name(obj.name + '.d')
        assert obj.is_file() and depfile.is_file(), str(obj)
        object_mtime = obj.stat().st_mtime_ns
        dependencies = shlex.split(depfile.read_text().replace('\\\n', ' ').split(':', 1)[1])
        for value in {*dependencies, entry['file']}:
            path = Path(value)
            if not path.is_absolute():
                path = Path(entry['directory']) / path
            key = str(path)
            if key not in dependency_cache:
                path = path.resolve()
                dependency_cache[key] = path.stat().st_mtime_ns
                if path.is_relative_to(root):
                    actual_sources[path.relative_to(root).as_posix()] = digest(path)
            assert object_mtime >= dependency_cache[key], key
    assert actual_sources
    runtime_archive = ci_build / 'linux_ratchets/liblinux_ratchet_runtime.a'
    executable = ci_build / 'ticket_vertical/f02_ticket_vertical'
    map_file = executable.with_name(executable.name + '.map')
    handoff = {'source_revision': revision, 'source_tree': tree, 'source_sha256': actual_sources,
               'source_revision_scope': 'Current checkout at validation; not a recorded producer revision',
               'runtime_archive': {'target': 'linux_ratchet_runtime', 'path': str(runtime_archive),
                                   'sha256': digest(runtime_archive), 'bytes': runtime_archive.stat().st_size},
               'executables': {'f02_ticket_vertical': {'path': str(executable), 'sha256': digest(executable),
                   'bytes': executable.stat().st_size, 'map': {'path': str(map_file), 'sha256': digest(map_file),
                                                              'bytes': map_file.stat().st_size}}},
               'compile_commands': {'path': str(binding_path), 'sha256': digest(binding_path),
                                    'bytes': binding_path.stat().st_size}}
source_expected = handoff['source_sha256']
assert source_expected
if not ordinary:
    assert any(value.endswith('linux_ticket_vertical/reference.py') for value in source_expected)
driver_paths = (Path(__file__).resolve(), Path(__file__).resolve().with_name('CMakeLists.txt'))
driver_before = {str(path): digest(path) for path in driver_paths}


def source_hashes():
    return {name: digest(root / name) for name in source_expected}


assert source_hashes() == source_expected
archive = handoff['runtime_archive']
if not ordinary:
    assert archive['target'] == 'linux_ratchet_runtime'
archive_path = check_artifact(archive, True)
binding = handoff['executables']['f02_ticket_vertical']
assert check_artifact(binding, True).resolve() == args.probe.resolve()
map_path = check_artifact(binding['map'], True)
assert archive_path.name in map_path.read_text(errors='replace')
assert 'linux_mesh_worker.cpp.o' in map_path.read_text(errors='replace')
assert check_artifact(handoff['compile_commands']).resolve() == args.compile_commands.resolve()
commands = json.loads(args.compile_commands.read_text())
closure = [entry for entry in commands if any(name in entry.get('command', ' '.join(entry.get('arguments', [])))
           for name in ('linux_ratchet_runtime.dir', 'f02_ticket_vertical.dir'))]
assert any(entry['file'].endswith('linux_mesh_worker.cpp') for entry in closure)
assert any(entry['file'].endswith('probe_sender.cpp') for entry in closure)
assert all('-fsanitize=address,undefined' in entry.get('command', ' '.join(entry.get('arguments', [])))
           and '-UNDEBUG' in entry.get('command', ' '.join(entry.get('arguments', []))) for entry in closure)
artifact_before = {str(path): digest(path) for path in
                   (args.probe, binding_path, args.compile_commands, archive_path, map_path)}
modules = [importlib.import_module(name) for name in
           ('RNS.Link', 'RNS.Stamps', 'RNS.Identity', 'RNS.Destination', 'RNS.Packet',
            'LXMF.LXMessage', 'LXMF.LXMRouter', 'LXMF.Storage')]
oracle_before = {str(Path(module.__file__)): digest(Path(module.__file__)) for module in modules}
versions = {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')}
assert versions == {'rns': '1.6.0', 'lxmf': '1.3.0', 'cryptography': '50.0.0'}
epoch = 1794441600
runtime = types.SimpleNamespace(is_connected_to_shared_instance=False,
    is_blackholed=lambda identity_hash: False, get_packet_rssi=lambda packet_hash: None,
    get_packet_snr=lambda packet_hash: None, get_packet_q=lambda packet_hash: None)
interface = types.SimpleNamespace(HW_MTU=500, reports_phy_stats=False, destination_cost=0)
cases, runs, transcript, enforcement = [], [], [], []
natives = []


class RNodeCarrier:
    def __init__(self):
        self.sequence = 0
        self.pending = None

    def encode(self, wire):
        assert 0 < len(wire) <= 508
        header = bytes([(self.sequence << 4) | int(len(wire) > 254)])
        self.sequence = (self.sequence + 1) & 15
        return [header + wire[start:start + 254] for start in range(0, len(wire), 254)]

    def decode(self, packets):
        frames = []
        for air in packets:
            assert 1 < len(air) <= 255 and not air[0] & 0x0e
            sequence, payload = air[0] >> 4, air[1:]
            if not air[0] & 1:
                self.pending = None
                frames.append(payload)
            elif self.pending is None or self.pending[0] != sequence:
                self.pending = (sequence, payload)
            else:
                assert len(self.pending[1]) + len(payload) <= 508
                frames.append(self.pending[1] + payload)
                self.pending = None
        return frames


class Native:
    def __init__(self, directory, errors):
        self.directory = directory
        self.air = RNodeCarrier()
        self.buffer = b''
        self.recorded = False
        self.process = subprocess.Popen([str(args.probe.resolve()), str(directory)], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=errors, bufsize=0,
            env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',
                     UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1'))
        natives.append(self)
        ready = self.read('READY')
        self.public, self.destination = bytes.fromhex(ready[1]), bytes.fromhex(ready[2])
        identity = RNS.Identity(create_keys=False)
        assert identity.load_public_key(self.public)
        self.target = RNS.Destination(identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
        assert self.target.hash == self.destination
        RNS.Identity.remember(bytes(32), self.destination, self.public)

    def read(self, prefix):
        deadline = time.monotonic() + 30
        while True:
            while b'\n' not in self.buffer:
                remaining = deadline - time.monotonic()
                assert remaining > 0, ('native command timeout', self.process.poll(), prefix)
                readable, _, _ = select.select([self.process.stdout], [], [], remaining)
                assert readable, ('native command timeout', self.process.poll(), prefix)
                chunk = os.read(self.process.stdout.fileno(), 65536)
                assert chunk, ('native EOF', self.process.poll(), prefix)
                self.buffer += chunk
            raw, self.buffer = self.buffer.split(b'\n', 1)
            line = raw.decode('utf-8')
            transcript.append({'native': line.rstrip()})
            fields = line.split()
            if fields and fields[0] == prefix:
                return fields

    def request(self, line, prefix=None):
        requests = [line]
        if line.startswith('RX '):
            requests = ['RX ' + air.hex() for air in self.air.encode(bytes.fromhex(line[3:]))]
        for request in requests:
            transcript.append({'request': request})
            self.process.stdin.write((request + '\n').encode('utf-8'))
            self.process.stdin.flush()
            response = self.read(prefix or line.split()[0])
        return response

    def poll(self, milliseconds=100):
        fields = self.request(f'POLL {milliseconds}', 'FRAMES')
        count = int(fields[1])
        assert fields[2 + count] == 'OUT'
        assert len(fields[4 + count:]) == int(fields[3 + count])
        return self.air.decode([bytes.fromhex(value) for value in fields[2:2 + count]]), fields[4 + count:]

    def stop(self):
        stopped = self.request('STOP', 'STOP')
        self.process.stdin.close()
        code = self.process.wait(timeout=30)
        remainder = (self.buffer + self.process.stdout.read()).decode('utf-8')
        runs.append({'exit': code, 'remaining_stdout': remainder, 'shutdown_outcomes': stopped})
        self.recorded = True
        assert code == 0 and not remainder
        return stopped


def packet(raw):
    value = RNS.Packet(None, raw)
    assert value.unpack()
    value.receiving_interface = interface
    return value


def announce(destination, cost):
    previous = getattr(destination, '_ticket_vertical_emission', epoch - 1)
    emitted_s = max(epoch, previous + 1)
    payload = [b'Ticket vertical', None if cost is None else int(cost), None, cost]
    with patch('time.time', return_value=float(emitted_s)):
        value = destination.announce(app_data=umsgpack.packb(payload), path_response=True, send=False)
    value.pack()
    observed = packet(value.raw)
    assert int.from_bytes(observed.data[79:84], 'big') == emitted_s
    assert observed.data[148 + (32 if observed.context_flag == RNS.Packet.FLAG_SET else 0):] == umsgpack.packb(payload)
    assert RNS.Identity.validate_announce(observed)
    destination._ticket_vertical_emission = emitted_s
    return value.raw


def await_policy(native, destination, cost):
    for _ in range(50):
        value = native.request('STATE ' + destination.hash.hex())
        if value[1:4] == ['1', '1' if cost is None else '2', '0' if cost is None else str(int(cost * 256))]:
            return value
        native.poll()
    raise AssertionError(('announce policy not projected', value))


def ticket_rows(native):
    database = native.directory / 'lxmf-tickets.sqlite'
    if not database.exists():
        return []
    with sqlite3.connect(database.resolve().as_uri() + '?mode=ro', uri=True) as connection:
        # This witness never writes or calls a production/provider test hook.
        return connection.execute('SELECT local_source,remote_destination,ticket,expires FROM lxmf_outbound_tickets').fetchall()


def invalid_ticket_stamp(message_hash, valid_ticket_stamp, target_cost):
    """Choose a negative control that fails ticket matching AND PoW fallback."""
    workblock = RNS.Stamps.stamp_workblock(message_hash)
    for nonce in range(256):
        candidate = nonce.to_bytes(16, 'big')
        if candidate != valid_ticket_stamp and not RNS.Stamps.stamp_valid(candidate, target_cost, workblock):
            return candidate
    raise AssertionError('No invalid 16-byte stamp found for negative control')


with tempfile.TemporaryDirectory(prefix='f02-ticket-vertical-') as temporary, tempfile.TemporaryFile() as errors:
    folder = Path(temporary)
    native = None
    try:
        with patch.object(RNS.Transport, 'register_destination', lambda destination: None), \
             patch.object(RNS.Transport, 'register_link', lambda link: None), \
             patch.object(RNS.Link, 'start_watchdog', lambda self: None), \
             patch.object(RNS.Reticulum, 'get_instance', return_value=runtime), \
             patch('time.time', return_value=float(epoch)):
            recipient = RNS.Identity(create_keys=False)
            assert recipient.load_private_key(bytes(range(64)))
            destination = RNS.Destination(recipient, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            store = LXMFStore(str(folder / 'official.sqlite'))
            router = LXMRouter.__new__(LXMRouter)
            router.store = store
            router._enforce_stamps = True
            router.delivery_destinations = {destination.hash: destination}
            router.ignored_list = []
            router.backchannel_links = {}
            router.incoming_delivery_resource_lock = threading.Lock()
            router.incoming_delivery_resources = {}
            router.delivery_per_transfer_limit = 1000
            accepted, emitted, links = [], [], {}
            router._LXMRouter__delivery_callback = lambda message: accepted.append(message)
            original_delivery = router.lxmf_delivery

            def enforce(*arguments, **keywords):
                result = original_delivery(*arguments, **keywords)
                enforcement.append({'accepted': result, 'wire_sha256': hashlib.sha256(arguments[0]).hexdigest()})
                return result

            router.lxmf_delivery = enforce

            def send(value):
                value.pack()
                emitted.append(bytes(value.raw))

            def pump():
                frames, outcomes = native.poll()
                for raw in frames:
                    value = packet(raw)
                    if value.packet_type == RNS.Packet.LINKREQUEST and value.destination_hash == destination.hash:
                        value.destination = destination
                        link = RNS.Link.validate_request(destination, value.data, value)
                        assert link is not None and link.status == RNS.Link.HANDSHAKE
                        router.delivery_link_established(link)
                        links[link.link_id] = link
                    elif value.destination_type == RNS.Destination.LINK and value.destination_hash in links:
                        link = links[value.destination_hash]
                        value.link = link
                        if value.context == RNS.Packet.LRRTT:
                            link.rtt_packet(value)
                        else:
                            link.receive(value)
                while emitted:
                    native.request('RX ' + emitted.pop(0).hex())
                return outcomes

            def worker_send(text):
                count = len(accepted)
                request = native.request('SEND ' + destination.hash.hex() + ' ' + text.encode().hex())
                assert request[1] == '1'
                outcomes = []
                for _ in range(450):
                    outcomes += pump()
                    if len(accepted) == count + 1:
                        message = accepted[-1]
                        assert message.signature_validated and message.source_hash == native.destination
                        assert message.destination_hash == destination.hash and message.content.decode() == text
                        return message, outcomes
                raise AssertionError(('official recipient callback missing', request, outcomes))

            with patch.object(RNS.Packet, 'send', send):
                native = Native(folder / 'native', errors)
                destination.stamp_cost = None
                native.request('RX ' + announce(destination, None).hex())
                await_policy(native, destination, None)
                warmup, _ = worker_send('Establish incoming ticket link')
                assert warmup.stamp is None and len(links) == 1 and ticket_rows(native) == []
                link = next(iter(links.values()))
                assert link.status == RNS.Link.ACTIVE
                entry = router.generate_ticket(native.destination, expiry=3600)
                assert isinstance(entry, list) and len(entry[1]) == 16 and entry[0] == epoch + 3600

                def deliver_ticket(ticket_entry, content, corrupt_signature=False):
                    message = LXMF.LXMessage(native.target, destination, content, fields={LXMF.FIELD_TICKET: ticket_entry},
                                             desired_method=LXMF.LXMessage.DIRECT)
                    message.pack()
                    payload = bytearray(message.packed)
                    if corrupt_signature:
                        payload[32] ^= 0x80
                    RNS.Packet(link, bytes(payload)).send()
                    while emitted:
                        native.request('RX ' + emitted.pop(0).hex())

                for control, invalid_entry, corrupt in (
                    ('bad_signature', entry, True),
                    ('string_ticket', [entry[0], 's' * 16], False),
                ):
                    deliver_ticket(invalid_entry, control, corrupt)
                    for _ in range(5):
                        pump()
                    assert ticket_rows(native) == [], control
                    cases.append({'control': control, 'no_committed_native_row': True})
                deliver_ticket(entry, 'Authenticated real issued ticket')
                for _ in range(50):
                    pump()
                    rows = ticket_rows(native)
                    if rows:
                        break
                assert rows == [(native.destination, destination.hash, entry[1], float(entry[0]))]
                # Worker diagnostics use the production packet-log sink; the
                # native stdout stream contains only the probe command protocol.
                packet_log_path = native.directory / 'logs' / 'lora.log'
                for _ in range(50):
                    packet_log = packet_log_path.read_text()
                    if 'ticket remember' in packet_log and 'admission=0' in packet_log and \
                            'ticket storage' in packet_log and 'committed=1' in packet_log:
                        break
                    pump()
                transcript.append({'packet_log': packet_log})
                assert 'ticket remember' in packet_log and 'admission=0' in packet_log
                assert 'ticket storage' in packet_log and 'committed=1' in packet_log
                local_public, local_destination = native.public, native.destination
                cases.append({'control': 'actual_authenticated_commit', 'rows': len(rows),
                              'ticket_sha256': hashlib.sha256(entry[1]).hexdigest(), 'expires_s': entry[0]})
                native.stop()
                native = None
                links.clear()
                emitted.clear()

                native = Native(folder / 'native', errors)
                assert native.public == local_public and native.destination == local_destination
                assert ticket_rows(native) == rows
                for cost in (None, 3.25):
                    destination.stamp_cost = cost
                    native.request('RX ' + announce(destination, cost).hex())
                    await_policy(native, destination, cost)
                    message, outcomes = worker_send('Cold ticket ' + str(cost))
                    assert len(message.stamp) == 16
                    expected_stamp = hashlib.sha256(entry[1] + message.hash).digest()[:16]
                    assert message.stamp == expected_stamp
                    if cost is not None:
                        assert message.stamp_checked and message.stamp_valid
                    # None advertises no PoW requirement, yet the sender must
                    # still choose the live ticket. Independently require it at
                    # the original official enforcer, with duplicate override.
                    destination.stamp_cost = 3.25
                    assert router.lxmf_delivery(message.packed, RNS.Destination.LINK, allow_duplicate=True)
                    unpacked = umsgpack.unpackb(message.packed[96:])
                    stripped = message.packed[:96] + umsgpack.packb(unpacked[:4])
                    wrong_stamp = invalid_ticket_stamp(message.hash, expected_stamp, destination.stamp_cost)
                    wrong = message.packed[:96] + umsgpack.packb(unpacked[:4] + [wrong_stamp])
                    assert not router.lxmf_delivery(stripped, RNS.Destination.LINK, allow_duplicate=True)
                    assert not router.lxmf_delivery(wrong, RNS.Destination.LINK, allow_duplicate=True)
                    cases.append({'control': 'cold_actual_worker_ticket_first', 'advertised_cost': cost,
                                  'message_hash': message.hash.hex(), 'stamp_bytes': len(message.stamp),
                                  'original_enforcer_accepts': True, 'stripped_and_wrong_rejected': True,
                                  'outcomes': outcomes})
                native.stop()
                native = None
    finally:
        failure = repr(sys.exception()) if sys.exception() is not None else None
        for child in natives:
            if child.recorded:
                continue
            cleanup_error = None
            try:
                if child.process.poll() is None:
                    child.stop()
            except Exception as error:
                cleanup_error = repr(error)
                if child.process.poll() is None:
                    # Only this explicitly launched acceptance child is stopped;
                    # no build or unrelated process is terminated.
                    child.process.terminate()
                    try:
                        child.process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        child.process.kill()
                        child.process.wait()
            if not child.recorded:
                remainder = (child.buffer + child.process.stdout.read()).decode('utf-8', errors='replace')
                runs.append({'exit': child.process.wait(), 'remaining_stdout': remainder,
                             'cleanup_error': cleanup_error, 'shutdown_outcomes': None})
                child.recorded = True
        errors.seek(0)
        diagnostics = errors.read().decode(errors='replace')
        partial = {'scope': 'Partial observations only; postflight not yet complete', 'cases': cases,
                   'native_runs': runs, 'enforcement': enforcement, 'transcript': transcript,
                   'exception': failure, 'stderr': diagnostics, 'qualification': qualification,
                   'producer_source_revision': handoff['source_revision'],
                   'current_source_revision_before': revision, 'driver_sha256': driver_before}
        args.output.with_suffix('.partial.json').write_text(json.dumps(partial, indent=2) + '\n')

assert source_hashes() == source_expected
assert {name: digest(Path(name)) for name in artifact_before} == artifact_before
assert {name: digest(Path(name)) for name in oracle_before} == oracle_before
assert {name: digest(Path(name)) for name in driver_before} == driver_before
revision_after = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()
tree_after = subprocess.check_output(['git', 'rev-parse', 'HEAD^{tree}'], cwd=root, text=True).strip()
if not ordinary:
    assert revision_after == revision
    assert tree_after == tree
assert not diagnostics, diagnostics
assert len(runs) == 2 and all(value['exit'] == 0 for value in runs)
result = {'scope': 'Actual radio/RNode Worker authenticated ticket commit, cold Worker ticket-first delivery and original official enforcer; software carrier',
          'source_revision': handoff['source_revision'], 'source_tree': handoff['source_tree'], 'runtime_handoff': handoff,
          'qualification': qualification,
          'producer_source_revision': None if ci_build else handoff['source_revision'],
          'producer_source_tree': None if ci_build else handoff['source_tree'],
          'current_source_revision_before': revision, 'current_source_tree_before': tree,
          'current_source_revision_after': revision_after, 'current_source_tree_after': tree_after,
          'driver_sha256': driver_before,
          'artifact_sha256': artifact_before, 'oracle_sha256': oracle_before, 'versions': versions,
          'cases': cases, 'native_runs': runs, 'enforcement': enforcement, 'transcript': transcript,
          'compile_closure': closure, 'stderr': diagnostics,
          'limits': 'First radio vertical only; IP, full PN lifecycle, ESP, all provider controls and physical acceptance remain separate.'}
args.output.write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps({'cases': len(cases), 'native_runs': len(runs), 'enforcement': enforcement}))
