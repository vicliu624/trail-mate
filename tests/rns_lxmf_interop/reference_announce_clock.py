"""Restart real emitters/store and feed signed announces through upstream RNS."""
import argparse
import hashlib
import importlib.metadata
import json
import sqlite3
from pathlib import Path
import subprocess
import tempfile
import types
from unittest.mock import patch

import RNS
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
output = Path(args.output).resolve()
output.parent.mkdir(parents=True, exist_ok=True)
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text(encoding='utf-8'))

def hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}

before = hashes()
assert before == manifest['source_sha256']
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
cases, diagnostics = [], []
RNS.loglevel = RNS.LOG_ERROR
T = RNS.Transport
T.ready = True
T.USE_INBOUND_QUEUE = False
T.STAMPS_ENFORCED = False
T.STAMP_DESTINATIONS = False
T.owner = types.SimpleNamespace(is_connected_to_shared_instance=True)
T.identity = RNS.Identity()

def violation(*args):
    raise AssertionError(args)

interface = types.SimpleNamespace(
    HW_MTU=500, ifac_size=0, ifac_identity=None, online=True, reports_phy_stats=False,
    gravity=0, announce_rate_target=None, mode=1,
    protocol_violation=violation, ifac_violation=violation,
    hop_limiter_hit=violation, packet_filter_hit=lambda *args: None,
    received_announce=lambda **kwargs: None, should_ingress_limit=lambda: False)

def emit(directory, profile, epoch, uptime, operation='emit'):
    native_root = directory.as_posix()
    if args.wsl_distribution:
        native_root = '/mnt/' + native_root[0].lower() + native_root[2:]
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe,
               native_root, profile, str(epoch), str(uptime), operation]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
    native = subprocess.run(command, text=True, encoding='utf-8', errors='replace', capture_output=True)
    diagnostics.append(native.stderr)
    assert native.returncode == 0, native.stderr
    return json.loads(native.stdout)

def packet(result):
    assert result['ok'] and result['wire']
    item = RNS.Packet(None, bytes.fromhex(result['wire']))
    assert item.unpack() and RNS.Identity.validate_announce(item)
    return item

def verify_timeline(directory, profile, name, times):
    T.path_table.clear()
    T.path_states.clear()
    T.packet_hashlist = type(T.packet_hashlist)()
    packets = [packet(emit(directory, profile, epoch, uptime, operation)) for epoch, uptime, operation in times]
    emitted = [T.announce_emitted(item) for item in packets]
    compatible = all(a < b for a, b in zip(emitted, emitted[1:]))
    for index, item in enumerate(packets):
        T.preprocess_inbound(item.raw, interface)
        target = item.destination_hash
        compatible &= T.path_table[target][6] == item.packet_hash
        for old in packets[:index]:
            T.preprocess_inbound(old.raw, interface)
            compatible &= T.path_table[target][6] == item.packet_hash
    cases.append({'name': profile + '_' + name, 'emitted': emitted,
                  'wires': [item.raw.hex() for item in packets], 'compatible': bool(compatible)})

def official_announce(directory, profile, template, epoch):
    """Use the actual upstream emitter with this test identity's signing key."""
    identity = RNS.Identity(create_keys=False)
    if profile == 'linux':
        database = sqlite3.connect(directory / 'identity.sqlite3')
        try:
            version, private = database.execute('SELECT version,private_key FROM linux_reticulum_identity WHERE id=1').fetchone()
        finally:
            database.close()
        assert version == 1 and identity.load_private_key(private)
    else:
        identity.load_public_key(template.data[:64])
        # The ESP fixture intentionally uses a deterministic Ed25519 seed and
        # an encryption-key collaborator; no generated private key is logged.
        identity.sign = Ed25519PrivateKey.from_private_bytes(bytes(32)).sign
    destination = RNS.Destination(identity, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    try:
        with patch.object(importlib.import_module('RNS.Destination').time, 'time', return_value=epoch):
            result = destination.announce(app_data=b'Official UTC handoff', send=False)
            result.pack()
    finally:
        T.deregister_destination(destination)
    assert result.destination_hash == template.destination_hash and RNS.Identity.validate_announce(result)
    return result

def accepted_in_order(items):
    T.path_table.clear()
    T.path_states.clear()
    T.packet_hashlist = type(T.packet_hashlist)()
    for index, item in enumerate(items):
        T.preprocess_inbound(item.raw, interface)
        if T.path_table.get(item.destination_hash, [None] * 7)[6] != item.packet_hash:
            return False
        for old in items[:index]:
            T.preprocess_inbound(old.raw, interface)
            if T.path_table[item.destination_hash][6] != item.packet_hash:
                return False
    return True

with tempfile.TemporaryDirectory(prefix='announce-clock-', dir=output.parent) as temporary:
    local = Path(temporary).resolve()
    assert local.is_relative_to(output.parent)
    with patch.object(RNS.Reticulum, 'transport_enabled', return_value=False):
        for profile in ('esp', 'linux'):
            timelines = (
                ('durable_fresh_identity_without_utc', [(0, 3600000, 'fresh'), (0, 8000, 'emit')]),
                ('lost_epoch_after_reboot', [(1794441600, 60000, 'trusted_emit'), (0, 8000, 'emit')]),
                ('epoch_corrected_backward', [(1794445200, 60000, 'trusted_emit'), (1794441600, 70000, 'trusted_emit')]),
                ('clock_forward', [(1794441600, 60000, 'trusted_emit'), (1794441610, 70000, 'trusted_emit')]),
                ('initial_epoch_sync', [(0, 60000, 'fresh'), (1794441600, 70000, 'trusted_emit')]),
                ('same_second', [(1794441600, 60000, 'trusted_emit'), (1794441600, 60500, 'trusted_emit')]),
                ('no_clock_startup', [(0, 0, 'fresh'), (0, 0, 'emit'), (0, 0, 'emit')]),
                ('uptime_wrap', [(0, 4294967000, 'fresh'), (0, 5000, 'emit')]),
                ('untrusted_future_wall_clock_cannot_poison_floor', [(1794441600, 0, 'trusted_emit'), (4294967295, 8000, 'emit'), (1794441602, 9000, 'trusted_emit')]),
            )
            for name, times in timelines:
                directory = local / (profile + '-' + name)
                directory.mkdir()
                verify_timeline(directory, profile, name, times)
            for operation in ('fail_write', 'fail_read', 'corrupt', 'wrong_type', 'short', 'collision', 'exhausted', 'overflow'):
                directory = local / (profile + '-' + operation)
                directory.mkdir()
                first = packet(emit(directory, profile, 1794441600, 60000, 'trusted_emit'))
                failed = emit(directory, profile, 1794441600, 8000, operation)
                compatible = failed == {'ok': 0, 'special': 0, 'wire': ''}
                recovery = None
                if operation in ('fail_write', 'fail_read', 'collision', 'overflow'):
                    recovery = packet(emit(directory, profile, 0, 8000))
                    compatible &= T.announce_emitted(recovery) == T.announce_emitted(first) + 1
                cases.append({'name': profile + '_' + operation, 'failure': failed,
                              'recovery_wire': recovery.raw.hex() if recovery else None,
                              'compatible': bool(compatible)})
            directory = local / (profile + '-reset')
            directory.mkdir()
            first = packet(emit(directory, profile, 1794441600, 60000, 'trusted_emit'))
            reset = packet(emit(directory, profile, 0, 8000, 'reset'))
            restored = packet(emit(directory, profile, 0, 8000))
            cases.append({'name': profile + '_settings_reset_preserves_identity_floor',
                          'emitted': [T.announce_emitted(item) for item in (first, reset, restored)],
                          'compatible': T.announce_emitted(first) < T.announce_emitted(reset) < T.announce_emitted(restored)})
            for legacy in ('missing', 'legacy_low', 'legacy_plausible'):
                directory = local / (profile + '-' + legacy)
                directory.mkdir()
                emit(directory, profile, 0, 0, 'init_only')
                waiting = emit(directory, profile, 1794441600, 60000, 'emit' if legacy == 'missing' else legacy)
                still_waiting = emit(directory, profile, 1794441600, 60001)
                migrated = packet(emit(directory, profile, 1794441610, 60002, 'trusted_emit'))
                resumed = packet(emit(directory, profile, 0, 0))
                old = official_announce(directory, profile, migrated, 1794441600)
                handoff = official_announce(directory, profile, migrated, 1794441620)
                cases.append({'name': profile + '_' + legacy + '_wait_sync_migrate_official_handoff',
                              'compatible': not waiting['ok'] and not still_waiting['ok'] and
                                            T.announce_emitted(migrated) == 1794441610 and
                                            T.announce_emitted(resumed) == 1794441611 and
                                            accepted_in_order([old, migrated, resumed, handoff]),
                              'emitted': [T.announce_emitted(p) for p in (old, migrated, resumed, handoff)]})
            directory = local / (profile + '-same-key-restore')
            directory.mkdir()
            first = packet(emit(directory, profile, 1794441600, 60000, 'trusted_emit'))
            emit(directory, profile, 0, 0, 'restore_same')
            waiting = emit(directory, profile, 0, 0)
            recovered = packet(emit(directory, profile, 1794441601, 1, 'trusted_emit'))
            rebooted = packet(emit(directory, profile, 0, 0))
            cases.append({'name': profile + '_same_key_restore_requires_new_generation_bootstrap',
                          'compatible': not waiting['ok'] and recovered.destination_hash == first.destination_hash and
                                        T.announce_emitted(recovered) > T.announce_emitted(first) and
                                        accepted_in_order([first, recovered, rebooted])})
        directory = local / 'identity-change-restore'
        directory.mkdir()
        first = packet(emit(directory, 'esp', 1794441600, 60000, 'trusted_emit'))
        other = packet(emit(directory, 'esp_other', 0, 1000, 'fresh'))
        restored = packet(emit(directory, 'esp', 0, 1000))
        cases.append({'name': 'different_identity_and_restore_keep_separate_floors',
                      'compatible': first.destination_hash != other.destination_hash and
                      first.destination_hash == restored.destination_hash and
                      T.announce_emitted(restored) == T.announce_emitted(first) + 1})
        directory = local / 'actual-pending-plan'
        directory.mkdir()
        result = emit(directory, 'esp', 1794441600, 0, 'plan_sync')
        emitted = packet(result)
        cases.append({'name': 'actual_esp_plan_waits_without_writes_then_resumes_with_carrier_budget',
                      'compatible': result['deferred_writes'] == 0 and result['genuine_failures'] == 3 and
                                    T.announce_emitted(emitted) == 1794441603})

clean = not any(marker in ''.join(diagnostics) for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
after = hashes()
report = {'source_revision': args.source_revision,
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'native_exit': 0, 'compatible': sum(item['compatible'] for item in cases), 'total': len(cases),
          'source_stable': before == after, 'probe_stable': binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(),
          'source_manifest': manifest, 'probe_sha256': binary_before, 'sanitizer_diagnostics_absent': clean,
          'scope': 'Actual ESP clock selection/sendAnnounce and Linux announce builder, real shared clock owner and SQLite settings backend. Every emission restarts the native process. Upstream RNS real path table receives signed wire and rejects older replays. ESP signer/RNG/time/carrier and NVS power loss are collaborators; Linux identity/signer are actual. Legacy C is ASan-only; selected C++ is ASan/UBSan.',
          'cases': cases}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
output.with_suffix('.stderr.log').write_text(''.join(diagnostics), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'probe_stable', 'sanitizer_diagnostics_absent')}))
raise SystemExit(0 if report['compatible'] == len(cases) and before == after and report['probe_stable'] and clean else 1)
