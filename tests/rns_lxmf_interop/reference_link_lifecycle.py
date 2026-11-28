"""Actual ESP maintenance/closure and pinned official link-watchdog controls."""
import argparse
import hashlib
import importlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import types
from unittest.mock import patch

import RNS


def upstream_control(mode):
    module = importlib.import_module('RNS.Link')
    link = RNS.Link.__new__(RNS.Link)
    link.status = RNS.Link.ACTIVE
    link.watchdog_lock = False
    link.activated_at = link.last_inbound = link.last_outbound = link.last_keepalive = 1000.0
    link.last_proof = 0
    link.keepalive = 15.0 if mode == 'loss' else 360.0
    link.stale_time = link.keepalive * RNS.Link.STALE_FACTOR
    link.rtt = 1.0
    link.keepalive_timeout_factor = RNS.Link.KEEPALIVE_TIMEOUT_FACTOR
    link.initiator = True
    link._Link__track_phy_stats = True
    clock = {'now': 1000.0, 'keepalives': 0, 'closures': 0, 'deadline': 0, 'state_at_end': None}

    def send_keepalive():
        clock['keepalives'] += 1
        link.last_outbound = link.last_keepalive = clock['now']

    def closed():
        clock['closures'] += 1

    def sleep(seconds):
        clock['now'] += seconds
        clock['deadline'] += 1
        assert clock['deadline'] < 2000
        if mode == 'healthy':
            link.last_inbound = link.last_outbound = clock['now']
        limit = 3600 if mode == 'healthy' else 361 if mode == 'quiet' else 60
        if clock['now'] >= 1000 + limit and link.status != RNS.Link.CLOSED:
            clock['state_at_end'] = link.status
            link.status = RNS.Link.CLOSED

    link.send_keepalive = send_keepalive
    link.link_closed = closed
    link._Link__teardown_packet = lambda: None
    with patch.object(module, 'time', types.SimpleNamespace(time=lambda: clock['now'])), patch.object(module, 'sleep', sleep):
        link._Link__watchdog_job()
    if mode == 'loss':
        compatible = clock['closures'] == 1 and link.teardown_reason == RNS.Link.TIMEOUT and clock['now'] <= 1060
    else:
        compatible = clock['closures'] == 0 and clock['state_at_end'] == RNS.Link.ACTIVE
        if mode == 'quiet':
            compatible &= clock['keepalives'] == 1
    return {'name': 'official_watchdog_' + mode, 'compatible': bool(compatible), **clock}


parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
binary, output = Path(args.probe_local_file), Path(args.output)
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text(encoding='utf-8'))
before = {p: hashlib.sha256((root / p).read_bytes()).hexdigest() for p in manifest['source_sha256']}
assert before == manifest['source_sha256']
digest = hashlib.sha256(binary.read_bytes()).hexdigest()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
run = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
output.with_suffix('.native.log').write_text(run.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr, encoding='utf-8')
native = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert len(native) == 25
RNS.loglevel = RNS.LOG_ERROR
upstream = [upstream_control(mode) for mode in ('healthy', 'quiet', 'loss')]
after = {p: hashlib.sha256((root / p).read_bytes()).hexdigest() for p in before}
report = {'source_revision': args.source_revision, 'oracle': {'rns': importlib.metadata.version('rns')},
    'native_exit': run.returncode, 'compatible': sum(bool(c['compatible']) for c in native), 'total': len(native),
    'upstream_compatible': sum(c['compatible'] for c in upstream), 'upstream_total': len(upstream),
    'source_stable': before == after, 'binary_stable': digest == hashlib.sha256(binary.read_bytes()).hexdigest(),
    'probe_sha256': digest, 'source_manifest': manifest,
    'sanitizer_diagnostics_absent': not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    'scope': 'Complete actual ESP cull/close/keepalive and shared session/resource/receipt owners; virtual clock and packet/call/path/UI collaborators. Official watchdog controls cover healthy lifetime, maximum keepalive quietness and loss, without asserting identical polling latency. No physical call/audio/socket certification.',
    'cases': native, 'upstream_controls': upstream}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({k: report[k] for k in ('native_exit', 'compatible', 'total', 'upstream_compatible', 'upstream_total', 'source_stable', 'binary_stable', 'sanitizer_diagnostics_absent')}))
raise SystemExit(0 if run.returncode == 0 and report['compatible'] == 25 and report['upstream_compatible'] == 3 and before == after and report['binary_stable'] and report['sanitizer_diagnostics_absent'] else 1)
