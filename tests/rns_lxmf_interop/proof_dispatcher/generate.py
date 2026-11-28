from pathlib import Path
import hashlib
import json
import re
import subprocess
import sys

"""Extend the carrier proof fixture with the complete production dispatcher."""
root, output = map(Path, sys.argv[1:])
subprocess.run([sys.executable, str(root / 'tests/rns_lxmf_interop/proof_ingress/generate.py'), str(root), str(output)], check=True)
def replace(text, first, last, content):
    start = text.index(first)
    end = text.index(last, start)
    return text[:start] + content + text[end:]
def between(text, first, last):
    start = text.index(first)
    return text[start:text.index(last, start + len(first))]
fixture = (output / 'proof_fixture.inc').read_text()
fixture = '''#include "chat/infra/lxmf/lxmf_path_manager.h"
#include "chat/infra/lxmf/lxmf_packet_router.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_runtime_budget.h"
namespace platform::ui::reticulum_call {
bool current_link_id(uint8_t* id) { std::memset(id, 0x77, 16); return true; }
}
namespace chat::reticulum {
struct NativeGatewayDiscovery { static bool matches(const ParsedPacket&) { return false; } };
}
namespace chat::lxmf::runtime {
struct GeocachingDiscoveryBudget {
    static bool matchesApplications(const reticulum::ParsedPacket&, bool, bool, const RuntimeBudget&) { return false; }
};
}
''' + fixture
fixture = replace(fixture, '    enum class LocalDestinationKind', '    struct Identity', '''
    using LocalDestinationKind = runtime::LocalDestinationKind;
    using LinkState = runtime::LinkState;
    using LinkSession = runtime::LinkSession;
    using RuntimeBudget = runtime::RuntimeBudget;
    runtime::PathManager path_manager_;
''')
fixture = fixture.replace('void* findLinkSession(const uint8_t*) { return nullptr; }', '''LinkSession call_session_{};
    unsigned local_link_calls = 0, data_calls = 0, announce_calls = 0;
    LinkSession* findLinkSession(const uint8_t* hash) {
        return hash && (hash[0] == 0x77 || hash[0] == 0x78) ? &call_session_ : nullptr;
    }''')
fixture = fixture.replace('bool handleLocalLinkPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind) { return false; }',
                          'bool handleLocalLinkPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind) { ++local_link_calls; return true; }')
extra = '''
    runtime::ReticulumPacketRouter packet_router_;
    RxMeta active_rx_meta_{};
    bool has_active_rx_meta_ = false;
    reticulum::interfaces::InterfaceId active_ingress_interface_id_ = reticulum::interfaces::kInvalidInterfaceId;
    void* geocaching_announcement_handler_ = nullptr;
    struct Binding { bool announcement = false; } *track_delivery_binding_ = nullptr;
    struct Counter { bool consume(uint32_t) { return false; } } geocaching_discovery_budget_, gateway_discovery_;
    template <typename... Args> void noteRxSummary(Args...) {}
    bool isPublicDiscoveryPacket(const reticulum::ParsedPacket&) { return false; }
    bool isForegroundDiscoveryDestination(const uint8_t*) { return false; }
    bool shouldLogRxDetail(const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind, const RuntimeBudget&) { return false; }
    bool shouldDeferDiscoveryPacket(const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind, const RuntimeBudget&) { return false; }
    bool hasDeferredDiscoveryPacket(const uint8_t*) { return false; }
    bool enqueueDeferredDiscoveryPacket(const RxPacket&, const uint8_t*) { return false; }
    template <typename... Args> bool handleAnnouncePacket(Args...) { ++announce_calls; return true; }
    template <typename... Args> bool handleLinkRequestPacket(Args...) { return false; }
    template <typename... Args> bool handlePathRequestPacket(Args...) { return false; }
    template <typename... Args> bool handleCacheRequestPacket(Args...) { return false; }
    template <typename... Args> bool handleDataPacket(Args...) { ++data_calls; return true; }
    template <typename... Args> bool maybeForwardTransportPacket(Args...) { return false; }
    bool processOneRadioPacket(const RxPacket&, const RuntimeBudget&, bool);
'''
fixture = fixture.replace('    runtime::DeliveryAttemptLedger delivery_attempt_ledger_;', '    runtime::DeliveryAttemptLedger delivery_attempt_ledger_;\n' + extra)
fixture = fixture.replace('#include "proof_receipt_actual.inc"', '#include "proof_receipt_actual.inc"\n#include "dispatcher_actual.inc"')
(output / 'proof_fixture.inc').write_text(fixture)
adapter = (root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp').read_text()
packet_filter = re.findall(r'constexpr size_t kMaxPacketFilter = [0-9]+;', adapter)
assert len(packet_filter) == 1
fixture = fixture.replace('    runtime::ReticulumPacketRouter packet_router_;',
                          '    static ' + packet_filter[0] + '\n    runtime::ReticulumPacketRouter packet_router_;')
(output / 'proof_fixture.inc').write_text(fixture)
(output / 'dispatcher_actual.inc').write_text(between(adapter, 'bool LxmfAdapter::processOneRadioPacket(', 'bool LxmfAdapter::shouldDeferDiscoveryPacket('))
probe = (root / 'tests/rns_lxmf_interop/proof_ingress/proof_ingress_review.cpp').read_text()
probe = probe.replace('        chat::lxmf::LxmfAdapter adapter;', '''
        std::string secondary_hex, phase;
        input >> secondary_hex >> phase;
        platform::ui::reticulum_call::active = phase == "call";
        chat::lxmf::runtime::RuntimeBudgetInput policy;
        policy.call_realtime_active = phase == "call";
        policy.screen_sleeping = phase == "sleep";
        policy.screen_saver_active = phase == "saver";
        policy.nomad_request_active = phase == "nomad";
        const auto budget = chat::lxmf::runtime::makeRuntimeBudget(policy);
        chat::lxmf::LxmfAdapter adapter;''')
probe = probe.replace('            std::string second_hash_hex;\n            input >> second_hash_hex;\n            const auto second_hash = bytes(second_hash_hex);',
                      '            const auto second_hash = bytes(secondary_hex);')
probe = probe.replace('adapter.shouldProcessWifiIngressPacket(packet, {})', 'adapter.shouldProcessWifiIngressPacket(packet, budget)')
start = probe.index('            const bool handled = admitted && adapter.handleProofPacket(')
end = probe.index(';', start)
probe = probe[:start] + '''            const bool handled = adapter.processOneRadioPacket(received, budget, false);
            assert(!adapter.has_active_rx_meta_ && adapter.active_ingress_interface_id_ == chat::reticulum::interfaces::kInvalidInterfaceId)''' + probe[end:]
controls = '''
void callFilterControls()
{
    using namespace chat;
    platform::ui::reticulum_call::active = true;
    lxmf::runtime::RuntimeBudgetInput policy;
    policy.call_realtime_active = true;
    const auto budget = lxmf::runtime::makeRuntimeBudget(policy);
    for (auto kind : {InterfaceKind::LoRa, InterfaceKind::WifiGateway, InterfaceKind::Auto})
    {
        platform::ui::reticulum_call::active = true;
        for (unsigned control = 0; control < 7; ++control)
        {
            lxmf::LxmfAdapter adapter;
            RxPacket rx{};
            rx.interface_kind = kind;
            rx.interface_id = kind == InterfaceKind::LoRa ? 1 : kind == InterfaceKind::Auto ? 16 : 32;
            uint8_t destination[16];
            std::memset(destination, control == 0 ? 0x77 : control == 1 ? 0x78 : 0x66, sizeof(destination));
            const uint8_t payload[]{1, 2, 3};
            size_t size = sizeof(rx.data);
            if (control >= 5)
            {
                std::memset(destination, 0x77, sizeof(destination));
                uint8_t transport[16]{0x44};
                if (control == 6) std::memset(transport, 0x99, sizeof(transport));
                assert(reticulum::buildHeader2Packet(reticulum::PacketType::Data,
                    reticulum::DestinationType::Link, reticulum::PacketContext::None, false,
                    transport, destination, payload, sizeof(payload), rx.data, &size));
            }
            else if (control < 2)
            {
                assert(reticulum::buildHeader1Packet(reticulum::PacketType::Data,
                    reticulum::DestinationType::Link, reticulum::PacketContext::None, false,
                    destination, payload, sizeof(payload), rx.data, &size));
            }
            else
            {
                uint8_t packet_hash[32]{0x66}, public_key[32]{0x55}, transport[16]{0x44};
                if (control == 4)
                    adapter.delivery_attempt_ledger_.noteLinkPacketReceipt(packet_hash, destination, 99, 1, 4);
                else
                    adapter.delivery_attempt_ledger_.noteDirectPacketReceipt(packet_hash, destination, public_key, 99, 1, 4);
                if (control == 2)
                    assert(reticulum::buildHeader2Packet(reticulum::PacketType::Data,
                    reticulum::DestinationType::Single, reticulum::PacketContext::None, false,
                    transport, packet_hash, payload, sizeof(payload), rx.data, &size));
                else
                    assert(reticulum::buildHeader1Packet(reticulum::PacketType::Proof,
                        control == 3 ? reticulum::DestinationType::Group : reticulum::DestinationType::Single,
                        reticulum::PacketContext::None, false, packet_hash, payload, sizeof(payload), rx.data, &size));
            }
            rx.len = size;
            const bool handled = adapter.processOneRadioPacket(rx, budget, false);
            assert(handled == (control == 0 || control == 5));
            assert(adapter.local_link_calls == (control == 0 || control == 5 ? 1U : 0U));
            assert(adapter.data_calls == 0 && adapter.delivery_notifier_.count == 0);
            assert(!adapter.has_active_rx_meta_ && adapter.active_ingress_interface_id_ == reticulum::interfaces::kInvalidInterfaceId);
        }
        platform::ui::reticulum_call::active = false;
        lxmf::LxmfAdapter adapter;
        RxPacket rx{};
        rx.interface_kind = kind;
        uint8_t transport[16], destination[16]{0x55}, payload[]{1, 2, 3};
        std::memset(transport, 0x99, sizeof(transport));
        size_t size = sizeof(rx.data);
        assert(reticulum::buildHeader2Packet(reticulum::PacketType::Announce,
            reticulum::DestinationType::Single, reticulum::PacketContext::None, false,
            transport, destination, payload, sizeof(payload), rx.data, &size));
        rx.len = size;
        lxmf::runtime::RuntimeBudgetInput discovery;
        discovery.screen_sleeping = true;
        assert(adapter.processOneRadioPacket(rx, lxmf::runtime::makeRuntimeBudget(discovery), false));
        assert(adapter.announce_calls == 1 && adapter.delivery_notifier_.count == 0);
    }
}
'''
assert 'int main()\n{' in probe
probe = probe.replace('int main()\n{', controls + '\nint main()\n{\n    callFilterControls();')
(output / 'proof_dispatcher.cpp').write_text(probe)
manifest_path = output / 'generation_manifest.json'
manifest = json.loads(manifest_path.read_text())
extra_sources = [
    'modules/core_chat/include/chat/infra/lxmf/lxmf_packet_router.h',
    'modules/core_chat/src/infra/lxmf/lxmf_packet_router.cpp',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_path_manager.h',
    'modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_runtime_budget.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_runtime_budget.cpp',
    'tests/rns_lxmf_interop/proof_dispatcher/generate.py',
    'tests/rns_lxmf_interop/proof_dispatcher/CMakeLists.txt',
    'tests/rns_lxmf_interop/proof_ingress/proof_ingress_review.cpp',
    'tests/rns_lxmf_interop/reference_proof_dispatcher.py',
]
for name in extra_sources:
    manifest['source_sha256'][name] = hashlib.sha256((root / name).read_bytes()).hexdigest()
manifest['generated_sha256'] = {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                                for path in output.iterdir() if path.suffix == '.inc' or path.name == 'proof_dispatcher.cpp'}
manifest_path.write_text(json.dumps(manifest, indent=2))
