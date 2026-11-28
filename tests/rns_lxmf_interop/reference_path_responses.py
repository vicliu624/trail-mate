"""Official-wire scoped path responses and bounded attempt budgets."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import types
from unittest.mock import patch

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
build = binary.parent
manifest = json.loads((build / 'generation_manifest.json').read_text(encoding='utf-8'))
paths = list(manifest['source_sha256'])

def hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in paths}

before = hashes()
assert before == manifest['source_sha256']
binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
info = subprocess.run(command + ['--destinations'], text=True, encoding='utf-8', errors='replace', capture_output=True)
assert info.returncode == 0, info.stderr
delivery, propagation, call = map(bytes.fromhex, info.stdout.splitlines())
RNS.loglevel = RNS.LOG_ERROR
RNS.Transport.identity = RNS.Identity()
RNS.Transport.STAMP_PRS = False

def request(target, tag, legacy=False, tagless=False):
    emitted = []
    with patch.object(RNS.Packet, 'send', lambda packet: emitted.append(packet)):
        RNS.Transport.request_path(target, tag=tag)
    assert len(emitted) == 1
    packet = emitted[0]
    if legacy:
        packet.data = target + tag
    if tagless:
        packet.data = target
    packet.pack()
    if not tagless:
        parsed = RNS.Transport.parse_path_request(packet.data)
        assert parsed[0] == target and parsed[2] == tag
    return packet.raw

cases = []

def case(name, target=delivery, ingress=32, lora=0, tcp=1, auto=0, requests=1, expected=1,
         new_tags=False, legacy=False, interval=1, expected_handled=True, tagless=False):
    wires = [request(target, (index + 1 if new_tags else 1).to_bytes(16, 'big'), legacy, tagless) for index in range(requests)]
    cases.append({'name': name, 'target': target.hex(), 'ingress': ingress, 'lora': lora, 'tcp': tcp, 'auto': auto,
                  'expected_count': expected, 'expected_handled': expected_handled,
                  'wires': [wire.hex() for wire in wires], 'times': [1000 + index * interval for index in range(requests)]})

case('single_tcp_delivery_control')
case('single_lora_delivery_control', ingress=1, lora=1, tcp=0)
case('single_auto_delivery_control', ingress=16, tcp=0, auto=1)
case('single_tcp_propagation_control', target=propagation)
case('single_tcp_call_control', target=call)
case('lora_call_rejected_control', target=call, ingress=1, lora=1, tcp=0, expected=0)
case('unknown_destination_control', target=bytes.fromhex('abcd' * 8), lora=1, tcp=2, expected=0)
case('tagless_ignored_control', tagless=True, expected=0, expected_handled=False)
case('legacy_single_tcp_control', legacy=True)
case('tcp_response_crosses_to_lora_and_other_tcp', lora=1, tcp=2)
case('lora_response_crosses_to_tcp', ingress=1, lora=1, tcp=2)
case('tcp_response_crosses_to_other_tcp', tcp=2)
case('auto_response_crosses_to_other_peers', ingress=16, lora=1, tcp=1, auto=2)
case('call_response_crosses_to_other_tcp', target=call, lora=1, tcp=2)
case('propagation_response_crosses_to_lora', target=propagation, lora=1, tcp=2)
case('same_tag_lora_burst', ingress=1, lora=1, tcp=0, requests=8)
case('new_tag_lora_burst', ingress=1, lora=1, tcp=0, requests=8, new_tags=True)
case('same_tag_tcp_burst', requests=8)
case('independent_later_query_control', requests=2, new_tags=True, interval=20000, expected=2)
case('legacy_tcp_response_crosses_to_lora', legacy=True, lora=1, tcp=1)


case('new_tag_tcp_burst', requests=8, new_tags=True)
case('new_tag_auto_burst', ingress=16, tcp=0, auto=1, requests=8, new_tags=True)
case('tcp_cooldown_boundary', requests=3, new_tags=True, interval=500, expected=2)
case('later_lora_query', ingress=1, lora=1, tcp=0, requests=2, new_tags=True, interval=200000, expected=2)
case('independent_tcp_interfaces', tcp=2, requests=2, new_tags=True, expected=2)
cases[-1].update(request_interfaces=[32, 33], expected_interfaces=[32, 33])
case('independent_auto_peers', ingress=16, tcp=0, auto=2, requests=2, new_tags=True, expected=2)
cases[-1].update(request_interfaces=[16, 17], expected_interfaces=[16, 17])
case('independent_ip_and_radio_budget', lora=1, requests=2, new_tags=True, expected=2)
cases[-1].update(request_interfaces=[32, 1], expected_interfaces=[32, 1])
case('failed_send_consumes_budget_no_fallback', lora=1, tcp=2, requests=3, new_tags=True, expected=1)
cases[-1].update(times=[1000, 1001, 2000], send_accepted=[0, 1, 1])
case('different_aspects_share_interface_budget', requests=3, new_tags=True, expected=2)
cases[-1].update(times=[1000, 1001, 2000],
                 wires=[request(target, tag.to_bytes(16, 'big')).hex()
                        for target, tag in ((delivery, 1), (call, 2), (call, 3))])
case('lora_cooldown_wrap', ingress=1, lora=1, tcp=0, requests=3, new_tags=True, expected=2)
cases[-1].update(times=[4294966295, 4294966795, 199999])
case('invalid_ingress_has_no_broadcast_fallback', ingress=0, lora=1, tcp=2, expected=0)
case('unknown_ingress_has_no_broadcast_fallback', ingress=99, lora=1, tcp=2,
     expected=0, expected_handled=False)

payload = ''
for item in cases:
    payload += f"{item['name']} {item['ingress']} {item['lora']} {item['tcp']} {item['auto']} {len(item['wires'])} {item['ingress']} {item['expected_count']}\n"
    payload += ''.join(f"{now} {wire} {item.get('request_interfaces', [item['ingress']] * len(item['wires']))[index]} {item.get('send_accepted', [1] * len(item['wires']))[index]}\n"
                       for index, (now, wire) in enumerate(zip(item['times'], item['wires'])))
native = subprocess.run(command, input=payload, text=True, encoding='utf-8', errors='replace', capture_output=True)
output.with_suffix('.native.log').write_text(native.stdout, encoding='utf-8')
output.with_suffix('.stderr.log').write_text(info.stderr + native.stderr, encoding='utf-8')
assert native.returncode == 0, native.stderr
observations = []
for line in native.stdout.splitlines():
    if line.startswith('CASE '):
        _, name, expected_id, expected_count = line.split()
        observations.append({'name': name, 'requests': [], 'frames': []})
    elif line.startswith('REQUEST '):
        observations[-1]['requests'].append(line.split()[1])
    elif line.startswith('PACKET '):
        _, interface, raw = line.split()
        packet = RNS.Packet(None, bytes.fromhex(raw))
        valid = bool(packet.unpack() and packet.packet_type == RNS.Packet.ANNOUNCE and
                     packet.context == RNS.Packet.PATH_RESPONSE and RNS.Identity.validate_announce(packet))
        observations[-1]['frames'].append({'interface_id': int(interface), 'wire': raw, 'valid': valid})
    elif line.startswith('END '):
        observations[-1]['handled'] = bool(int(line.split()[1]))
assert len(observations) == len(cases)
for expected, actual in zip(cases, observations):
    assert expected['name'] == actual['name'] and expected['wires'] == actual['requests']
    expected['observed'] = actual
    expected['compatible'] = (actual['handled'] == expected['expected_handled'] and
                              len(actual['frames']) == expected['expected_count'] and
                              [frame['interface_id'] for frame in actual['frames']] ==
                              expected.get('expected_interfaces', [expected['ingress']] * expected['expected_count']) and
                              all(frame['valid'] for frame in actual['frames']))
RNS.Transport.STAMP_DESTINATIONS = False
oracle_identity = RNS.Identity()
with patch.object(RNS.Transport, 'register_destination', lambda destination: None):
    oracle_destination = RNS.Destination(oracle_identity, RNS.Destination.IN, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Transport.destinations_map[oracle_destination.hash] = oracle_destination
oracle_interface = types.SimpleNamespace(should_ingress_limit_pr=lambda: False, mode=1, recursive_prs=False)
oracle_emitted = []
with patch.object(RNS.Reticulum, 'transport_enabled', return_value=False), patch.object(RNS.Packet, 'send', lambda packet: oracle_emitted.append(packet)):
    RNS.Transport.path_request(oracle_destination.hash, False, oracle_interface, tag=bytes(range(16)))
assert len(oracle_emitted) == 1 and oracle_emitted[0].attached_interface is oracle_interface
oracle_emitted[0].pack()
oracle_packet = RNS.Packet(None, oracle_emitted[0].raw)
assert oracle_packet.unpack() and oracle_packet.context == RNS.Packet.PATH_RESPONSE and RNS.Identity.validate_announce(oracle_packet)
after = hashes()
report = {'source_revision': args.source_revision, 'revision': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
          'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
          'native_exit': native.returncode, 'compatible': sum(item['compatible'] for item in cases), 'total': len(cases),
          'source_and_binary_stable': before == after and binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(), 'probe_sha256': binary_before, 'sha256_before': before, 'sha256_after': after,
          'native_sanitizer_clean': not any(marker in info.stderr + native.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
          'official_local_response_uses_requesting_interface': True,
          'scope': 'Official current/legacy unstamped request wire and official local path_request/real Destination.announce requesting-interface control. Actual ESP request handler/local match/announcement/route/shared interface dispatch plus actual dispatcher duplicate-check/remember fragments and real PathManager. Carrier readiness, OpenSSL signer, clock/RNG and final socket/radio acceptance are collaborators. Eight same-interface new-tag queries in7ms require coalescing under F07; identical wire is filtered and later legitimate queries recover. Actual fixed-depth PathResponseBudget coalesces tags/aspects per ingress and consumes failed attempts. LoRa interval conservatively bounds two RNode fragments using the actual preamble, with at least20s and a10% estimated airtime class cap. No physical airtime, full dispatcher/socket ingest, stamp enforcement or exact upstream rate-threshold equivalence claim.',
          'cases': cases}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('compatible', 'total', 'native_exit', 'source_and_binary_stable', 'native_sanitizer_clean')}))
for item in cases:
    print(item['name'], [frame['interface_id'] for frame in item['observed']['frames']], 'PASS' if item['compatible'] else 'FAIL')
raise SystemExit(0 if all(item['compatible'] for item in cases) and before == after else 1)
