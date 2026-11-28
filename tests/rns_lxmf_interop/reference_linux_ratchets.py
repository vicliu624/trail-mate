"""G02: real prepared-envelope worker selection and official ratchet decryption."""
import argparse
import hashlib
import importlib.metadata
import json
import os
import re
from pathlib import Path
import shlex
import subprocess
import tempfile
import types
from unittest.mock import patch

import LXMF
import RNS
from RNS.vendor import umsgpack


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def local_path(path):
    value = str(path)
    if os.name == 'nt' and value.startswith('/mnt/') and len(value) > 7 and value[6] == '/':
        return Path(value[5].upper() + ':' + value[6:])
    return Path(value)


def linux_path(path):
    value = str(Path(path).resolve()).replace('\\', '/')
    return '/mnt/' + value[0].lower() + value[2:] if len(value) > 1 and value[1] == ':' else value


COMPILE_TARGETS = {'linux_ratchets', 'linux_ratchet_runtime', 'trailmate_linux_bzip2',
                   'trailmate_linux_bluez', 'trailmate_linux_gnss_source', 'tmap'}
ARCHIVES = {target: 'lib' + target + '.a' for target in COMPILE_TARGETS if target != 'linux_ratchets'}


def target_directory(item, output, target):
    prefix = output.replace('\\', '/').split(f'CMakeFiles/{target}.dir/', 1)[0]
    path = local_path(prefix) if prefix else local_path(item['directory'])
    if prefix and not path.is_absolute():
        path = local_path(item['directory']) / path
    return path.resolve()


def compile_inputs(build):
    catalog = next((parent / 'compile_commands.json' for parent in (build, *build.parents)
                    if (parent / 'compile_commands.json').is_file()), None)
    if catalog is None:
        raise RuntimeError('No compile_commands.json above the probe build directory; reconfigure linux_ratchets first')
    candidates = []
    link_map = None
    for item in json.loads(catalog.read_text(encoding='utf-8')):
        command = item.get('arguments') or shlex.split(item['command'])
        output = command[command.index('-o') + 1]
        target = re.search(r'CMakeFiles/([^/]+)\.dir/', output.replace('\\', '/'))
        if target and target[1] in COMPILE_TARGETS:
            candidates.append((target[1], item, command, output))
            if target[1] == 'linux_ratchets':
                link_map = target_directory(item, output, target[1]) / 'linux_ratchets.map'
    assert link_map is not None, 'Probe compile command is missing'
    if not link_map.is_file():
        raise RuntimeError('Build linux_ratchets first to produce its actual GNU link map: ' + str(link_map))
    members = {}
    for archive, member in re.findall(r'([^\s()]+\.a)\(([^()\r\n]+)\)', link_map.read_text(encoding='utf-8')):
        members.setdefault(Path(archive).name, set()).add(Path(member).name)
    selected = [(item, command, output) for target, item, command, output in candidates
                if target == 'linux_ratchets' or Path(output).name in members.get(ARCHIVES[target], set())]
    assert any('CMakeFiles/linux_ratchet_runtime.dir/' in output for _, _, output in selected), 'No linked runtime objects found'
    return catalog, selected


def source_manifest(root, build):
    raw_names = set()
    _, commands = compile_inputs(build)
    for item, _, output in commands:
        raw_names.add(item['file'])
        object_path = local_path(output)
        if not object_path.is_absolute():
            object_path = local_path(item['directory']) / object_path
        dependency_file = Path(str(object_path) + '.d')
        if not dependency_file.is_file():
            raise RuntimeError('Exact header audit requires the compiled Makefiles depfile: ' + str(dependency_file))
        data = dependency_file.read_text(encoding='utf-8').replace('\\\n', ' ')
        raw_names.update(shlex.split(data.split(':', 1)[1]))
    raw_names.update(str(path) for path in Path(__file__).parent.joinpath('linux_ratchets').glob('*'))
    raw_names.update((str(Path(__file__)), str(root / 'platform/linux/common/include/chat/linux_reticulum_ratchet.h')))
    # Resolve each distinct dependency once per snapshot. Repeated system and
    # shared headers otherwise trigger tens of thousands of Windows FS calls.
    paths = {local_path(name).resolve() for name in raw_names}
    result = {}
    for path in sorted(paths):
        if path.is_file() and path.is_relative_to(root):
            result[path.relative_to(root).as_posix()] = sha(path)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True, help='Native executable path; local Windows paths are also mapped for WSL')
    parser.add_argument('--probe-local-file', type=Path, help='Local executable for hashing when --probe is a WSL-native path')
    parser.add_argument('--source-revision')
    parser.add_argument('--build-dir', type=Path, help='Defaults to the local executable parent; root compile catalogue is found upwards')
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--scratch', type=Path, help='Defaults to a dedicated temporary subdirectory beside the report')
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--rebuild', action='store_true', help='Run a final incremental acceptance build and require stable source inputs')
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    probe_file = (args.probe_local_file or local_path(args.probe)).resolve()
    probe_command = args.probe if args.probe.startswith('/') else linux_path(probe_file)
    args.scratch = args.scratch or args.output.parent / 'linux-ratchets-runtime'
    root = Path(__file__).resolve().parents[2]
    build = (args.build_dir or probe_file.parent).resolve()
    before = source_manifest(root, build)
    args.output.with_suffix('.sources-before.json').write_text(json.dumps(before, indent=2), encoding='utf-8')
    build_record = None
    if args.rebuild:
        build_command = ['cmake', '--build', linux_path(build), '--target', 'linux_ratchets_acceptance', '--parallel', '6']
        if args.wsl_distribution:
            build_command = ['wsl', '-d', args.wsl_distribution, '--exec'] + build_command
        with args.output.with_suffix('.rebuild.log').open('wb') as log:
            completed = subprocess.run(build_command, stdout=log, stderr=subprocess.STDOUT)
        after_build = source_manifest(root, build)
        args.output.with_suffix('.sources-built.json').write_text(json.dumps(after_build, indent=2), encoding='utf-8')
        build_record = {'command': build_command, 'exit_code': completed.returncode,
                        'source_inputs_stable': before == after_build,
                        'changed_inputs': sorted(name for name in before.keys() | after_build.keys()
                                                 if before.get(name) != after_build.get(name))}
        args.output.with_suffix('.rebuild.json').write_text(json.dumps(build_record, indent=2), encoding='utf-8')
        assert completed.returncode == 0 and before == after_build, build_record
    binary_before = sha(probe_file)
    _, commands_before = compile_inputs(build)
    main_item, _, main_output = next(item for item in commands_before if 'CMakeFiles/linux_ratchets.dir/' in item[2])
    link_map = target_directory(main_item, main_output, 'linux_ratchets') / 'linux_ratchets.map'
    map_before = sha(link_map)
    abi_header = link_map.parent / 'encoder_symbol.h'
    abi_object = link_map.parent / 'encoder_symbol.o'
    abi_before = {path.name: sha(path) for path in (abi_header, abi_object)}
    abi_symbols = dict(re.findall(r'^#define (ENCODER_SYMBOL|PREPARED_ENCODER_SYMBOL) "([^"]+)"$',
                                 abi_header.read_text(encoding='utf-8'), re.MULTILINE))
    assert set(abi_symbols) == {'ENCODER_SYMBOL', 'PREPARED_ENCODER_SYMBOL'}, abi_symbols
    RNS.loglevel = RNS.LOG_ERROR
    RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
    RNS.Transport.STAMP_DESTINATIONS = False
    RNS.Transport.STAMPS_ENFORCED = False
    assert importlib.metadata.version('rns') == '1.6.0'
    assert importlib.metadata.version('lxmf') == '1.3.0'
    assert RNS.Identity.RATCHET_EXPIRY == 30 * 24 * 60 * 60
    cases, processes = [], []
    args.scratch.mkdir(parents=True, exist_ok=True)

    def command(runtime):
        result = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
                  'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', probe_command, linux_path(runtime)]
        return ['wsl', '-d', args.wsl_distribution, '--exec'] + result if args.wsl_distribution else result

    class Probe:
        def __init__(self, runtime):
            self.errors = tempfile.TemporaryFile()
            self.transcript = []
            self.command = command(runtime)
            self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            stderr=self.errors, text=True, encoding='utf-8')
            self.ready = self.process.stdout.readline().split()
            if len(self.ready) != 3 or self.ready[0] != 'READY':
                self.close()
                raise AssertionError(('Unexpected probe startup', self.ready))
            self.public, self.destination = map(bytes.fromhex, self.ready[1:])
            RNS.Identity.remember(bytes(32), self.destination, self.public)

        def request(self, operation, now, value):
            self.process.stdin.write(f'{operation} {now} {value.hex()}\n')
            self.process.stdin.flush()
            answer = self.process.stdout.readline().split()
            self.transcript.append({'operation': operation, 'now_s': now,
                                    'input_sha256': hashlib.sha256(value).hexdigest(), 'answer': answer})
            assert answer and answer[0] == operation, (operation, answer, self.process.poll())
            return answer

        def close(self):
            try:
                self.process.stdin.close()
            except BrokenPipeError:
                pass
            self.process.wait()
            self.errors.seek(0)
            raw_stderr = self.errors.read()
            stderr = raw_stderr.decode('utf-8', errors='replace')
            self.errors.close()
            raw_path = args.output.with_suffix(f'.process-{len(processes) + 1}.stderr.bin')
            raw_path.write_bytes(raw_stderr)
            record = {'command': self.command, 'exit_code': self.process.returncode, 'stderr': stderr,
                      'stderr_raw_path': str(raw_path), 'stderr_raw_bytes': len(raw_stderr),
                      'stderr_raw_sha256': hashlib.sha256(raw_stderr).hexdigest()}
            processes.append(record)
            args.output.with_suffix(f'.process-{len(processes)}.stderr.log').write_text(stderr, encoding='utf-8')
            args.output.with_suffix(f'.process-{len(processes)}.transcript.json').write_text(
                json.dumps(self.transcript, indent=2), encoding='utf-8')
            assert self.process.returncode == 0, record
            assert 'ERROR: AddressSanitizer' not in stderr and 'runtime error:' not in stderr, record

    def identity(seed):
        result = RNS.Identity(create_keys=False)
        assert result.load_private_key(bytes((seed + i) % 256 for i in range(64)))
        return result

    def destination(peer):
        with patch.object(RNS.Transport, 'register_destination', lambda value: None):
            return RNS.Destination(peer, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')

    counter = 0

    def announce(peer, ratchet, now):
        nonlocal counter
        counter += 1
        target = destination(peer)
        app_data = umsgpack.packb([b'Official G02 peer', None])
        # Legal signed adversarial ratchets use the exact official packet and
        # identity-signing APIs. Positive cases below use Destination.announce.
        random_hash = counter.to_bytes(5, 'big') + now.to_bytes(5, 'big')
        signed = target.hash + peer.get_public_key() + target.name_hash + random_hash + (ratchet or b'') + app_data
        payload = signed[16:-len(app_data)] + peer.sign(signed) + app_data
        packet = RNS.Packet(target, payload, RNS.Packet.ANNOUNCE,
                            context_flag=RNS.Packet.FLAG_SET if ratchet is not None else RNS.Packet.FLAG_UNSET)
        packet.pack()
        assert RNS.Identity.validate_announce(packet, only_validate_signature=True)
        return packet.raw

    def ingest(probe, peer, wire, now, accepted=True, key=None, seen=None, found=True):
        answer = probe.request('INGEST', now, wire)
        assert len(answer) == 10, answer
        assert (answer[1] == '1') == accepted and (answer[2] == '1') == found, answer
        assert (answer[6] == '1') == (accepted or found), answer
        if found:
            assert (answer[3] == '1') == (key is not None), answer
            assert answer[5] == (key or bytes(32)).hex(), answer
            assert int(answer[4]) == (now if seen is None and key is not None else seen or 0), answer
            # Policy is learned from the same actual verified signed delivery
            # announce. Never make an Unknown observation permissive in the test.
            assert answer[7:9] == ['1', '0'], answer  # AdvertisedNone, not CostQ8 zero.
            assert int(answer[9]) == (now if accepted else seen), answer
        return answer

    def send(probe, peer, now, name, key=None, ratchets=(), encrypts=True, reaches_encoder=True, operation='SEND'):
        target = destination(peer)
        answer = probe.request(operation, now, target.hash)
        assert len(answer) == 12 and answer[1] == '1', answer
        assert int(answer[2]) == int(reaches_encoder) and (answer[3] == '1') == encrypts, answer
        assert answer[5] == (key.hex() if key is not None else '-'), answer
        assert answer[9:11] == ['0', str(int(reaches_encoder))], answer
        result = {'name': name, 'worker_calls_encoder': int(answer[2]), 'encoded': encrypts,
                  'worker_failed': answer[4] == '1', 'selected_ratchet': answer[5],
                  'worker_calls_legacy_text': int(answer[9]), 'worker_calls_prepared_envelope': int(answer[10])}
        if reaches_encoder:
            prepared = bytes.fromhex(answer[11])
            assert prepared[:16] == target.hash and prepared[16:32] == probe.destination, name
            assert len(umsgpack.unpackb(prepared[96:])) == 4, name  # Verified AdvertisedNone.
            result['prepared_envelope'] = prepared.hex()
        else:
            assert answer[11] == '-', answer
        if encrypts:
            blob = bytes.fromhex(answer[6])
            assert blob[:16] == target.hash
            enforced = peer.decrypt(blob[16:], ratchets=list(ratchets), enforce_ratchets=True)
            base = peer.decrypt(blob[16:])
            assert (enforced is not None) == (key is not None), name
            assert (base is not None) == (key is None), name
            plaintext = enforced if key is not None else base
            assert prepared == blob[:16] + plaintext, name
            message = LXMF.LXMessage.unpack_from_bytes(blob[:16] + plaintext)
            assert message.signature_validated and message.content_as_string() == 'G02 worker propagated text'
            assert message.hash.hex() == answer[7] and RNS.Identity.full_hash(blob).hex() == answer[8]
            result.update(signature_valid=True, ratchet_enforced_decrypts=enforced is not None,
                          base_key_decrypts=base is not None, blob=blob.hex(), message_hash=answer[7], transient_id=answer[8],
                          prepared_matches_recipient_plaintext=True, verified_delivery_cost='AdvertisedNone')
        else:
            assert answer[6:9] == ['-', '-', '-'], answer
        cases.append(result)
        return result

    with tempfile.TemporaryDirectory(prefix='linux-ratchets-', dir=args.scratch) as runtime_name, \
            tempfile.TemporaryDirectory(prefix='official-ratchets-', dir=args.scratch) as oracle_name:
        runtime = Path(runtime_name)
        peer = identity(64)
        target = destination(peer)
        assert target.enable_ratchets(str(Path(oracle_name) / 'ratchets')) and target.enforce_ratchets()
        first_time = 1794441600
        with patch('time.time', return_value=float(first_time)):
            first_packet = target.announce(app_data=umsgpack.packb([b'Official G02 ratchet', None]), send=False)
            first_packet.pack()
        assert RNS.Identity.validate_announce(first_packet, only_validate_signature=True)
        first_private = target.ratchets[0]
        first_public = RNS.Identity._ratchet_public_bytes(first_private)
        probe = Probe(runtime)
        try:
            ingest(probe, peer, first_packet.raw, first_time, key=first_public)
            current = send(probe, peer, first_time + 1, 'current_verified_ratchet', key=first_public, ratchets=[first_private])
            assert target.decrypt(bytes.fromhex(current['blob'])[16:]) is not None
            second_time = first_time + target.ratchet_interval + 1
            with patch('time.time', return_value=float(second_time)):
                second_packet = target.announce(app_data=umsgpack.packb([b'Official rotated ratchet', None]), send=False)
                second_packet.pack()
            second_private = target.ratchets[0]
            second_public = RNS.Identity._ratchet_public_bytes(second_private)
            assert second_public != first_public
            ingest(probe, peer, second_packet.raw, second_time, key=second_public)
            rotated = send(probe, peer, second_time + 1, 'rotated_verified_ratchet', key=second_public, ratchets=[second_private])
            assert target.decrypt(bytes.fromhex(rotated['blob'])[16:]) is not None
            assert peer.decrypt(bytes.fromhex(rotated['blob'])[16:], ratchets=[first_private], enforce_ratchets=True) is None
            ingest(probe, peer, announce(peer, bytes(32), second_time + 1), second_time + 1,
                   accepted=False, key=second_public, seen=second_time)
            send(probe, peer, second_time + 2, 'invalid_zero_preserves_previous_valid_state', key=second_public, ratchets=[second_private])
            forged = bytearray(announce(peer, first_public, second_time + 2))
            forged[-1] ^= 1
            ingest(probe, peer, bytes(forged), second_time + 2, accepted=False, key=second_public, seen=second_time)
            send(probe, peer, second_time + 2, 'forged_rotation_preserves_previous_valid_state', key=second_public, ratchets=[second_private])
            send(probe, peer, second_time + RNS.Identity.RATCHET_EXPIRY - 1, 'expiry_last_second', key=second_public, ratchets=[second_private])
            send(probe, peer, second_time + RNS.Identity.RATCHET_EXPIRY, 'expiry_boundary_explicit_base', ratchets=[second_private])
            send(probe, peer, 0, 'no_utc_fails_closed', encrypts=False, reaches_encoder=False)
            send(probe, peer, second_time - 1, 'future_seen_fails_closed', encrypts=False, reaches_encoder=False)
            # Low order u=1 is a valid-length, nonzero, signed current ratchet.
            low = b'\x01' + bytes(31)
            invalid_peer = identity(96)
            ingest(probe, invalid_peer, announce(invalid_peer, low, second_time), second_time, key=low)
            send(probe, invalid_peer, second_time + 1, 'low_order_current_never_base_retry', key=low, encrypts=False)
            zero_peer = identity(128)
            ingest(probe, zero_peer, announce(zero_peer, bytes(32), second_time), second_time, accepted=False, found=False)
            send(probe, zero_peer, second_time + 1, 'invalid_zero_unknown_peer_never_base_fallback',
                 encrypts=False, reaches_encoder=False, operation='SEND_MISSING')
            # A non-ratchet peer is admitted only by its own valid no-ratchet announce.
            bare_peer = identity(160)
            ingest(probe, bare_peer, announce(bare_peer, None, second_time), second_time)
            send(probe, bare_peer, second_time + 1, 'no_ratchet_explicit_base')
            unknown_peer = identity(192)
            unknown_private = RNS.Identity._generate_ratchet()
            unknown_public = RNS.Identity._ratchet_public_bytes(unknown_private)
            ingest(probe, unknown_peer, announce(unknown_peer, unknown_public, second_time), 0, key=unknown_public)
            send(probe, unknown_peer, second_time + 1, 'receipt_without_utc_fails_closed', encrypts=False, reaches_encoder=False)
            legacy = probe.request('LEGACY', first_time, peer.get_public_key())
            assert len(legacy) == 6 and legacy[1] == '1' and legacy[4] == '1', legacy
            blob = bytes.fromhex(legacy[2])
            assert peer.decrypt(blob[16:]) is not None
            assert peer.decrypt(blob[16:], ratchets=[first_private, second_private], enforce_ratchets=True) is None
            assert target.decrypt(blob[16:]) is None
            message = LXMF.LXMessage.unpack_from_bytes(blob[:16] + peer.decrypt(blob[16:]))
            assert message.signature_validated and message.hash.hex() == legacy[3]
            cases.append({'name': 'legacy_public64_reverse_control', 'base_key_decrypts': True,
                          'ratchet_enforced_decrypts': False, 'signature_valid': True,
                          'legacy_text_abi_calls': int(legacy[4]), 'prepared_helper_observed_calls': int(legacy[5])})
            zero = probe.request('ZERO', first_time, peer.get_public_key())
            assert (len(zero) == 6 and zero[1] == '0' and zero[2] == '-'
                    and zero[3] == bytes(32).hex() and zero[4] == '1'), zero
            cases.append({'name': 'explicit_current_zero_encoder_rejected', 'encoded': False,
                          'legacy_text_abi_calls': int(zero[4]), 'prepared_helper_observed_calls': int(zero[5])})
        finally:
            probe.close()
        # A second OS process discards the hot registry and directory owner.
        # Its worker must choose the ratchet from the actual durable peer blob.
        cold = Probe(runtime)
        try:
            assert cold.public == probe.public and cold.destination == probe.destination
            record = cold.request('RECALL', second_time + 2, target.hash)
            assert record[2:6] == ['1', '1', str(second_time), second_public.hex()], record
            assert record[7:10] == ['1', '0', str(second_time)], record
            send(cold, peer, second_time + 2, 'cold_process_recall_current_ratchet', key=second_public, ratchets=[second_private])
            send(cold, peer, second_time + RNS.Identity.RATCHET_EXPIRY, 'cold_process_expired_explicit_base', ratchets=[second_private])
            send(cold, peer, 0, 'cold_process_no_utc_fails_closed', encrypts=False, reaches_encoder=False)
            send(cold, unknown_peer, second_time + 2, 'cold_process_unknown_receipt_fails_closed', encrypts=False, reaches_encoder=False)
            invalid = cold.request('RECALL', second_time + 2, destination(invalid_peer).hash)
            assert invalid[2:6] == ['1', '1', str(second_time), low.hex()], invalid
            send(cold, invalid_peer, second_time + 2, 'cold_process_low_order_never_base_retry', key=low, encrypts=False)
            rejected = cold.request('RECALL', second_time + 2, destination(zero_peer).hash)
            assert rejected[2] == '0', rejected
            send(cold, zero_peer, second_time + 2, 'cold_process_rejected_zero_never_base_fallback',
                 encrypts=False, reaches_encoder=False, operation='SEND_MISSING')
        finally:
            cold.close()
    assert len(cases) == 20, len(cases)
    after = source_manifest(root, build)
    args.output.with_suffix('.sources-after.json').write_text(json.dumps(after, indent=2), encoding='utf-8')
    assert (before == after and binary_before == sha(probe_file) and map_before == sha(link_map)
            and abi_before == {path.name: sha(path) for path in (abi_header, abi_object)}), \
        'Source, executable, ABI metadata or link map changed during oracle execution'
    catalog, compile_closure = compile_inputs(build)
    for item, command, _ in compile_closure:
        assert '-fno-sanitize=undefined' not in command, ('Unexpected sanitizer exception', item['file'], command)
    report = {'requirement': 'G02',
              'source_revision': args.source_revision or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'Actual LinuxMeshWorker normal send API, propagation-first selection, LinuxDeliveryPostage prepared envelope and LinuxReticulumUpload::startPrepared -> encodePropagatedEnvelope through an ABI forwarding observer. The legacy encodePropagatedText ABI remains separately observed for reverse controls. Official recipient decryption must reproduce the exact prepared envelope and canonical first-four message hash. Real LinuxReticulumIngress verified announce projection and production Linux directory flush/file codec, independent MeshPeerDirectoryCore reopen, and second-process cold recall. Software radio supplies readiness only; no physical RF, PN socket/resource upload/postage, recipient inbox admission or F06 platform clock-quality claim.',
              'delivery_cost_policy': 'Actual verified signed delivery app data advertises None, with its receipt timestamp retained in the hot directory and cold codec. AdvertisedNone produces the original array4. This ratchet matrix never substitutes Unknown or a synthetic permissive policy.',
              'freshness_policy': 'Local verified receipt time; RNS 30-day expiry. Missing or expired ratchet explicitly permits base-key compatibility. Known ratchet with no UTC, zero receipt or future receipt fails closed, including cold recall. Fresh invalid X25519 fails with no base-key retry. Invalid all-zero announce is rejected before path/projection mutation; prior valid state is preserved, not replaced by a negative key.',
              'passed_cases': len(cases), 'cases': cases, 'processes': processes,
              'final_incremental_build': build_record,
              'source_sha256': before, 'binary_sha256': binary_before,
              'compile_commands_scope': sorted({re.search(r'CMakeFiles/([^/]+)\.dir/', output)[1] for _, _, output in compile_closure}),
              'link_map_sha256': map_before,
              'encoder_abi_symbols': abi_symbols, 'encoder_abi_metadata_sha256': abi_before,
              'compile_closure_commands_sha256': hashlib.sha256(json.dumps(compile_closure, sort_keys=True).encode()).hexdigest(),
              'cmake_cache_sha256': sha(catalog.parent / 'CMakeCache.txt'),
              'sanitizer_scope': {'runtime_c_cpp_and_probe': 'ASan + UBSan; halt on error; no per-source UBSan exception',
                                  'tracking': 'https://github.com/vicliu624/trail-mate/issues/134',
                                  'linked_helper_libraries': 'Use their own CMake flags; no whole-process UBSan-clean claim'},
              'oracle_source_sha256': {name: sha(path) for name, path in (
                  ('RNS/Identity.py', Path(RNS.__file__).with_name('Identity.py')),
                  ('RNS/Destination.py', Path(RNS.__file__).with_name('Destination.py')),
                  ('LXMF/LXMessage.py', Path(LXMF.__file__).with_name('LXMessage.py')))},
              'source_and_binary_stable': True}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({key: value for key, value in report.items() if key not in ('cases', 'processes', 'source_sha256')}, indent=2))


if __name__ == '__main__':
    main()
