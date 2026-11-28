"""Actual ESP clock selection/emission, real Linux emission and durable store."""
from pathlib import Path
import hashlib
import json
import re
import sys

root, output = map(Path, sys.argv[1:])
adapter_path = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
adapter = (root / adapter_path).read_text(encoding='utf-8')
method = adapter[adapter.index('uint32_t LxmfAdapter::currentTimestampSeconds() const'):]
method = method[:method.index('const char* LxmfAdapter::effectiveDisplayName() const')]
fixture_path = 'tests/rns_lxmf_interop/announce/announce_probe.cpp'
prefix = (root / fixture_path).read_text(encoding='utf-8').split('int main()')[0]
prefix = prefix.replace('#include "clock_store_fixture.h"', '#include "platform/ui/reticulum_announce_clock.h"')
constant = 'uint64_t currentTimestampSeconds() { return 1794441600; }'
assert prefix.count(constant) == 1
prefix = prefix.replace(constant, '')
prefix = prefix.replace('    using LocalDestinationKind = runtime::LocalDestinationKind;',
                        '    uint32_t currentTimestampSeconds() const;\n    using LocalDestinationKind = runtime::LocalDestinationKind;')
prefix = prefix.replace('#include "send.inc"', '#include "send.inc"\n' + method)
random = '    std::memset(bytes, 0x44, size);'
assert prefix.count(random) == 1
prefix = prefix.replace(random, '    assert(RAND_bytes(bytes, size) == 1);')
includes = '''#define TRAIL_MATE_TEST_CLOCK_PROVIDER 1
#include "chat/time_utils.h"
#include "chat/linux_reticulum_announce.h"
#include "platform/linux/runtime_paths.h"
#include "platform/linux/settings_reset_storage.h"
#include <cstdlib>
#include <memory>
#include <openssl/rand.h>
#include <sqlite3.h>
uint32_t epoch_clock_s = 0;
extern uint32_t clock_ms;
namespace sys {
uint32_t epoch_seconds_now() { return epoch_clock_s; }
uint32_t millis_now() { return clock_ms; }
}
'''
generated = includes + prefix + (Path(__file__).with_name('main.inc')).read_text(encoding='utf-8')
(output / 'announce_clock.cpp').write_text(generated, encoding='utf-8')
paths = [adapter_path, fixture_path,
         'tests/rns_lxmf_interop/announce/CMakeLists.txt',
         'tests/rns_lxmf_interop/announce_clock/CMakeLists.txt',
         'tests/rns_lxmf_interop/announce_clock/generate.py',
         'tests/rns_lxmf_interop/announce_clock/main.inc',
         'tests/rns_lxmf_interop/reference_announce_clock.py',
         'modules/core_sys/include/platform/ui/reticulum_announce_clock.h',
         'platform/linux/common/src/chat/linux_reticulum_announce.cpp',
         'platform/linux/common/src/mesh/linux_reticulum_identity.cpp',
         'platform/linux/common/src/platform/ui/settings_store.cpp',
         'platform/linux/common/src/platform/linux/runtime_paths.cpp',
         'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp',
         'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
         'modules/core_chat/src/infra/lxmf/lxmf_wire.cpp']
include_roots = [root / name for name in ('modules/core_chat/include', 'modules/core_sys/include',
                 'platform/linux/common/include', 'platform/esp/arduino_common/include')]
include_roots += [output, output.parent / 'announce']
pending = [root / name for name in paths] + [output / 'announce_clock.cpp']
seen, generated_files = set(), {}
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    if path.is_relative_to(output.parent.resolve()):
        generated_files[path.relative_to(output.parent.resolve()).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    else:
        paths.append(path.relative_to(root.resolve()).as_posix())
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.MULTILINE):
        for directory in (path.parent, *include_roots):
            candidate = directory / include
            if candidate.is_file():
                pending.append(candidate)
                break
source_hashes = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sorted(set(paths))}
(output / 'source_dependencies.cmake').write_text('set(CLOCK_PROBE_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in source_hashes) + ')\n', encoding='utf-8')
(output / 'generation_manifest.json').write_text(json.dumps({
    'source_sha256': source_hashes,
    'generated_files_sha256': generated_files,
    'generated_sha256': hashlib.sha256(generated.encode()).hexdigest()}, indent=2), encoding='utf-8')
