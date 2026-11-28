"""Actual announcer and exclusive-call policy recovery with official wire validation."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess

import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
output = Path(args.output)
binary = Path(args.probe_local_file)
manifest = json.loads((binary.parent / 'generation_manifest.json').read_text(encoding='utf-8'))
before = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
native = subprocess.run(command, text=True, encoding='utf-8', errors='replace', capture_output=True)
output.with_suffix('.native.log').write_text(native.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(native.stderr, encoding='utf-8')
assert native.returncode == 0, native.stderr
RNS.loglevel = RNS.LOG_ERROR
cases = []
for line in native.stdout.splitlines():
    if line.startswith('CASE '):
        _, name, carrier, propagation, compatible, initial, restored, final, failed = line.split()
        cases.append({'name': name, 'carrier': carrier, 'propagation': bool(int(propagation)), 'policy_recovery_compatible': bool(int(compatible)),
                      'tcp_before_release': int(initial), 'tcp_after_release': int(restored),
                      'tcp_final': int(final), 'failed_attempts': int(failed), 'packets': []})
    elif line.startswith('PACKET '):
        _, interface, wire = line.split()
        packet = RNS.Packet(None, bytes.fromhex(wire))
        valid = bool(packet.unpack() and packet.packet_type == RNS.Packet.ANNOUNCE and RNS.Identity.validate_announce(packet))
        cases[-1]['packets'].append({'interface': int(interface), 'wire': wire, 'valid': valid})
assert len(cases) == 28
for case in cases:
    purposes = 3 if case['propagation'] else 2
    if case['name'] in ('always_writable_control', 'soft_call_writable_control'):
        expected = (purposes, purposes, purposes, 0)
    elif case['name'] in ('manual_cycle_after_block_control', 'periodic_cycle_after_block_control'):
        expected = (0, 0, purposes, 0)
    elif case['name'] == 'genuine_carrier_failure_stays_bounded':
        expected = (0, 0, 0, 15 if case['propagation'] else 9)
    else:
        expected = (0, purposes, purposes, 0)
    observed = tuple(case[key] for key in ('tcp_before_release', 'tcp_after_release', 'tcp_final', 'failed_attempts'))
    case['expected_counts'] = expected
    case['compatible'] = observed == expected and all(item['valid'] for item in case['packets'])
after = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in before}
report = {'source_revision': args.source_revision, 'head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
          'oracle': {'rns': importlib.metadata.version('rns')}, 'native_exit': native.returncode,
          'compatible': sum(item['compatible'] for item in cases), 'total': len(cases),
          'source_stable': before == after, 'binary_stable': binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(),
          'source_manifest': manifest, 'probe_sha256': binary_before,
          'sanitizer_diagnostics_absent': not any(word in native.stderr for word in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
          'scope': 'Actual maybeAnnounce/sendPendingAnnounces/sendAnnounce, scheduler/AnnouncePlan, target-generation/targeted dispatch and actual WiFi base_budget plus sendPacket budget guard. Exclusive/soft UI lease flags, readiness, OpenSSL signer, clock/RNG/store and final packet acceptance are collaborators; no full socket/service or hardware certification. HTTP/OTA policy inactive.',
          'cases': cases}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'binary_stable', 'sanitizer_diagnostics_absent')}))
for case in cases:
    print(case['carrier'], case['propagation'], case['name'], case['tcp_before_release'], case['tcp_after_release'], case['tcp_final'], 'PASS' if case['compatible'] else 'FAIL')
raise SystemExit(0 if report['compatible'] == 28 and before == after and report['binary_stable'] else 1)
