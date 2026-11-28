"""Additional F11 ordinary-text corpus using the unchanged actual-worker probe.

Run only after the frozen incoming worker matrix succeeds on the same eligible
runtime. This producer never builds a target or modifies the frozen driver.
"""
import argparse
from contextlib import ExitStack, closing
import hashlib
import importlib.metadata
import importlib.util
import json
import os
from pathlib import Path
import sqlite3
import sys
import types
from unittest.mock import patch

import LXMF
import RNS


def decode_optional_value(value):
    if isinstance(value, dict):
        if set(value) == {'$hex'}:
            return bytes.fromhex(value['$hex'])
        if set(value) == {'$repeat_utf8'}:
            text, count = value['$repeat_utf8']
            assert isinstance(text, str) and type(count) is int and 0 < count <= 200
            return (text * count).encode('utf-8')
        return {key: decode_optional_value(item) for key, item in value.items()}
    if isinstance(value, list):
        return [decode_optional_value(item) for item in value]
    assert value is None or type(value) in (str, int, float, bool)
    return value


def load_optional_corpus(path):
    corpus = json.loads(path.read_text(encoding='utf-8'))
    assert corpus['schema'] == 1 and corpus['clock_epoch'] == 1794441600
    assert len(corpus['cases']) == 4
    assert len({case['name'] for case in corpus['cases']}) == 4
    assert [case['transport'] for case in corpus['cases']] == ['packet'] * 3 + ['resource']
    for case in corpus['cases']:
        assert case['title'] and case['content'] and case['title'] != case['content']
        fields = {key: decode_optional_value(value) for key, value in case['fields']}
        assert len(fields) == len(case['fields']) and fields
        assert not {LXMF.FIELD_CUSTOM_TYPE, LXMF.FIELD_CUSTOM_DATA, LXMF.FIELD_CUSTOM_META} & fields.keys()
        assert all(type(key) is int and 0 <= key <= 0x80 for key in fields)
        if LXMF.FIELD_TICKET in fields:
            expiry, ticket = fields[LXMF.FIELD_TICKET]
            assert expiry > corpus['clock_epoch'] and len(ticket) == LXMF.LXMessage.TICKET_LENGTH == 16
        case['decoded_fields'] = fields
    assert len(corpus['cases'][-1]['decoded_fields'][LXMF.FIELD_REPLY_QUOTE]) == 1200
    assert (LXMF.FIELD_TELEMETRY, LXMF.FIELD_TICKET, LXMF.FIELD_THREAD, LXMF.FIELD_REPLY_QUOTE) == (2, 12, 8, 49)
    assert 0x70 not in {getattr(LXMF, name) for name in dir(LXMF) if name.startswith('FIELD_')}
    return corpus


def verify_optional_baseline(base, args, runtime, generation, verified, sanitized):
    assert base.sha(args.baseline_receipt) == args.baseline_sha256, 'Original worker receipt hash mismatch'
    receipt = json.loads(args.baseline_receipt.read_text(encoding='utf-8'))
    assert receipt['failure'] is None and receipt['total'] > 0
    assert receipt['compatible'] == receipt['total'] == len(receipt['cases'])
    assert all(case['compatible'] is True for case in receipt['cases'])
    names = {case['name'] for case in receipt['cases']}
    assert {'worker_no_proof_before_business_commit', 'worker_queue_forwards_actual_sqlite_commit',
            'worker_cold_restart_duplicate_does_not_increment_unread',
            'worker_observed_commit_proofs_follow_sqlite'} <= names, 'Not the original actual-worker matrix'
    assert '--worker' in receipt['invocation']
    assert receipt['source_revision'] == args.source_revision
    assert receipt['source_manifest'] == generation and receipt['runtime_manifest'] == runtime
    assert receipt['runtime_manifest_sha256'] == base.sha(args.runtime_manifest)
    assert receipt['generation_manifest_sha256'] == base.sha(args.generation_manifest)
    assert receipt['probe_sha256'] == base.sha(args.probe_local_file)
    assert receipt['runtime_archive_sha256'] == base.sha(args.runtime_archive)
    assert receipt['sanitized_translation_units'] == sanitized
    assert receipt['verified_build_artifacts_sha256'] == {str(path): digest for path, digest in verified.items()}
    for field in ('source_stable', 'binary_stable', 'runtime_archive_stable', 'manifests_stable', 'build_artifacts_stable'):
        assert receipt[field] is True, 'Original worker receipt was not stable: ' + field
    assert receipt['processes'] and all(process['native_exit'] == 0 and process['sanitizer_clean'] is True
                                       for process in receipt['processes'])
    return receipt


def verify_optional_inputs(args, extra_paths):
    root = args.frozen_root.resolve()
    generation = json.loads(args.generation_manifest.read_text(encoding='utf-8-sig'))
    runtime = json.loads(args.runtime_manifest.read_text(encoding='utf-8-sig'))
    driver_name = 'tests/rns_lxmf_interop/reference_linux_incoming_durability.py'
    driver_path = root / driver_name
    digest = hashlib.sha256(driver_path.read_bytes()).hexdigest()
    assert generation['source_sha256'][driver_name] == digest, 'Frozen driver is not generation-bound'
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('frozen_incoming_optional_base', driver_path)
    base = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(base)
    verified, sanitized = base.verify_runtime_handoff(runtime, root, args)
    base.source_hash_map(generation['source_sha256'], root)
    overlaps = runtime['source_sha256'].keys() & generation['source_sha256'].keys()
    assert all(runtime['source_sha256'][name] == generation['source_sha256'][name] for name in overlaps)
    inputs = {**runtime['source_sha256'], **generation['source_sha256']}
    assert inputs == {name: base.sha(root / name) for name in inputs}, 'Runtime or fixture source changed'
    baseline = verify_optional_baseline(base, args, runtime, generation, verified, sanitized)
    assert baseline['input_before_sha256'] == inputs
    paths = {root / name: digest for name, digest in inputs.items()}
    paths.update(verified)
    for path in [args.runtime_manifest, args.generation_manifest, args.baseline_receipt, *extra_paths]:
        paths[path.resolve()] = base.sha(path)
    assert all(base.sha(path) == digest for path, digest in paths.items())
    return base, root, runtime, generation, verified, sanitized, baseline, paths


def optional_peer_ports(ports, owner, clock):
    # Same declared environment boundaries as the frozen driver. No protocol,
    # crypto, Resource, proof, worker or storage implementation is replaced.
    RNS.loglevel = RNS.LOG_ERROR
    RNS.Transport.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
    RNS.Transport.STAMPS_ENFORCED = RNS.Transport.STAMP_DESTINATIONS = False
    RNS.Transport.LR_STAMPS_ENFORCED = RNS.Transport.STAMP_LRS = RNS.Transport.ALWAYS_STAMP_LRS = False
    environment = types.SimpleNamespace(is_connected_to_shared_instance=False, is_blackholed=lambda _: False,
        get_first_hop_timeout=lambda _: 2, get_packet_rssi=lambda _: None, get_packet_snr=lambda _: None,
        get_packet_q=lambda _: None)
    ports.enter_context(patch.object(RNS.Transport, 'outbound', lambda packet: owner[0].outbound(packet)))
    for name in ('register_destination', 'register_link', 'activate_link', 'mark_path_responsive'):
        ports.enter_context(patch.object(RNS.Transport, name, lambda *arguments: None))
    ports.enter_context(patch.object(RNS.Transport, 'hops_to', lambda _: 1))
    ports.enter_context(patch.object(RNS.Transport, 'next_hop_interface_hw_mtu', lambda _: 500))
    ports.enter_context(patch.object(RNS.Reticulum, 'get_instance', return_value=environment))
    ports.enter_context(patch.object(RNS.Link, 'start_watchdog', lambda self: None))
    ports.enter_context(patch.object(RNS.Resource, 'watchdog_job', lambda self: None))
    ports.enter_context(patch('time.time', side_effect=lambda: clock[0]))


def optional_wire_message(peer, case):
    message = LXMF.LXMessage(peer.target, peer.source, case['content'], title=case['title'],
                             fields=case['decoded_fields'], desired_method=LXMF.LXMessage.DIRECT)
    message.pack()
    unpacked = LXMF.LXMessage.unpack_from_bytes(message.packed)
    assert unpacked.signature_validated and unpacked.hash == message.hash and len(message.hash) == 32
    assert unpacked.source_hash == peer.source.hash and unpacked.destination_hash == peer.target.hash
    assert unpacked.title == case['title'].encode('utf-8') and unpacked.content == case['content'].encode('utf-8')
    assert unpacked.fields == case['decoded_fields']
    assert len(message.payload) == 4  # This corpus has no stamp outside the signature/hash domain.
    hashed_part = message.packed[:32] + message.packed[96:]
    assert RNS.Identity.full_hash(hashed_part) == message.hash
    assert peer.author.validate(message.signature, hashed_part + message.hash)
    if case['transport'] == 'packet':
        assert len(message.packed) <= RNS.Link.MDU
    else:
        assert len(message.packed) > RNS.Link.MDU
    return message


def inspect_optional_database(directory):
    path = directory.resolve() / 'trailmate.sqlite3'
    assert path.is_file(), 'Actual worker database is missing'
    with closing(sqlite3.connect(path.as_uri() + '?mode=ro', uri=True)) as connection:
        connection.row_factory = sqlite3.Row
        rows = [dict(row) for row in connection.execute('SELECT * FROM chat_messages ORDER BY sequence')]
        hash_rows = [dict(row) for row in connection.execute(
            'SELECT * FROM chat_reticulum_received_hashes ORDER BY lxmf_hash')]
        unread_rows = [dict(row) for row in connection.execute(
            'SELECT * FROM chat_unread ORDER BY protocol,channel,peer,reticulum_destination_key')]
        hashes = [row['lxmf_hash'].hex() for row in hash_rows]
        unread = sum(row['unread'] for row in unread_rows)
        columns = [row[1] for row in connection.execute('PRAGMA table_info(chat_messages)')]
    for row in rows:
        assert all(isinstance(row[field], bytes) for field in
                   ('reticulum_destination_hash', 'reticulum_identity_hash', 'reticulum_lxmf_hash'))
    for row in [*rows, *hash_rows, *unread_rows]:
        for field, value in row.items():
            if isinstance(value, bytes):
                row[field] = value.hex()
    return {'rows': rows, 'received_hashes': hashes, 'received_hash_rows': hash_rows,
            'unread': unread, 'unread_rows': unread_rows, 'columns': columns}


def run_optional_fields():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--frozen-root', required=True, type=Path)
    parser.add_argument('--probe', required=True)
    parser.add_argument('--probe-local-file', required=True, type=Path)
    parser.add_argument('--generation-manifest', required=True, type=Path)
    parser.add_argument('--runtime-archive', required=True, type=Path)
    parser.add_argument('--runtime-manifest', required=True, type=Path)
    parser.add_argument('--baseline-receipt', required=True, type=Path)
    parser.add_argument('--baseline-sha256', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--state-directory', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--corpus', type=Path, default=Path(__file__).parent / 'linux_optional_fields/corpus.json')
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Run without -O: the unchanged frozen guard uses assertions')
    assert os.name == 'posix', 'Run in the same native Linux environment as the handed-off probe'
    args.worker, args.wsl_distribution = True, None
    readme = Path(__file__).parent / 'linux_optional_fields/README.md'
    extra_paths = [Path(__file__), args.corpus, readme]
    base, root, runtime, generation, verified, sanitized, baseline, inputs = verify_optional_inputs(args, extra_paths)
    corpus = load_optional_corpus(args.corpus)
    versions = {name: importlib.metadata.version(name) for name in corpus['oracle']}
    pins = dict(line.split('==') for line in (root / 'tests/rns_lxmf_interop/requirements-reference.txt').read_text().splitlines() if line)
    assert versions == pins == corpus['oracle'], 'Official oracle versions differ'
    assert not args.output.exists(), 'Do not overwrite an earlier receipt'
    assert not args.state_directory.exists() or not any(args.state_directory.iterdir()), 'Use fresh caller-owned state'
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.state_directory.mkdir(parents=True, exist_ok=True)
    wire_directory = args.output.parent / (args.output.stem + '-wire')
    wire_directory.mkdir(exist_ok=False)
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    cases, processes, wire = [], [], []
    owner, clock = [None], [float(corpus['clock_epoch'])]
    native = None
    failure = None
    identity = None
    observations = []
    durable_before_restart = None
    try:
        with ExitStack() as ports:
            optional_peer_ports(ports, owner, clock)
            author = RNS.Identity(create_keys=False)
            assert author.load_private_key(bytes(range(64)))  # Public deterministic test fixture only.
            source = RNS.Destination(author, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
            messages = []
            for phase in ('delivery', 'cold_duplicate'):
                native = base.Native(command, str(args.state_directory.resolve()), args.output.parent)
                current_identity = [native.public.hex(), native.destination.hex()]
                if identity is None:
                    identity = current_identity
                assert current_identity == identity, 'Actual persisted native identity changed'
                peer = base.WorkerPeer(native, author, source, clock)
                owner[0] = peer
                peer.establish()
                for index, case in enumerate(corpus['cases']):
                    if phase == 'delivery':
                        message = optional_wire_message(peer, case)
                        messages.append(message)
                        path = wire_directory / (case['name'] + '.lxm')
                        path.write_bytes(message.packed)
                        wire.append({'case': case['name'], 'path': str(path.resolve()), 'sha256': base.sha(path),
                            'bytes': len(message.packed), 'lxmf_hash': message.hash.hex(),
                            'source_hash': message.source_hash.hex(), 'destination_hash': message.destination_hash.hex(),
                            'author_identity_hash': author.hash.hex(), 'author_public_key': author.get_public_key().hex(),
                            'title_utf8_hex': message.title.hex(), 'content_utf8_hex': message.content.hex(),
                            'field_keys': sorted(message.fields), 'title_authenticated': True, 'title_persisted': False,
                            'content_only_mapping': True, 'optional_metadata_persisted': False, 'meaning': case['meaning']})
                    else:
                        message = messages[index]
                    before = peer.command('STATUS')
                    if case['transport'] == 'packet':
                        proof, state = peer.packet(message.packed)
                        proved = proof.proved
                    else:
                        proof, state = peer.resource(message.packed)
                        proved = proof.status == RNS.Resource.COMPLETE
                    if phase == 'delivery':
                        assert not proved and state['rows'] == before['rows'] and state['pending'] == 1
                    state = peer.command('PUMP 1')
                    proved = proof.proved if case['transport'] == 'packet' else proof.status == RNS.Resource.COMPLETE
                    database = inspect_optional_database(args.state_directory)
                    row = [row for row in database['rows'] if row['reticulum_lxmf_hash'] == message.hash.hex()]
                    assert proved and not state['pending'] and len(row) == 1
                    row = row[0]
                    assert row['protocol'] == 4 and row['status'] == 0 and row['source_unverified'] == 0
                    assert row['text'] == case['content'] and row['reticulum_identity_valid'] == 1
                    assert row['reticulum_destination_hash'] == source.hash.hex()
                    assert row['reticulum_identity_hash'] == author.hash.hex()
                    assert row['msg_id'] == int.from_bytes(message.hash[-4:], 'big')
                    assert row['from_node'] == row['peer'] == int.from_bytes(source.hash[-4:], 'big')
                    expected = index + 1 if phase == 'delivery' else 4
                    assert state['rows'] == state['hashes'] == state['unread'] == expected
                    assert len(database['rows']) == len(database['received_hashes']) == database['unread'] == expected
                    assert message.hash.hex() in database['received_hashes']
                    assert 'title' not in database['columns'] and [message.hash.hex(), True] in state['dequeued']
                    assert all(not observation['proof_before_commit'] for observation in peer.observations)
                    if phase == 'cold_duplicate':
                        assert database == durable_before_restart, 'Duplicate changed stored rows, identity, hash or unread'
                    cases.append({'name': phase + '_' + case['name'], 'compatible': True, 'proof_validated': True,
                        'title_authenticated': True, 'title_persisted': False, 'content_only_mapping': True,
                        'ordinary_chat_row': row, 'observed': state})
                durable_before_restart = inspect_optional_database(args.state_directory)
                observations.extend(peer.observations)
                processes.append(native.close())
                native = None
    except Exception as error:
        failure = repr(error)
        if hasattr(error, 'native_process_result'):
            processes.append(error.native_process_result)
    finally:
        if native is not None:
            processes.append(native.close())
    stable = all(base.sha(path) == digest for path, digest in inputs.items())
    wire_stable = all(base.sha(Path(record['path'])) == record['sha256'] for record in wire)
    clean = bool(processes) and all(process['native_exit'] == 0 and process['sanitizer_clean'] for process in processes)
    report = {'schema': 1, 'source_revision': args.source_revision, 'source_tree': runtime['source_tree'],
        'runtime_manifest_sha256': base.sha(args.runtime_manifest), 'generation_manifest_sha256': base.sha(args.generation_manifest),
        'baseline_receipt_sha256': args.baseline_sha256, 'baseline_total': baseline['total'],
        'runtime_archive_sha256': base.sha(args.runtime_archive), 'probe_sha256': base.sha(args.probe_local_file),
        'extra_source_sha256': {str(path.resolve()): base.sha(path) for path in extra_paths},
        'input_before_sha256': {str(path): digest for path, digest in inputs.items()}, 'inputs_stable': stable,
        'sanitized_translation_units': sanitized, 'native_identity': identity, 'oracle': versions, 'wire': wire,
        'wire_stable': wire_stable, 'processes': processes, 'observations': observations,
        'state_file_sha256': {str(path.relative_to(args.state_directory)): base.sha(path)
                              for path in args.state_directory.rglob('*') if path.is_file()},
        'invocation': [sys.executable, *sys.argv], 'cases': cases, 'compatible': len(cases), 'total': 8,
        'failure': failure, 'passed': failure is None and clean and stable and wire_stable and len(cases) == 8,
        'scope': 'Additional F11 only: unchanged actual worker/TCP/ChatService/SQLite and official Packet/Resource proof. '
                 'Authenticated titles are not persisted; chat stores original content only. Optional fields remain opaque. '
                 'No title UI/storage, ticket-provider use, semantic telemetry, new malformed/custom acceptance, RF or PN custody claim.'}
    with args.output.open('x', encoding='utf-8') as output:
        output.write(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in ('compatible', 'total', 'failure', 'inputs_stable', 'wire_stable', 'passed')}))
    raise SystemExit(0 if report['passed'] else 1)


if __name__ == '__main__':
    run_optional_fields()
