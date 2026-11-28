"""Cross-compile actual declarations; no firmware build or device action."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--build', type=Path, required=True)
parser.add_argument('--s3-compiler', type=Path, required=True)
parser.add_argument('--rv-compiler', type=Path, required=True)
parser.add_argument('--crypto', type=Path, required=True)
parser.add_argument('--mbedtls', type=Path, required=True)
parser.add_argument('--sdk', type=Path)
parser.add_argument('--baseline-call', type=Path)
args = parser.parse_args()
root, build = args.root.resolve(), args.build.resolve()
build.mkdir(parents=True, exist_ok=True)
fakes = build / 'fakes'
(fakes / 'board').mkdir(parents=True, exist_ok=True)
(fakes / 'board/LoraBoard.h').write_text('#pragma once\nclass LoraBoard;\n')
(fakes / 'esp_heap_caps.h').write_text('#pragma once\n#include <cstddef>\n#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\n#define MALLOC_CAP_INTERNAL 4\nvoid* heap_caps_malloc(std::size_t,unsigned);\nvoid* heap_caps_calloc(std::size_t,std::size_t,unsigned);\nvoid heap_caps_free(void*);\n')
header_path = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h'
header = (root / header_path).read_text(encoding='utf-8')
first = header.index('    reticulum::NetworkStampEgress network_stamp_egress_;')
last = header.index('    runtime::DeferredDiscoveryQueue deferred_discovery_;', first)
fields = header[first:last]
baseline = build / 'without-b' / Path(header_path).relative_to('platform/esp/arduino_common/include')
baseline.parent.mkdir(parents=True, exist_ok=True)
baseline.write_text(header[:first] + header[last:], encoding='utf-8')
layout = build / 'layout.cpp'
layout.write_text('''#include <bits/stdc++.h>
#define private public
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h"
#undef private
#include "platform/ui/reticulum_call_runtime.h"
extern "C" const unsigned network_b_layout[] = {
sizeof(chat::lxmf::LxmfAdapter),
sizeof(chat::reticulum::NetworkStampEgress),
sizeof(chat::reticulum::NetworkStampJobs),
sizeof(chat::lxmf::runtime::AnnounceIngestor),
sizeof(chat::reticulum::NetworkStampIngress),
sizeof(chat::reticulum::ReticulumNetworkConfig),
sizeof(platform::ui::reticulum_call::Snapshot),
sizeof(platform::ui::reticulum_call::CallPreparation),
sizeof(chat::lxmf::runtime::DeferredLinkPayload)
};
''', encoding='utf-8')
keys = ('actual_adapter', 'egress_owner_including_jobs', 'jobs_already_in_owner', 'actual_ingestor',
        'ingress_already_in_ingestor', 'domain_config', 'call_snapshot', 'call_preparation', 'existing_deferred_payload')

def values(path, fields=keys, symbol_name=b'network_b_layout'):
    data = path.read_bytes()
    assert data[:6] == b'\x7fELF\x01\x01'
    offset = struct.unpack_from('<I', data, 32)[0]
    entry, count = struct.unpack_from('<HH', data, 46)
    sections = [struct.unpack_from('<10I', data, offset + i * entry) for i in range(count)]
    for section in sections:
        if section[1] != 2:
            continue
        strings = sections[section[6]]
        table = data[strings[4]:strings[4] + strings[5]]
        for at in range(section[4], section[4] + section[5], section[9]):
            symbol, value, size, _, _, index = struct.unpack_from('<IIIBBH', data, at)
            if table[symbol:].split(b'\0', 1)[0] == symbol_name:
                assert size == len(fields) * 4
                return dict(zip(fields, struct.unpack_from('<' + str(len(fields)) + 'I', data, sections[index][4] + value - sections[index][3])))
    raise AssertionError('missing actual layout symbol')

results = []
for name, compiler in (('s3', args.s3_compiler), ('rv32', args.rv_compiler)):
    sizes = {}
    for variant in ('current', 'without-b'):
        obj = build / f'{name}-{variant}.o'
        includes = [fakes]
        if variant == 'without-b':
            includes.append(build / 'without-b')
        includes += list((root / 'modules').glob('*/include'))
        includes += [root / 'modules/core_chat/generated', root / 'modules/core_chat/third_party/nanopb',
                     root / 'platform/esp/arduino_common/include', root / 'platform/esp/common/include', args.crypto, args.mbedtls]
        command = [str(compiler), '-std=gnu++17', '-DESP_PLATFORM', '-fno-rtti',
                   *['-I' + str(path) for path in includes], '-c', str(layout), '-o', str(obj)]
        run = subprocess.run(command, capture_output=True)
        (build / f'{name}-{variant}.stdout.log').write_bytes(run.stdout)
        (build / f'{name}-{variant}.stderr.log').write_bytes(run.stderr)
        if run.returncode:
            print(run.stderr.decode(errors='replace'))
            raise SystemExit(run.returncode)
        sizes[variant] = values(obj)
        results.append({'target': name, 'variant': variant, 'command': command, 'exit': run.returncode,
                        'compiler_sha256': hashlib.sha256(compiler.read_bytes()).hexdigest(),
                        'object_sha256': hashlib.sha256(obj.read_bytes()).hexdigest(), 'bytes': sizes[variant]})
    results[-1]['B_containing_adapter_delta'] = sizes['current']['actual_adapter'] - sizes['without-b']['actual_adapter']
if args.sdk and args.baseline_call:
    for name, compiler, target in (('s3', args.s3_compiler, 'esp32s3'), ('rv32', args.rv_compiler, 'esp32c3')):
        target_sdk = args.sdk.resolve() / target
        sdk_includes = sorted(path for path in target_sdk.rglob('include') if path.is_dir())
        sdk_includes += sorted(path for path in target_sdk.rglob('platform_include') if path.is_dir())
        sdk_includes.append(target_sdk / 'include/esp_hw_support/include/soc')
        sdk_includes += sorted(path.parent for path in target_sdk.rglob('FreeRTOSConfig.h'))
        sdk_includes += [target_sdk / 'qio_qspi/include']
        for variant in ('current', 'baseline'):
            implementation = root / 'modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp' if variant == 'current' else args.baseline_call.resolve() / 'reticulum_call_runtime.cpp'
            unit = build / f'{name}-runtime-{variant}.cpp'
            unit.write_text('#include "' + implementation.as_posix() + '"\n#include "platform/ui/reticulum_network_work.h"\n'
                'extern "C" const unsigned runtime_layout[] = {sizeof(platform::ui::reticulum_call::RuntimeState),'
                'sizeof(platform::ui::reticulum_call::Snapshot),sizeof(platform::ui::reticulum_call::AudioQueues),'
                'sizeof(platform::ui::reticulum_network_work::State),portTICK_PERIOD_MS};\n', encoding='utf-8')
            obj = unit.with_suffix('.o')
            includes = [target_sdk / 'include/heap/include', fakes]
            if variant == 'baseline': includes.append(args.baseline_call.resolve() / 'include')
            includes += [root / 'modules/core_sys/include', *sdk_includes]
            command = [str(compiler), '-std=gnu++17', '-DESP_PLATFORM', '-fno-rtti',
                       *['-I' + str(path) for path in includes], '-c', str(unit), '-o', str(obj)]
            run = subprocess.run(command, capture_output=True)
            unit.with_suffix('.stdout.log').write_bytes(run.stdout); unit.with_suffix('.stderr.log').write_bytes(run.stderr)
            if run.returncode:
                print(run.stderr.decode(errors='replace')); raise SystemExit(run.returncode)
            results.append({'target': name, 'variant': 'runtime-' + variant, 'command': command, 'exit': 0,
                'object_sha256': hashlib.sha256(obj.read_bytes()).hexdigest(),
                'bytes': values(obj, ('runtime_state', 'snapshot', 'existing_audio_queues', 'work_wake_state', 'tick_period_ms'), b'runtime_layout')})
receipt = {'scope': 'Actual cross-compiled declarations. without-b removes only exact B private field block from current header; all other owner declarations stay identical. No total aggregate, peak stack, heap or physical timing acceptance.',
           'actual_header_sha256': hashlib.sha256((root / header_path).read_bytes()).hexdigest(),
           'B_field_block_sha256': hashlib.sha256(fields.encode()).hexdigest(), 'results': results}
(build / 'abi.json').write_text(json.dumps(receipt, indent=2), encoding='utf-8')
print(json.dumps([{'target': item['target'], 'variant': item['variant'], 'bytes': item['bytes'],
                   'B_containing_adapter_delta': item.get('B_containing_adapter_delta')} for item in results], indent=2))
