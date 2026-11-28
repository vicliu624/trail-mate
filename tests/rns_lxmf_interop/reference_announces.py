"""Validate actual adapter scheduling assertions and resulting RNS announces."""
import argparse
import importlib.metadata
import json
from pathlib import Path
import subprocess

import RNS

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
RNS.loglevel = RNS.LOG_ERROR
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
result = subprocess.run(command, text=True, encoding='utf-8', errors='replace', capture_output=True)
Path(args.output).with_suffix('.stderr.log').write_text(result.stderr, encoding='utf-8')
assert result.returncode == 0, result.stderr
scenarios = []
for line in result.stdout.splitlines():
    if line.startswith('CASE '):
        scenarios.append({'name': line[5:], 'compatible': True, 'packets': []})
    elif line.startswith('PACKET '):
        _, interface, wire = line.split()
        packet = RNS.Packet(None, bytes.fromhex(wire))
        compatible = (packet.unpack() and packet.packet_type == RNS.Packet.ANNOUNCE
                      and RNS.Identity.validate_announce(packet))
        scenarios[-1]['packets'].append({'interface_id': int(interface), 'wire': wire, 'validated': bool(compatible)})
        scenarios[-1]['compatible'] &= bool(compatible)
assert len(scenarios) == 20
clean = not any(marker in result.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
report = {'source_revision': args.source_revision,
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'native_exit': result.returncode, 'compatible': sum(case['compatible'] for case in scenarios),
          'total': len(scenarios), 'sanitizer_clean': clean,
          'packet_count': sum(len(case['packets']) for case in scenarios),
          'scope': 'Actual ESP periodic/manual entry, per-purpose plan/scheduler, announce encoder, target collection, targeted interface dispatcher, TCP online-generation method and Auto peer/reconnect-generation blocks. OpenSSL signer and readiness/socket/radio acceptance are collaborators; no physical airtime, async connector, C6 transport, sleep controller or full configuration runtime certification.',
          'cases': scenarios}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('compatible', 'total', 'packet_count', 'native_exit', 'sanitizer_clean')}))
raise SystemExit(0 if clean and all(case['compatible'] for case in scenarios) else 1)
