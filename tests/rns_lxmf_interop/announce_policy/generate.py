import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
policy_path = root / 'platform/esp/arduino_common/src/platform_ui_wifi_access_runtime.cpp'
interfaces_path = root / 'platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp'
fixture_path = root / 'tests/rns_lxmf_interop/announce/announce_probe.cpp'
policy, interfaces = [path.read_text(encoding='utf-8') for path in (policy_path, interfaces_path)]
start = policy.index('TrafficBudget base_budget(')
end = policy.index('\n} // namespace', start)
base = policy[start:end]
start = interfaces.index('    const auto budget = platform::ui::wifi_access::traffic_budget(', interfaces.index('bool WifiGatewayReticulumInterface::sendPacket('))
end = interfaces.index('    // Put the packet in the upper half', start)
guard = interfaces[start:end]
auto_start = interfaces.index('    const auto budget = platform::ui::wifi_access::traffic_budget(', interfaces.index('bool AutoReticulumInterface::sendPacketOn('))
auto_end = interfaces.index('    }', auto_start) + len('    }\n')
assert interfaces[auto_start:auto_end].strip() == guard.strip(), 'TCP and Auto policy guards diverged'
prefix = fixture_path.read_text(encoding='utf-8').split('int main()')[0]
prefix = prefix.replace('size_t size, const uint8_t*, bool)', 'size_t size, const uint8_t* call_link_id, bool call_admission_control)')
assert prefix.count('        return capture(id, data, size);') == 1
prefix = prefix.replace('        return capture(id, data, size);', guard + '        return capture(id, data, size);')
auto_send = 'bool sendPacketOn(InterfaceId id, const uint8_t* data, size_t size, const uint8_t* call_link_id, bool call_admission_control) { return capture(id, data, size); }'
assert prefix.count(auto_send) == 1
prefix = prefix.replace(auto_send, 'bool sendPacketOn(InterfaceId id, const uint8_t* data, size_t size, const uint8_t* call_link_id, bool call_admission_control) {\n' + guard + 'return capture(id, data, size); }')
prelude = '''#define TRAIL_MATE_TEST_REAL_WIFI_POLICY 1
#include "platform/ui/wifi_access_runtime.h"
#include <cstring>
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
namespace platform::ui::wifi_access {
bool preempt = false, exclusive = false;
int s_lock = 0;
bool call_soft_preempt_active_locked() { return preempt; }
bool call_exclusive_active_locked() { return exclusive; }
bool link_is_empty(const uint8_t* id) {
    if (!id) return true;
    uint8_t bits = 0; for (unsigned i=0; i<16; ++i) bits |= id[i]; return !bits;
}
bool call_link_matches_locked(const uint8_t* id) { return id && id[0] == 0x77; }
''' + base + '''
TrafficBudget traffic_budget(Client client, Priority, const uint8_t* id, AccessKind kind) {
    return base_budget(client, ScreenPhase::ScreenOn, id, kind);
}
}
'''
generated = prelude + prefix + Path(__file__).with_name('main.inc').read_text(encoding='utf-8')
(build / 'announce_policy.cpp').write_text(generated, encoding='utf-8')
paths = [policy_path, interfaces_path, fixture_path, Path(__file__), Path(__file__).with_name('main.inc'), Path(__file__).with_name('CMakeLists.txt')]
paths += [root / name for name in (
    'modules/core_sys/include/platform/ui/wifi_access_runtime.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_announce_plan.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp',
    'tests/rns_lxmf_interop/announce/CMakeLists.txt',
    'tests/rns_lxmf_interop/announce/clock_store_fixture.h',
    'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_wire.cpp',
    'modules/core_sys/include/platform/ui/reticulum_announce_clock.h',
    'tests/rns_lxmf_interop/reference_announce_policy.py')]
manifest = {'source_sha256': {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths},
            'generated_sha256': hashlib.sha256(generated.encode()).hexdigest()}
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
