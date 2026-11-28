"""Replay pinned upstream oracles against built production-path probes."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--build', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
parser.add_argument('--wsl-distribution')
parser.add_argument('--source-revision')
parser.add_argument('--runtime-build', type=Path, help='Reuse the existing common-runtime probes instead of building a second archive')
parser.add_argument('--select', action='append', default=[], help='Run only named entries; repeat for an affected-entry validation')
parser.add_argument('--rns-source', action='store_true', help='Exclude the separately retained call-integration controls from the source-only profile')
args = parser.parse_args()
args.build = args.build.resolve()
args.output = args.output.resolve()
runtime_build = (args.runtime_build or args.build).resolve()
repo = Path(__file__).resolve().parents[2]
args.output.mkdir(parents=True, exist_ok=True)
revision = args.source_revision or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=repo, text=True).strip()
esp_options = ['--probe-local-file', str(args.build / 'esp_peer_interop/esp_envelope'),
               '--generation-manifest', str(args.build / 'esp_peer_interop/generation_manifest.json')]
esp_linux = ['--linux-corpus', str(args.output / 'reference_linux_paths.json')]
scripts = [
    ('reference_tokens.py', 'token/token_openssl', ['--backend', 'openssl']),
    ('reference_tokens.py', 'token/token_software', ['--backend', 'software']),
    ('reference_group_adapter.py', 'group_adapter_probe', []),
    ('reference_group_boundaries.py', 'group_adapter_probe', ['--source-manifest', str(args.output / 'manifest.json')]),
    ('reference_proof_admission.py', 'proof_admission_probe', []),
    ('reference_envelopes.py', 'envelope_probe', ['--require-compatible']),
    ('reference_canonicalisation.py', 'envelope_probe', ['--require-compatible']),
    ('reference_canonicalisation_matrix.py', 'envelope_probe', ['--require-compatible']),
    ('reference_messagepack_boundaries.py', 'envelope_probe', []),
    ('reference_key_semantics.py', 'envelope_probe', []),
    ('reference_linux_messagepack_boundaries.py', 'linux/linux_ingress_acceptance',
     ['--corpus', str(args.output / 'reference_messagepack_boundaries.json'), '--corpus', str(args.output / 'reference_key_semantics.json')]),
    ('reference_linux_paths.py', 'linux/linux_ingress_acceptance', ['--require-compatible', '--extended-canonical']),
    ('reference_esp_envelope.py', 'esp_peer_interop/esp_envelope', esp_options + esp_linux +
     ['--boundary-corpus', str(args.output / 'reference_messagepack_boundaries.json'),
      '--key-corpus', str(args.output / 'reference_key_semantics.json')]),
    ('reference_esp_author_recall.py', 'esp_peer_interop/esp_envelope', esp_options + esp_linux),
    ('reference_esp_author_recall.py', 'esp_peer_interop/esp_envelope', esp_options + esp_linux + ['--public-sender']),
    ('reference_esp_link_discovery.py', 'esp_peer_interop/esp_envelope', esp_options),
    ('reference_esp_strict_scalar.py', 'esp_peer_interop/esp_envelope', esp_options),
    ('reference_group_storage.py', 'group_store/group_key_storage', ['--source-manifest', str(args.output / 'manifest.json')]),
    ('reference_announces.py', 'announce/announce_probe', []),
    ('reference_announce_policy.py', 'announce_policy/announce_policy', []),
    ('reference_link_lifecycle.py', 'link_lifecycle/link_lifecycle', []),
    ('reference_discovery.py', 'discovery/discovery_probe', []),
    ('reference_linux_groups.py', 'linux/linux_group_acceptance', []),
    ('reference_proof_ingress.py', 'proof_ingress/proof_ingress_review', []),
    ('reference_proof_dispatcher.py', 'proof_dispatcher/proof_dispatcher', []),
    ('reference_announce_clock.py', 'announce_clock/announce_clock', []),
    ('reference_path_responses.py', 'path_response/path_response', []),
    ('reference_resource_admission.py', 'resource_admission/resource_admission',
     ['--generation-manifest', str(args.build / 'resource_admission/generation_manifest.json')]),
    ('reference_resource_budget.py', 'resource_budget/resource_budget',
     ['--generation-manifest', str(args.build / 'resource_budget/generation_manifest.json')]),
    ('reference_linux_ratchets.py', 'linux_ratchets/linux_ratchets',
     ['--build-dir', str(runtime_build / 'linux_ratchets')]),
]
active_probe_dirs = {'linux', 'group_store', 'group_lifecycle', 'token', 'announce', 'announce_policy', 'announce_clock',
                     'clock_nvs', 'path_response', 'link_capacity', 'link_lifecycle', 'discovery',
                     'proof_ingress', 'proof_dispatcher', 'esp_peer_interop', 'time_provenance',
                     'resource_admission', 'resource_budget', 'linux_ratchets'}
active_scripts = {entry[0] for entry in scripts} | {'run_reference_suite.py'}
active_probe_dirs.update({'network_stamp_config', 'network_stamps', 'network_stamp_binding', 'network_stamp_egress',
                          'linux_esp_delivery_postage', 'linux_delivery_postage', 'linux_ticket_provider',
                          'linux_ticket_ingress', 'linux_ticket_coordinator', 'linux_ticket_vertical',
                          'esp_nvs_lxmf_tickets', 'pn_canonical', 'propagation_custody_store', 'pn_server_custody',
                          'ed25519_arithmetic', 'ed25519_policy'})
active_scripts.update({'reference_network_stamps.py', 'reference_network_stamp_math.py', 'reference_network_stamp_protocol.py',
                       'reference_network_stamp_jobs.py', 'reference_network_stamp_state.py', 'reference_network_stamp_peers.py',
                       'reference_pn_canonical.py', 'reference_ed25519_arithmetic.py', 'reference_ed25519_policy.py'})
paths = [
    '.github/workflows/ci.yml',
    'tests/rns_lxmf_interop/network_stamps/upstream_fixture.json',
    'modules/core_chat/include/chat/domain/reticulum_group_name.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_msgpack.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_announce_plan.h',
    'modules/core_chat/src/infra/lxmf/lxmf_wire.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp',
    'modules/core_chat/include/chat/infra/reticulum/reticulum_wire.h',
    'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
    'modules/core_sys/include/platform/ui/reticulum_group_keys.h',
    'modules/core_sys/include/platform/ui/settings_reset_policy.h',
    'modules/core_sys/include/platform/ui/reticulum_announce_clock.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_path_response_budget.h',
    'modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp',
    'platform/linux/common/src/chat/linux_reticulum_announce.cpp',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_scheduler.h',
    'platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h',
    'platform/linux/common/src/chat/linux_reticulum_links.cpp',
    'platform/linux/common/include/chat/linux_reticulum_links.h',
    'platform/linux/common/src/chat/linux_reticulum_outgoing.cpp',
    'platform/linux/common/src/chat/linux_reticulum_network.cpp',
    'platform/linux/common/include/chat/linux_reticulum_network.h',
    'platform/linux/common/src/chat/linux_mesh_worker.cpp',
    'modules/ui_shared/src/ui/screens/contacts/contacts_page_components.cpp',
    'modules/ui_shared/src/ui/screens/chat/chat_ui_controller.cpp',
    'modules/ui_shared/src/ui/presentation_sources/runtime_chat_action_sink.cpp',
    'modules/ui_presentation/include/ui_presentation/common/ui_action_result.h',
]
paths += sorted(path.relative_to(repo).as_posix()
                for path in Path(__file__).parent.rglob('*')
                if path.is_file() and path.suffix in ('.py', '.cpp', '.h', '.inc', '.txt') and
                ((path.parent == Path(__file__).parent and (path.suffix != '.py' or path.name in active_scripts)) or
                 path.relative_to(Path(__file__).parent).parts[0] in active_probe_dirs))
for directory in active_probe_dirs:
    generated_manifest = args.build / directory / 'generation_manifest.json'
    if generated_manifest.is_file():
        paths += list(json.loads(generated_manifest.read_text(encoding='utf-8')).get('source_sha256', {}))
paths = sorted(set(paths))

def sources():
    return {path: hashlib.sha256((repo / path).read_bytes()).hexdigest() for path in paths}

def native_path(path):
    text = path.resolve().as_posix()
    if args.wsl_distribution and len(text) > 2 and text[1] == ':':
        text = '/mnt/' + text[0].lower() + text[2:]
    return text

before = sources()
manifest = {'revision': revision, 'source_sha256': before,
            'probe_sha256': {name: hashlib.sha256((args.build / name).read_bytes()).hexdigest()
                             for name in ('group_keys', 'msgpack_budget', 'announce/group_name_ui', 'discovery/compose_retry', 'clock_nvs/clock_nvs', 'path_response/path_response_budget', 'path_response/path_response_airtime_grid', 'link_capacity/link_capacity')}}
(args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
success = True
registered_entries = set()
executed_entries = set()
for script, executable, options in scripts:
    if script == 'reference_tokens.py':
        options = options + ['--source-hash', before['modules/core_chat/src/infra/reticulum/reticulum_wire.cpp']]
    result_name = Path(script).stem + ('_' + Path(executable).name if script == 'reference_tokens.py' else '')
    if script == 'reference_esp_author_recall.py' and '--public-sender' in options:
        result_name += '_public_sender'
    registered_entries.add(result_name)
    if args.select and result_name not in args.select:
        continue
    executed_entries.add(result_name)
    binary = (runtime_build if executable.startswith('linux_ratchets/') else args.build) / executable
    manifest['probe_sha256'][executable] = hashlib.sha256(binary.read_bytes()).hexdigest()
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    command = [sys.executable, str(Path(__file__).with_name(script)), '--probe', native_path(binary),
               '--output', str(args.output / (result_name + '.json')), '--source-revision', revision, *options]
    if args.wsl_distribution:
        command += ['--wsl-distribution', args.wsl_distribution]
    if script in ('reference_canonicalisation_matrix.py', 'reference_linux_paths.py', 'reference_group_boundaries.py',
                  'reference_messagepack_boundaries.py', 'reference_key_semantics.py', 'reference_linux_messagepack_boundaries.py',
                  'reference_proof_ingress.py', 'reference_proof_dispatcher.py', 'reference_announce_clock.py',
                  'reference_announce_policy.py', 'reference_link_lifecycle.py', 'reference_path_responses.py',
                  'reference_resource_admission.py', 'reference_resource_budget.py', 'reference_linux_ratchets.py'):
        command += ['--probe-local-file', str(binary)]
    result = subprocess.run(command, cwd=repo, text=True, encoding='utf-8', errors='replace', capture_output=True)
    (args.output / (result_name + '.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
    manifest.setdefault('commands', []).append({'name': result_name, 'command': command, 'exit_code': result.returncode})
    print(script, 'exit', result.returncode, flush=True)
    success &= result.returncode == 0


def run_entry(name, command):
    """Run an existing ordinary entry, keeping its original assertions and raw streams."""
    global success
    registered_entries.add(name)
    if args.select and name not in args.select:
        return None
    executed_entries.add(name)
    process = subprocess.run(list(map(str, command)), cwd=repo, capture_output=True,
        env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',
                 UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1'))
    (args.output / (name + '.stdout.log')).write_bytes(process.stdout)
    (args.output / (name + '.stderr.log')).write_bytes(process.stderr)
    manifest.setdefault('commands', []).append({'name': name, 'command': list(map(str, command)),
                                               'exit_code': process.returncode})
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    success &= process.returncode == 0
    print(name, 'exit', process.returncode, flush=True)
    return process


base = Path(__file__).parent
core = args.output / 'core'
for directory in ('stamps', 'egress', 'postage', 'portable', 'tickets', 'pn', 'crypto'):
    (core / directory).mkdir(parents=True, exist_ok=True)
fixture = base / 'network_stamps/upstream_fixture.json'
assert hashlib.sha256(fixture.read_bytes()).hexdigest() == '15cb83ffebba6f63445139b1576d92bc7b84c133984763620708ff84f079885a'
stamp_options = ['--source-revision', revision]
for name, script, executable, extra in (
    ('network_stamp_baseline', 'reference_network_stamps.py', 'network_stamp_audit', ['--fixture', fixture]),
    ('network_stamp_math', 'reference_network_stamp_math.py', 'network_stamp_audit', []),
    ('network_stamp_protocol', 'reference_network_stamp_protocol.py', 'network_stamp_audit', ['--fixture', fixture]),
    ('network_stamp_jobs', 'reference_network_stamp_jobs.py', 'network_stamp_jobs', []),
    ('network_stamp_state', 'reference_network_stamp_state.py', 'network_stamp_state', []),
    ('network_stamp_peers', 'reference_network_stamp_peers.py', 'network_stamp_jobs', ['--fixture', fixture]),
):
    probe = args.build / 'network_stamps' / executable
    command = [sys.executable, base / script, '--probe', native_path(probe), '--probe-local-file', probe,
               '--output', core / 'stamps' / (name + '.json'), *stamp_options, *extra]
    if args.wsl_distribution:
        command += ['--wsl-distribution', args.wsl_distribution]
    run_entry(name, command)

# These are the existing actual-endpoint frame exports and their pinned oracle.
esp_frames, linux_frames = core / 'egress/esp-frames.json', core / 'egress/linux-frames.json'
run_entry('network_stamp_esp_frames', [args.build / 'network_stamp_egress/network_stamp_actual_esp',
    *(['--rns-source'] if args.rns_source else []), esp_frames])
run_entry('network_stamp_linux_frames', [args.build / 'network_stamp_egress/network_stamp_linux_announce', linux_frames])
run_entry('network_stamp_egress_oracle', [sys.executable, base / 'network_stamp_egress/reference.py',
    '--esp-frames', esp_frames, '--linux-frames', linux_frames, '--output', core / 'egress/oracle.json',
    *(['--rns-source'] if args.rns_source else [])])
f02_frames = core / 'egress/f02-frames.json'
run_entry('esp_f02_sender', [args.build / 'network_stamp_egress/network_stamp_actual_esp', '--f02', f02_frames])
run_entry('esp_f02_sender_oracle', [sys.executable, base / 'network_stamp_egress/reference.py',
    '--f02-frames', f02_frames, '--output', core / 'egress/f02-oracle.json'])
run_entry('esp_ifac_mtu', [args.build / 'network_stamp_egress/network_stamp_actual_esp', '--ifac-mtu'])

for name, script, executable, destination, extra in (
    ('portable_delivery_postage', 'linux_esp_delivery_postage/reference.py', 'linux_esp_delivery_postage/linux_esp_delivery_postage', 'portable/result.json', []),
    ('postage_core', 'linux_delivery_postage/reference_core.py', 'delivery_postage/f02_postage_core', 'postage/core.json', []),
    ('postage_core_software', 'linux_delivery_postage/reference_core.py', 'delivery_postage/f02_postage_core_software', 'postage/software.json', ['--manifest', 'core_software_manifest.json']),
    ('postage_metadata', 'linux_delivery_postage/reference_metadata.py', 'delivery_postage/f02_postage_metadata', 'postage/metadata.json', []),
    ('postage_job', 'linux_delivery_postage/reference_job.py', 'delivery_postage/f02_postage_job', 'postage/job.json', []),
    ('ticket_provider', 'linux_ticket_provider/reference.py', 'linux_ticket_provider/f02_ticket_provider', 'tickets/provider.json', ['--scratch', core / 'tickets/scratch']),
    ('ticket_fields', 'linux_ticket_ingress/reference_fields.py', 'linux_ticket_ingress/f02_ticket_fields', 'tickets/fields.json', []),
    ('ticket_coordinator', 'linux_ticket_coordinator/reference.py', 'linux_ticket_coordinator/f02_ticket_coordinator', 'tickets/coordinator.json', []),
):
    # Component drivers consume their actual target's subset of the root catalog.
    if name in ('ticket_fields', 'ticket_coordinator') and (not args.select or name in args.select):
        target = 'f02_ticket_fields' if name == 'ticket_fields' else 'f02_ticket_coordinator'
        catalog = json.loads((args.build / 'compile_commands.json').read_text())
        subset = [entry for entry in catalog if 'CMakeFiles/' + target + '.dir/' in
                  entry.get('command', ' '.join(entry.get('arguments', [])))]
        assert len(subset) == (1 if name == 'ticket_fields' else 2)
        (args.build / executable).parent.joinpath('compile_commands.json').write_text(json.dumps(subset, indent=2))
    run_entry(name, [sys.executable, base / script, '--probe', args.build / executable,
                    '--output', core / destination, *extra])

for backend in ('linux', 'software'):
    executable = 'pn_canonical' + ('_software' if backend == 'software' else '')
    probe = args.build / 'pn_canonical' / executable
    run_entry('pn_canonical_' + backend, [sys.executable, base / 'reference_pn_canonical.py',
        '--probe', probe, '--probe-local-file', probe, '--backend', backend,
        '--source-revision', revision, '--output', core / 'pn' / (backend + '.json')])
run_entry('pn_server_custody', [sys.executable, base / 'pn_server_custody/run.py', 'run', repo,
    '--build', args.build / 'pn_server_custody', '--output', core / 'pn/server'])
for mode in ('part_pending_replay', 'local_generation_late'):
    run_entry('pn_' + mode, [args.build / 'pn_server_custody/pn_server_custody', mode,
                           core / 'pn' / mode])
retry = run_entry('pn_upload_retry', [args.build / 'pn_server_custody/pn_upload_retry'])
if retry is not None and retry.returncode == 0:
    captures = [json.loads(line[len('PN_RETRY_CAPTURE '):]) for line in retry.stdout.decode().splitlines()
                if line.startswith('PN_RETRY_CAPTURE ')]
    assert len(captures) == 6
    (core / 'pn/retry-captures.json').write_text(json.dumps(captures, indent=2))
run_entry('pn_upload_retry_oracle', [sys.executable, base / 'pn_server_custody/reference_upload_retry.py',
    core / 'pn/retry-captures.json', 'fixed'])
for kind in ('arithmetic', 'policy'):
    probe = args.build / ('ed25519_' + kind) / ('ed25519_' + kind + '_probe')
    run_entry('ed25519_' + kind, [sys.executable, base / ('reference_ed25519_' + kind + '.py'),
        '--probe', probe, '--probe-local-file', probe, '--generation-manifest', probe.parent / 'generation_manifest.json',
        '--source-revision', revision, '--output', core / 'crypto' / (kind + '.json')])
run_entry('ticket_vertical', [sys.executable, base / 'linux_ticket_vertical/reference.py',
    '--runtime-build', runtime_build, '--source-root', repo,
    '--compile-commands', runtime_build / 'compile_commands.json',
    '--probe', runtime_build / 'ticket_vertical/f02_ticket_vertical', '--output', core / 'tickets/vertical.json'])
unknown = set(args.select) - registered_entries
if unknown:
    print('Unknown selected entries:', ', '.join(sorted(unknown)), file=sys.stderr)
    success = False
manifest['selected_entries'] = sorted(executed_entries)
manifest['runtime_build'] = str(runtime_build)
manifest['call_integration_included'] = not args.rns_source
after = sources()
manifest['source_after_sha256'] = after
manifest['source_stable'] = before == after
manifest['scope'] = 'Pinned host protocol/strict crypto and ordinary stamp, postage, private-ticket and PN-custody regressions. F08 full allocation-fault sweeps, the separately authorized LXST SDK and physical-device acceptance are excluded; no FULL producer qualification.'
(args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
raise SystemExit(0 if success and before == after else 1)
