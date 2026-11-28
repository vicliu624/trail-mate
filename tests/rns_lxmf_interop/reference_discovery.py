"""Check actual path-request carrier choices against official RNS wire parsing."""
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
native = subprocess.run(command, text=True, encoding='utf-8', errors='replace', capture_output=True)
Path(args.output).with_suffix('.stderr.log').write_text(native.stderr, encoding='utf-8')
assert native.returncode == 0, native.stdout + native.stderr
request_destination = RNS.Destination(None, RNS.Destination.OUT, RNS.Destination.PLAIN,
                                      RNS.Transport.APP_NAME, 'path', 'request')
target = bytes.fromhex('112233' + '00' * 13)
cases = []
for line in native.stdout.splitlines():
    fields = line.split()
    if not fields:
        continue
    if fields[0] == 'CASE':
        _, name, returned, lora, wifi, pending, compatible = fields
        cases.append({'name': name, 'returned': returned == '1', 'lora': int(lora), 'wifi': int(wifi),
                      'pending': pending == '1', 'routing_compatible': compatible == '1', 'packets': []})
    elif fields[0] == 'PACKET':
        _, carrier, wire_hex = fields
        packet = RNS.Packet(None, bytes.fromhex(wire_hex))
        unpacked = packet.unpack()
        # The current queued PR path includes the local transport identity;
        # the explicit legacy route control still has its original no-ID form.
        transport = None if cases[-1]['name'] == 'explicit_wifi_only_route_control' else bytes([1]) + bytes(15)
        expected = target + (transport or b'') + bytes([0x44]) * 16
        valid = (unpacked and packet.packet_type == RNS.Packet.DATA
                 and packet.destination_type == RNS.Destination.PLAIN
                 and packet.destination_hash == request_destination.hash
                 and packet.context == RNS.Packet.NONE and packet.data == expected
                 and RNS.Transport.parse_path_request(packet.data) == (target, transport, bytes([0x44]) * 16, None))
        cases[-1]['packets'].append({'carrier': int(carrier), 'wire': wire_hex, 'upstream_wire_valid': bool(valid)})
assert len(cases) == 15, cases
for case in cases:
    case['compatible'] = case['routing_compatible'] and all(packet['upstream_wire_valid'] for packet in case['packets'])
clean = not any(marker in native.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
report = {'source_revision': args.source_revision,
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'native_exit': native.returncode, 'compatible': sum(case['compatible'] for case in cases),
          'total': len(cases), 'sanitizer_clean': clean,
          'scope': 'Actual ESP path request entries/routing and shared PathManager, transport and wire builder. Readiness, carrier acceptance and tag randomness are collaborators. Pasted-address UI, verified announce/author recall, subsequent delivery and hardware remain separate gates.',
          'cases': cases}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'sanitizer_clean')}))
raise SystemExit(0 if clean and all(case['compatible'] for case in cases) else 1)
