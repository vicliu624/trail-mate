"""Compile actual B bodies against the complete actual ESP class declaration.

Unlinked SDK/environment/helper callees are declarations, never accepting
implementations. The .su results describe these bodies only, not a firmware
whole-call-chain or physical high-water measurement.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--build', type=Path, required=True)
args = parser.parse_args()
root, build = args.root.resolve(), args.build.resolve()
abi = json.loads((build / 'abi/abi.json').read_text())
source = (root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp').read_text(encoding='utf-8')
constants = source[source.index('constexpr size_t kMaxPacketLen'):source.index('void formatHashPrefix')]
def method(name):
    matches = list(re.finditer(r'^((?=\S)[^\n{};=]*\bLxmfAdapter::' + name + r'\([^;{}]*?)\{', source, re.M))
    assert len(matches) == 1, name
    start, cursor = matches[0].start(), matches[0].end(); depth = 1
    while depth:
        depth += (source[cursor] == '{') - (source[cursor] == '}'); cursor += 1
    return source[start:cursor] + '\n'
extra_methods = ''.join(method(name) for name in ('ensureOutboundLinkSession', 'prepareLinkRequest', 'sendLinkRequest',
    'sendPathRequest', 'sendPathRequestForDestination', 'processRuntime'))
unit = build / 'abi/actual_b_stack.cpp'
unit.write_text('''#include <bits/stdc++.h>
#include <Curve25519.h>
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_call_profile.h"
#include "platform/ui/reticulum_network_work.h"
#include "platform/ui/reticulum_call_runtime.h"
#include "platform/ui/reticulum_network_config_runtime.h"
#include "platform/ui/reticulum_announce_clock.h"
#include "platform/ui/reticulum_network_stamp_store.h"
#include "sys/epoch_observation.h"
#include "chat/infra/lxmf/lxmf_announce_readiness.h"
#include "chat/infra/reticulum/network_stamp_link_wire.h"
#include "chat/infra/reticulum/network_stamp_config_binding.h"
uint32_t millis();
namespace chat::lxmf
{
namespace rtnet = ::platform::ui::reticulum_network_config;
namespace screen_runtime = ::platform::ui::screen;
struct SerialPort { size_t printf(const char*, ...); }; extern SerialPort Serial;
void fillRandomBytes(uint8_t*, size_t);
bool isZeroBytes(const uint8_t*, size_t);
bool hashesEqual(const uint8_t*, const uint8_t*, size_t);
bool isLoRaPath(const runtime::PathEntry*);
void formatHashPrefix(const uint8_t*, char*, size_t);
void formatHashHex(const uint8_t*, size_t, char*, size_t);
const char* localDestinationKindLabel(runtime::LocalDestinationKind);
void copyCString(char*, size_t, const char*);
void copyHash(uint8_t*, const uint8_t*, size_t);
void buildLinkSignallingBytes(uint16_t, uint8_t*);
bool computeLinkIdFromLinkRequest(const uint8_t*, size_t, const reticulum::ParsedPacket&, uint8_t*);
const char* txBearerName(const reticulum::interfaces::TxResult&);
''' + constants + '\n#include "../esp/network_egress_helpers.inc"\n#include "../esp/network_egress_actual.inc"\n' + extra_methods + '}\n', encoding='utf-8')
results = []
for target in ('s3', 'rv32'):
    header_command = next(item['command'] for item in abi['results'] if item['target'] == target and item['variant'] == 'current')
    sdk_command = next(item['command'] for item in abi['results'] if item['target'] == target and item['variant'] == 'runtime-current')
    includes = list(dict.fromkeys([item for item in sdk_command if item.startswith('-I')] + [item for item in header_command if item.startswith('-I')]))
    obj = build / f'abi/{target}-actual-b-stack.o'
    command = [header_command[0], '-std=gnu++17', '-Os', '-DESP_PLATFORM', '-fno-rtti', '-fno-exceptions',
               '-fstack-usage', *includes, '-c', str(unit), '-o', str(obj)]
    run = subprocess.run(command, capture_output=True)
    (build / f'abi/{target}-actual-b-stack.stdout.log').write_bytes(run.stdout)
    (build / f'abi/{target}-actual-b-stack.stderr.log').write_bytes(run.stderr)
    if run.returncode:
        print(run.stderr.decode(errors='replace')); raise SystemExit(run.returncode)
    usage = obj.with_suffix('.su')
    entries = []
    for line in usage.read_text().splitlines():
        fields = line.split('\t')
        if len(fields) == 3: entries.append({'function': fields[0], 'bytes': int(fields[1]), 'kind': fields[2]})
    results.append({'target': target, 'command': command, 'exit': 0,
                    'object_sha256': hashlib.sha256(obj.read_bytes()).hexdigest(),
                    'stack_usage_sha256': hashlib.sha256(usage.read_bytes()).hexdigest(), 'entries': entries})
(build / 'abi/stack.json').write_text(json.dumps({'scope': __doc__, 'results': results}, indent=2), encoding='utf-8')
print(json.dumps([{'target': item['target'], 'functions': len(item['entries']),
                  'max_frame': max(entry['bytes'] for entry in item['entries'])} for item in results]))
