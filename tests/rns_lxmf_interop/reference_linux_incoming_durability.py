"""Official peer -> actual Linux protocol -> actual ChatService/SQLite acceptance.

The default mode is the protocol/business seam. --worker selects a separate
actual worker/loopback TCP companion; neither mode certifies PN custody.
The fresh runtime archive handoff is mandatory; no old baseline is imported.
"""
import argparse
from contextlib import ExitStack
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import subprocess
import sys
import tempfile
import types
from unittest.mock import patch

import LXMF
import RNS
from RNS.Resource import ResourceAdvertisement


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def native_path(path, distribution):
    value = path.resolve().as_posix()
    if distribution and len(value) > 2 and value[1] == ':':
        value = '/mnt/' + value[0].lower() + value[2:]
    return value


def handoff_path(value):
    """Resolve an explicit Linux handoff path, including the Windows WSL mount."""
    assert isinstance(value, str) and value.startswith('/'), 'Expected a native Linux absolute handoff path'
    if os.name == 'nt':
        match = re.fullmatch(r'/mnt/([a-zA-Z])/(.+)', value)
        assert match, 'Use the same Linux environment for an artifact outside a Windows drive mount'
        return Path(match[1] + ':/' + match[2]).resolve()
    return Path(value).resolve()


def source_hash_map(value, root):
    assert isinstance(value, dict) and value, 'Missing source hash closure'
    for name, digest in value.items():
        assert isinstance(name, str) and '\\' not in name, 'Source names must be repository-relative POSIX paths'
        path = PurePosixPath(name)
        assert not path.is_absolute() and '..' not in path.parts and ':' not in name and path.parts, 'Invalid source path'
        assert (root / name).resolve().is_relative_to(root), 'Source path escaped the frozen checkout'
        assert isinstance(digest, str) and re.fullmatch('[0-9a-f]{64}', digest), 'Invalid source SHA256'
    return value


def verify_runtime_handoff(manifest, root, args):
    """Validate the primary's terminal, source-bound build before any native run."""
    assert manifest.get('eligible_for_replay') is True, 'Wait for the current terminal runtime handoff'
    assert type(manifest.get('configure_exit')) is int and manifest['configure_exit'] == 0, 'Configure did not succeed'
    assert type(manifest.get('build_exit')) is int and manifest['build_exit'] == 0, 'Build did not succeed'
    revision = manifest.get('source_revision')
    assert isinstance(revision, str) and re.fullmatch('[0-9a-f]{40}', revision), 'Use a full source commit'
    assert revision == args.source_revision, 'Runtime revision label mismatch'
    assert handoff_path(manifest['source_root']) == root, 'Driver is not running from the frozen source checkout'
    head = subprocess.check_output(['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
    tree = subprocess.check_output(['git', '-C', str(root), 'rev-parse', revision + '^{tree}'], text=True).strip()
    assert head == revision and manifest.get('source_tree') == tree, 'Frozen source commit/tree mismatch'
    source_hash_map(manifest['source_sha256'], root)
    verified = {}

    def artifact(record, label, size_required=True):
        assert isinstance(record, dict), 'Missing ' + label
        path = handoff_path(record.get('path'))
        digest = record.get('sha256')
        assert isinstance(digest, str) and re.fullmatch('[0-9a-f]{64}', digest), 'Invalid ' + label + ' digest'
        assert path.is_file() and sha(path) == digest, label + ' hash mismatch'
        if size_required:
            assert type(record.get('bytes')) is int and record['bytes'] > 0 and path.stat().st_size == record['bytes'], label + ' size mismatch'
        if path in verified:
            assert verified[path] == digest, 'Conflicting artifact records'
        verified[path] = digest
        return path

    archive = manifest.get('runtime_archive')
    assert isinstance(archive, dict) and archive.get('target') == 'linux_ratchet_runtime', 'Wrong common runtime target'
    archive_path = artifact(archive, 'runtime archive')
    assert manifest.get('archive_sha256') == archive['sha256'], 'Archive compatibility alias disagrees'
    assert archive_path == args.runtime_archive.resolve(), 'Runtime archive path mismatch'
    commands_path = artifact(manifest.get('compile_commands'), 'compile commands', size_required=False)
    name = 'linux_incoming_worker' if args.worker else 'linux_incoming_durability'
    executable = manifest.get('executables', {}).get(name)
    binary_path = artifact(executable, name)
    assert binary_path == args.probe_local_file.resolve(), 'Probe executable path mismatch'
    assert handoff_path(args.probe) == binary_path, 'Native command does not invoke the bound probe'
    map_path = artifact(executable.get('map'), name + ' link map')
    records = manifest.get('artifacts')
    assert isinstance(records, list) and records, 'Missing object/map/ABI artifact provenance'
    for record in records:
        assert isinstance(record, dict) and isinstance(record.get('kind'), str) and record['kind'], 'Missing artifact kind'
        artifact(record, record['kind'])
    commands = json.loads(commands_path.read_text(encoding='utf-8'))
    assert isinstance(commands, list) and commands, 'Empty compile commands'
    sanitized = {'linux_ratchet_runtime': [], name: []}
    for entry in commands:
        tokens = entry.get('arguments') or shlex.split(entry['command'])
        assert isinstance(tokens, list) and all(isinstance(token, str) for token in tokens), 'Invalid compiler arguments'
        command = ' '.join(tokens)
        for target in sanitized:
            if 'CMakeFiles/' + target + '.dir/' not in command:
                continue
            flags = set()
            for token in tokens:
                if token.startswith('-fsanitize='):
                    flags.update(token.split('=', 1)[1].split(','))
                assert not token.startswith('-fno-sanitize='), 'Sanitizer scope disabled for ' + entry['file']
            assert {'address', 'undefined'} <= flags, 'Missing C/C++ sanitizer scope for ' + entry['file']
            sanitized[target].append(entry['file'])
    assert all(sanitized.values()), 'Compile commands do not contain the actual runtime and probe targets'
    link_map = map_path.read_text(encoding='utf-8', errors='strict')
    assert archive_path.name in link_map, 'Probe map does not reference the handed-off runtime archive'
    required = ['linux_reticulum_links.cpp.o', 'linux_sqlite_chat_store.cpp.o', 'chat_service.cpp.o']
    if args.worker:
        required += ['linux_mesh_worker.cpp.o', 'linux_reticulum_network.cpp.o', 'worker_main.cpp.o', 'worker_wrap.cpp.o']
        headers = [path for path in verified if path.name == 'worker_commit_symbol.h']
        assert len(headers) == 1 and any(path.name == 'worker_commit_symbol.o' for path in verified), 'Missing actual worker ABI probe/header'
        header = headers[0].read_text(encoding='utf-8')
        for macro in ('INCOMING_COMMIT_SYMBOL', 'INCOMING_NETWORK_TICK_SYMBOL'):
            symbol = re.search(r'#define\s+' + macro + r'\s+"([^"]+)"', header)
            assert symbol and '__wrap_' + symbol[1] in link_map, 'Actual worker wrapper is absent from the link map'
    assert all(value in link_map for value in required), 'Missing actual production/test objects in probe map'
    return verified, {target: len(files) for target, files in sanitized.items()}


class Native:
    def __init__(self, command, state, output_directory):
        self.transcript = []
        self.errors = tempfile.TemporaryFile(dir=output_directory)
        self.command = [*command, state]
        self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=self.errors, text=True, encoding='utf-8')
        self.native_pid = None
        self.closed_result = None
        try:
            ready = self.line('READY ').split()
            assert len(ready) == 4, ready
            self.public, self.destination, self.native_pid = bytes.fromhex(ready[1]), bytes.fromhex(ready[2]), int(ready[3])
        except Exception as error:
            error.native_process_result = self.close()
            raise

    def line(self, prefix):
        while True:
            value = self.process.stdout.readline()
            if not value:
                raise RuntimeError('Native process ended before ' + prefix)
            self.transcript.append(value.rstrip())
            if value.startswith(prefix):
                return value

    def command_line(self, command):
        self.transcript.append('> ' + command)
        self.process.stdin.write(command + '\n')
        self.process.stdin.flush()
        return json.loads(self.line('{'))

    def close(self):
        if self.closed_result is not None:
            return self.closed_result
        try:
            self.process.stdin.close()
        except BrokenPipeError:
            pass
        self.transcript.extend(self.process.stdout.read().splitlines())
        code = self.process.wait()
        self.errors.seek(0)
        diagnostics = self.errors.read().decode('utf-8', errors='replace')
        self.errors.close()
        self.closed_result = {'native_exit': code, 'command': self.command, 'launcher_pid': self.process.pid,
                'native_pid': self.native_pid, 'stdout': self.transcript, 'stderr': diagnostics,
                'sanitizer_clean': not any(token in diagnostics for token in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:'))}
        return self.closed_result


class OfficialPeer:
    def __init__(self, native, author, source, clock):
        self.native, self.author, self.source, self.clock = native, author, source, clock
        self.outgoing, self.observations, self.receipts, self.resources = [], [], {}, {}
        self.link = None
        self.interface = types.SimpleNamespace(HW_MTU=500, reports_phy_stats=False)

    def outbound(self, packet):
        # Routing/registration are environment boundaries. Packet.send/pack,
        # Link, cryptography, Resource and receipt validation remain upstream.
        if not packet.packed:
            packet.pack()
        packet.sent = True
        if packet.create_receipt and packet.packet_type == RNS.Packet.DATA and packet.context == RNS.Packet.NONE and packet.destination.type == RNS.Destination.LINK:
            packet.receipt = RNS.PacketReceipt(packet)
            self.receipts[packet.packet_hash.hex()] = packet.receipt
        self.outgoing.append(bytes(packet.raw))
        return True

    def handle(self, state):
        self.observations.append(state)
        for encoded in state['frames']:
            packet = RNS.Packet(None, bytes.fromhex(encoded))
            assert packet.unpack()
            packet.receiving_interface = self.interface
            assert self.link is not None and packet.destination_hash == self.link.link_id
            packet.link = self.link
            if packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.LRPROOF:
                self.clock[0] += 0.5
                self.link.validate_proof(packet)
                assert self.link.status == RNS.Link.ACTIVE
            elif packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.NONE:
                receipt = self.receipts[packet.data[:32].hex()]
                assert receipt.validate_proof_packet(packet) and receipt.proved
            elif packet.packet_type == RNS.Packet.PROOF and packet.context == RNS.Packet.RESOURCE_PRF:
                resource = self.resources[packet.data[:32].hex()]
                resource.validate_proof(packet.data)
                assert resource.status == RNS.Resource.COMPLETE
            elif packet.packet_type == RNS.Packet.DATA:
                self.link.receive(packet)
            else:
                raise AssertionError(('Unexpected native packet', packet.packet_type, packet.context))

    def flush(self):
        while self.outgoing:
            self.handle(self.native.command_line('RX ' + self.outgoing.pop(0).hex()))
        return self.observations[-1]

    def command(self, command):
        state = self.native.command_line(command)
        self.handle(state)
        self.flush()
        return state

    def establish(self):
        announcement = self.source.announce(send=False)
        announcement.pack()
        assert RNS.Identity.validate_announce(announcement)
        state = self.native.command_line('RX ' + announcement.raw.hex())
        assert state['ok'] and not state['frames']
        self.observations.append(state)
        target_identity = RNS.Identity(create_keys=False)
        assert target_identity.load_public_key(self.native.public)
        target = RNS.Destination(target_identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
        assert target.hash == self.native.destination
        self.target = target
        self.link = RNS.Link(target)
        self.flush()
        assert self.link.status == RNS.Link.ACTIVE
        self.link.identify(self.author)
        self.flush()

    def message(self, text, padded=False):
        message = LXMF.LXMessage(self.target, self.source, text, title='', desired_method=LXMF.LXMessage.DIRECT)
        if padded:
            message.fields = {'padding': b'a' * 1200}
        message.pack()
        unpacked = LXMF.LXMessage.unpack_from_bytes(message.packed)
        assert unpacked.signature_validated and unpacked.hash == message.hash
        return message

    def packet(self, packed):
        packet = RNS.Packet(self.link, packed)
        receipt = packet.send()
        assert isinstance(receipt, RNS.PacketReceipt)
        state = self.flush()
        return receipt, state

    def resource(self, packed, compressed=False):
        resource = RNS.Resource(packed, self.link, advertise=False, auto_compress=compressed)
        self.resources[resource.hash.hex()] = resource
        # Execute the complete upstream advertising job synchronously; only
        # watchdog/advertise thread scheduling is ported, not its protocol body.
        resource._Resource__advertise_job()
        state = self.flush()
        return resource, state


class WorkerPeer(OfficialPeer):
    """The actual worker may announce independently of the borrowed peer."""
    def handle(self, state):
        link_frames = []
        for encoded in state['frames']:
            packet = RNS.Packet(None, bytes.fromhex(encoded))
            assert packet.unpack()
            if packet.packet_type == RNS.Packet.ANNOUNCE:
                assert RNS.Identity.validate_announce(packet)
            else:
                link_frames.append(encoded)
        super().handle({**state, 'frames': link_frames})

    def establish(self):
        announcement = self.source.announce(send=False)
        announcement.pack()
        assert RNS.Identity.validate_announce(announcement)
        state = self.native.command_line('RX ' + announcement.raw.hex())
        assert state['ok']
        self.handle(state)
        identity = RNS.Identity(create_keys=False)
        assert identity.load_public_key(self.native.public)
        self.target = RNS.Destination(identity, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
        assert self.target.hash == self.native.destination
        self.link = RNS.Link(self.target)
        self.flush()
        assert self.link.status == RNS.Link.ACTIVE
        self.link.identify(self.author)
        self.flush()


def worker_cases(check, get_peer, restart):
    peer = get_peer()
    normal = peer.message('Actual worker TCP SQLite 中文')
    receipt, state = peer.packet(normal.packed)
    check('worker_no_proof_before_business_commit', state['pending'] == 1 and state['rows'] == 0 and not receipt.proved, state)
    state = peer.command('PUMP 1')
    check('worker_queue_forwards_actual_sqlite_commit', receipt.proved and state['rows'] == state['hashes'] == state['unread'] == 1 and
          not state['pending'] and [normal.hash.hex(), True] in state['dequeued'], state)
    for fault in ('message', 'unread', 'hash'):
        before = peer.command('STATUS')
        peer.command('FAULT ' + fault)
        receipt, _ = peer.packet(peer.message('Worker atomic ' + fault).packed)
        state = peer.command('PUMP 1')
        check('worker_sqlite_' + fault + '_rollback', not receipt.proved and state['pending'] == 1 and
              all(state[key] == before[key] for key in ('rows', 'hashes', 'unread')), state)
        peer.command('FAULT none')
        state = peer.command('PUMP 1')
        check('worker_sqlite_' + fault + '_deferred_recovery', receipt.proved and not state['pending'] and
              state['rows'] == before['rows'] + 1, state)
    receipt, _ = peer.packet(peer.message('Worker persistent proof retry').packed)
    peer.command('WIRE_FAIL 1')
    state = peer.command('PUMP 1')
    check('worker_already_persistent_failed_sender', not receipt.proved and state['pending'] == 1 and
          state['failed_proofs'] >= 1 and state['rows'] == state['hashes'], state)
    peer.command('WIRE_FAIL 0')
    state = peer.command('TICK 999')
    check('worker_proof_retry_interval', not receipt.proved and state['pending'] == 1, state)
    state = peer.command('TICK 1')
    check('worker_real_network_retry_after_persistence', receipt.proved and not state['pending'], state)
    peer.command('FAULT hash')
    resource_message = peer.message('Worker Resource waits for SQLite', padded=True)
    resource, before = peer.resource(resource_message.packed)
    state = peer.command('PUMP 1')
    check('worker_resource_store_failure_has_no_completion_proof', resource.status != RNS.Resource.COMPLETE and
          state['pending'] == 1 and state['rows'] == before['rows'], state)
    peer.command('FAULT none')
    state = peer.command('PUMP 1')
    check('worker_resource_completes_after_real_durable_queue_forward', resource.status == RNS.Resource.COMPLETE and
          not state['pending'] and [resource_message.hash.hex(), True] in state['dequeued'] and state['rows'] == before['rows'] + 1, state)
    expected_rows, expected_unread = state['rows'], state['unread']
    restart()
    peer = get_peer()
    receipt, _ = peer.packet(normal.packed)
    state = peer.command('PUMP 1')
    check('worker_cold_restart_duplicate_does_not_increment_unread', receipt.proved and state['rows'] == expected_rows and
          state['unread'] == expected_unread, state)
    pending = peer.message('Worker restart before commit').packed
    receipt, state = peer.packet(pending)
    check('worker_pre_restart_pending_has_no_proof', not receipt.proved and state['pending'] == 1 and state['rows'] == expected_rows, state)
    restart()
    peer = get_peer()
    receipt, _ = peer.packet(pending)
    state = peer.command('PUMP 1')
    check('worker_new_incarnation_retry_persists_once', receipt.proved and state['rows'] == expected_rows + 1, state)
    # These are deliberately UNKNOWN protocol tokens. They test the actual
    # worker queue's bounded metadata/control behavior, never 32 real deliveries.
    before = peer.command('STATUS')
    peer.command('GATE')
    peer.command('FILL 33')
    peer.command('UPGRADE')
    state = peer.command('RELEASE')
    added = state['dequeued'][len(before['dequeued']):]
    first = (b'\xe9' + (1).to_bytes(4, 'little') + bytes(27)).hex()
    refused = (b'\xe9' + (33).to_bytes(4, 'little') + bytes(27)).hex()
    check('worker_real_queue_32_slots_coalesces_and_refuses_33rd', len(added) == 33 and [first, True] in added and
          all(row[0] != refused for row in added) and state['rows'] == before['rows'], state)
    bounded = peer.message('Worker durable callback with full commit queue')
    receipt, before = peer.packet(bounded.packed)
    peer.command('GATE')
    peer.command('FILL 32')
    state = peer.command('PUMP 1')
    check('worker_full_queue_does_not_prove_before_consumer', state['blocked'] and not receipt.proved and
          state['rows'] == before['rows'] + 1 and state['hashes'] == before['hashes'] + 1, state)
    state = peer.command('RELEASE')
    check('worker_refused_durable_callback_is_not_falsely_forwarded', not receipt.proved and state['pending'] == 1 and
          all(row[0] != bounded.hash.hex() for row in state['dequeued']) and state['rows'] == before['rows'] + 1, state)
    expected_rows, expected_unread = state['rows'], state['unread']
    restart()
    peer = get_peer()
    receipt, _ = peer.packet(bounded.packed)
    state = peer.command('PUMP 1')
    check('worker_fresh_incarnation_reproves_after_queue_refusal_without_second_write', receipt.proved and
          state['rows'] == expected_rows and state['unread'] == expected_unread, state)
    before = state
    peer.command('GATE')
    peer.command('FILL 32')
    peer.command('RECONFIGURE')
    state = peer.command('RELEASE')
    check('worker_receive_reconfiguration_discards_queued_old_generation', len(state['dequeued']) == len(before['dequeued']) + 1 and
          state['rows'] == before['rows'], state)
    restart()
    peer = get_peer()
    receipt, _ = peer.packet(normal.packed)
    state = peer.command('PUMP 1')
    check('worker_fresh_context_reproves_persistent_identity', receipt.proved and state['rows'] == before['rows'] and
          state['unread'] == before['unread'], state)
    pending = peer.message('Worker receive configuration retires a durable callback')
    receipt, before = peer.packet(pending.packed)
    peer.command('GATE')
    state = peer.command('PUMP 1')
    check('worker_real_callback_is_durable_but_still_queued_before_reconfiguration', state['blocked'] and not receipt.proved and
          state['rows'] == before['rows'] + 1 and state['hashes'] == before['hashes'] + 1 and
          all(row[0] != pending.hash.hex() for row in state['dequeued']), state)
    peer.command('RECONFIGURE')
    state = peer.command('RELEASE')
    check('worker_real_old_receive_generation_callback_is_retired_without_proof', not receipt.proved and
          all(row[0] != pending.hash.hex() for row in state['dequeued']) and state['rows'] == before['rows'] + 1, state)
    expected_rows, expected_unread = state['rows'], state['unread']
    peer.command('WAIT_READY')
    # Keep the actual worker and store alive. Only the production connection
    # and Link are replaced after applyProtocolConfig cleared their owners.
    peer.establish()
    receipt, _ = peer.packet(pending.packed)
    state = peer.command('PUMP 1')
    check('worker_new_receive_generation_reproves_without_second_store_or_unread', receipt.proved and
          [pending.hash.hex(), True] in state['dequeued'] and state['rows'] == expected_rows and state['unread'] == expected_unread, state)
    check('worker_observed_commit_proofs_follow_sqlite', all(not row['proof_before_commit'] for row in peer.observations), state)


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--probe-local-file', required=True, type=Path)
    parser.add_argument('--generation-manifest', required=True, type=Path)
    parser.add_argument('--runtime-archive', required=True, type=Path)
    parser.add_argument('--runtime-manifest', required=True, type=Path)
    parser.add_argument('--state-directory', required=True, type=Path)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--worker', action='store_true', help='Run the opt-in actual worker/TCP target, not the borrowed-inbox target')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    assert not args.state_directory.exists() or not any(args.state_directory.iterdir()), 'Use a fresh caller-owned test state directory'
    args.state_directory.mkdir(parents=True, exist_ok=True)
    generation = json.loads(args.generation_manifest.read_text(encoding='utf-8-sig'))
    runtime_manifest = json.loads(args.runtime_manifest.read_text(encoding='utf-8-sig'))
    generation_hash, runtime_manifest_hash = sha(args.generation_manifest), sha(args.runtime_manifest)
    verified_artifacts, sanitized_translation_units = verify_runtime_handoff(runtime_manifest, root, args)
    source_hash_map(generation['source_sha256'], root)
    assert all(generation['source_sha256'][name] == runtime_manifest['source_sha256'][name]
               for name in generation['source_sha256'].keys() & runtime_manifest['source_sha256'].keys()), 'Fixture/runtime header snapshots disagree'
    inputs = {**runtime_manifest['source_sha256'], **generation['source_sha256']}
    before = {name: sha(root / name) for name in inputs}
    assert before == inputs, 'Fixture/runtime inputs changed since build handoff'
    pins = dict(line.split('==') for line in (root / 'tests/rns_lxmf_interop/requirements-reference.txt').read_text().splitlines() if line)
    versions = {name: importlib.metadata.version(name) for name in pins}
    assert versions == pins
    binary_hash, archive_hash = sha(args.probe_local_file), sha(args.runtime_archive)
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
    RNS.loglevel = RNS.LOG_ERROR
    RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
    RNS.Transport.STAMPS_ENFORCED = RNS.Transport.STAMP_DESTINATIONS = False
    RNS.Transport.LR_STAMPS_ENFORCED = RNS.Transport.STAMP_LRS = RNS.Transport.ALWAYS_STAMP_LRS = False
    clock = [1794441600.0]
    environment = types.SimpleNamespace(is_connected_to_shared_instance=False, is_blackholed=lambda _: False,
        get_first_hop_timeout=lambda _: 2, get_packet_rssi=lambda _: None, get_packet_snr=lambda _: None, get_packet_q=lambda _: None)
    cases, processes = [], []
    native = peer = None
    owner = [None]
    identity_checkpoint = [None]

    def check(name, condition, observed):
        if args.worker:
            condition = condition and not observed.get('proof_before_commit', 0)
        cases.append({'name': name, 'compatible': bool(condition), 'observed': observed})
        assert condition, (name, observed)

    def restart():
        nonlocal native, peer
        if native is not None:
            processes.append(native.close())
            native = None
        native = Native(command, native_path(args.state_directory, args.wsl_distribution), args.output.parent)
        identity = (native.public.hex(), native.destination.hex())
        if identity_checkpoint[0] is None:
            identity_checkpoint[0] = identity
        assert identity == identity_checkpoint[0], 'Native persisted identity changed across restart'
        peer = (WorkerPeer if args.worker else OfficialPeer)(native, author, source, clock)
        owner[0] = peer
        peer.establish()

    with ExitStack() as ports:
        ports.enter_context(patch.object(RNS.Transport, 'outbound', lambda packet: owner[0].outbound(packet)))
        for name in ('register_destination', 'register_link', 'activate_link', 'mark_path_responsive'):
            ports.enter_context(patch.object(RNS.Transport, name, lambda *arguments: None))
        ports.enter_context(patch.object(RNS.Transport, 'hops_to', lambda _: 1))
        ports.enter_context(patch.object(RNS.Transport, 'next_hop_interface_hw_mtu', lambda _: 500))
        ports.enter_context(patch.object(RNS.Reticulum, 'get_instance', return_value=environment))
        ports.enter_context(patch.object(RNS.Link, 'start_watchdog', lambda self: None))
        ports.enter_context(patch.object(RNS.Resource, 'watchdog_job', lambda self: None))
        ports.enter_context(patch('time.time', side_effect=lambda: clock[0]))
        author = RNS.Identity(create_keys=False)
        assert author.load_private_key(bytes(range(64)))
        source = RNS.Destination(author, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
        RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
        failure = None
        try:
            restart()
            if args.worker:
                worker_cases(check, lambda: peer, restart)
            else:
                normal = peer.message('Actual Linux/SQLite 中文 accepted message')
                receipt, state = peer.packet(normal.packed)
                check('no_proof_before_actual_business_pump', state['rows'] == 0 and state['pending'] == 1 and not receipt.proved, state)
                for mutation in ('hash', 'destination', 'identity'):
                    state = peer.command('WRONG_COMMIT ' + mutation)
                    check('wrong_full_commit_' + mutation, state['pending'] == 1 and state['rows'] == 0 and not receipt.proved, state)
                state = peer.command('PUMP 1')
                check('actual_sqlite_before_matching_packet_proof', state['rows'] == state['hashes'] == state['unread'] == 1 and receipt.proved and not state['pending'] and
                      state['last_hash'] == normal.hash.hex() and state['stored_text_hex'] == normal.content.hex(), state)
                for fault in ('message', 'unread', 'hash'):
                    before_state = peer.command('STATUS')
                    peer.command('FAULT ' + fault)
                    receipt, _ = peer.packet(peer.message('Actual atomic ' + fault + ' failure').packed)
                    state = peer.command('PUMP 1')
                    check('sqlite_' + fault + '_rollback_without_proof', all(state[key] == before_state[key] for key in ('rows', 'hashes', 'unread')) and not receipt.proved and state['pending'] == 1, state)
                    peer.command('FAULT none')
                    state = peer.command('PUMP 1')
                    check('sqlite_' + fault + '_deferred_recovery_without_new_frame', state['rows'] == before_state['rows'] + 1 and receipt.proved and not state['pending'], state)
                receipt, _ = peer.packet(peer.message('Persistent commit before failed actual sender').packed)
                peer.command('WIRE_FAIL 1')
                state = peer.command('PUMP 1')
                check('already_persistent_pending_after_sender_failure', state['rows'] == state['hashes'] and state['pending'] == 1 and state['failed_proofs'] >= 1 and not receipt.proved, state)
                peer.command('WIRE_FAIL 0')
                state = peer.command('TICK 999')
                check('proof_retry_respects_production_interval', state['pending'] == 1 and not receipt.proved, state)
                state = peer.command('TICK 1')
                check('pending_persistent_commit_reproves_without_second_write', not state['pending'] and receipt.proved and state['rows'] == state['hashes'], state)
                peer.command('FAULT hash')
                resource_message = peer.message('Resource requires actual SQLite commit', padded=True)
                resource, _ = peer.resource(resource_message.packed)
                state = peer.command('PUMP 1')
                check('supported_resource_store_failure_has_no_completion_proof', state['pending'] == 1 and resource.status != RNS.Resource.COMPLETE, state)
                peer.command('FAULT none')
                state = peer.command('PUMP 1')
                check('supported_resource_real_store_then_official_completion', not state['pending'] and resource.status == RNS.Resource.COMPLETE and
                      state['last_hash'] == resource_message.hash.hex() and state['stored_text_hex'] == resource_message.content.hex(), state)
                split = RNS.Resource(peer.message('Rejected split advertisement').packed, peer.link, advertise=False, auto_compress=False)
                advertisement = ResourceAdvertisement(split)
                advertisement.i, advertisement.l, advertisement.f = 1, 2, advertisement.f | 4
                encoded = advertisement.pack()
                assert ResourceAdvertisement.unpack(encoded).l == 2
                before_state = peer.command('STATUS')
                RNS.Packet(peer.link, encoded, context=RNS.Packet.RESOURCE_ADV).send()
                state = peer.flush()
                check('actual_linux_split_advertisement_rejected', state['rejected'] > before_state['rejected'] and state['rows'] == before_state['rows'] and state['queued'] == 0 and state['pending'] == 0, state)
                pending = peer.message('Restart before real business commit').packed
                receipt, state = peer.packet(pending)
                check('pre_restart_uncommitted_not_proved', not receipt.proved and state['pending'] == 1, state)
                expected_rows = state['rows']
                restart()
                receipt, _ = peer.packet(pending)
                state = peer.command('PUMP 1')
                check('restart_before_commit_replays_and_persists_once', receipt.proved and state['rows'] == expected_rows + 1, state)
                durable_resource_payload = peer.message('Restart after persistent resource commit', padded=True).packed
                resource, _ = peer.resource(durable_resource_payload)
                peer.command('WIRE_FAIL 1')
                state = peer.command('PUMP 1')
                check('resource_persisted_before_failed_proof_and_restart', state['pending'] == 1 and resource.status != RNS.Resource.COMPLETE and state['failed_proofs'] >= 1, state)
                expected_rows, expected_unread = state['rows'], state['unread']
                restart()
                resource, _ = peer.resource(durable_resource_payload)
                state = peer.command('PUMP 1')
                check('restart_after_persistent_resource_deduplicates_and_reproves', resource.status == RNS.Resource.COMPLETE and state['rows'] == expected_rows and state['unread'] == expected_unread, state)
                receipt, _ = peer.packet(durable_resource_payload)
                state = peer.command('PUMP 1')
                check('committed_duplicate_on_new_packet_has_no_second_unread', receipt.proved and state['rows'] == expected_rows and state['unread'] == expected_unread, state)
                receipts = []
                for index in range(33):
                    message = peer.message('Actual bounded protocol admission ' + str(index)).packed
                    receipt, state = peer.packet(message)
                    receipts.append((receipt, message))
                check('actual_protocol_pending_capacity_has_no_false_proof', state['pending'] == state['queued'] == 32 and not any(item[0].proved for item in receipts), state)
                state = peer.command('PUMP 8')
                check('bounded_business_pump_commits_32_accepted_entries', all(item[0].proved for item in receipts[:32]) and not receipts[32][0].proved and state['rows'] == expected_rows + 32, state)
                retry, _ = peer.packet(receipts[32][1])
                state = peer.command('PUMP 1')
                check('capacity_recovery_accepts_retransmission', retry.proved and state['rows'] == expected_rows + 33 and not state['pending'], state)
                peer.command('CLEAR_HISTORY')
                receipt, _ = peer.packet(normal.packed)
                state = peer.command('PUMP 1')
                check('durable_hash_tombstone_reproves_without_history_resurrection', receipt.proved and state['rows'] == state['unread'] == 0 and state['hashes'] > 0, state)
                check('all_observed_proofs_follow_persistent_identity', all(not state['proof_without_persistent_identity'] for state in peer.observations), state)
        except Exception as error:
            failure = repr(error)
            if hasattr(error, 'native_process_result'):
                processes.append(error.native_process_result)
        finally:
            if native is not None:
                processes.append(native.close())
                native = None
    report = {'source_revision': args.source_revision, 'source_manifest': generation, 'runtime_manifest': runtime_manifest,
        'input_before_sha256': before, 'source_stable': before == {name: sha(root / name) for name in before},
        'probe_sha256': binary_hash, 'binary_stable': binary_hash == sha(args.probe_local_file),
        'runtime_archive_sha256': archive_hash, 'runtime_archive_stable': archive_hash == sha(args.runtime_archive),
        'runtime_manifest_sha256': runtime_manifest_hash, 'generation_manifest_sha256': generation_hash,
        'manifests_stable': runtime_manifest_hash == sha(args.runtime_manifest) and generation_hash == sha(args.generation_manifest),
        'verified_build_artifacts_sha256': {str(path): digest for path, digest in verified_artifacts.items()},
        'build_artifacts_stable': all(sha(path) == digest for path, digest in verified_artifacts.items()),
        'sanitized_translation_units': sanitized_translation_units,
        'native_identity': identity_checkpoint[0], 'author_public_key': author.get_public_key().hex(), 'oracle': versions,
        'state_file_sha256': {path.relative_to(args.state_directory).as_posix(): sha(path) for path in args.state_directory.rglob('*') if path.is_file()},
        'invocation': [sys.executable, *sys.argv], 'processes': processes,
        'compatible': sum(case['compatible'] for case in cases), 'total': len(cases), 'failure': failure, 'cases': cases,
        'scope': ('Actual LinuxMeshWorker, loopback TCP/network/Links, actual ChatService/ledger/SQLite. Transparent commit/tick ABI wrappers observe real queue/counters; one commit latch pauses outside the production mutex. Unknown tokens measure bounded queue control only. No RF, physical power loss, positive split-resource or PN haves custody acceptance.' if args.worker else
                  'Actual Linux Ingress/Links/resource/identity and actual ChatService/ledger/SQLite. Bounded borrowed inbox, raw sender, time and official registration/watchdog/advertise scheduling are explicit ports. No LinuxMeshWorker commit queue/generation, socket, positive split-resource or PN haves custody acceptance.')}
    args.output.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({key: report[key] for key in ('compatible', 'total', 'failure', 'source_stable', 'binary_stable', 'runtime_archive_stable')}))
    clean = processes and all(process['native_exit'] == 0 and process['sanitizer_clean'] for process in processes)
    raise SystemExit(0 if cases and failure is None and clean and report['source_stable'] and report['binary_stable'] and report['runtime_archive_stable'] and report['manifests_stable'] and report['build_artifacts_stable'] and all(case['compatible'] for case in cases) else 1)


if __name__ == '__main__':
    run()
