"""Extract actual path-response entry and outbound interface dispatch."""
import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
adapter_path = root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
interfaces_path = root / 'platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp'
fixture_path = root / 'tests/rns_lxmf_interop/announce/announce_probe.cpp'
adapter, interfaces = [path.read_text(encoding='utf-8') for path in (adapter_path, interfaces_path)]

def method(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'

prefix = fixture_path.read_text(encoding='utf-8').split('int main()')[0]
prefix = '#include "chat/infra/lxmf/lxmf_path_response_budget.h"\n#include "chat/infra/lxmf/lxmf_path_manager.h"\n#include "chat/infra/reticulum/path_request_wire.h"\n#include "chat/infra/reticulum/network_stamp_ingress.h"\n#include <sstream>\n' + prefix
prefix = prefix.replace('bool reachedRequiredInterfaces() const', 'bool sent() const { return sent_count != 0; }\n    bool reachedRequiredInterfaces() const')
prefix = prefix.replace('size_t size, const uint8_t*, bool)', 'size_t size, const uint8_t* = nullptr, bool = false)')
prefix = prefix.replace('    Peer* upsertPeer', '''    bool sendPacket(const uint8_t* data, size_t size, const uint8_t* = nullptr, bool = false)
    {
        bool sent = false;
        for (const auto& peer : peers_) if (peer.active) sent |= capture(peer.interface_id, data, size);
        return sent;
    }
    Peer* upsertPeer''')
old = '''    bool sendPacketWifiOnly(const uint8_t*, size_t)
    {
        assert(false && "Unexpected broadcast Wi-Fi path");
        return false;
    }'''
assert prefix.count(old) == 1
prefix = prefix.replace(old, '''    bool hasConfiguredIpInterface() const { return tcp_count_ || auto_.peerCount(); }
    bool isInterfaceSelected(InterfaceId) const;
    bool sendPacket(const uint8_t*, size_t);
    bool sendPacketWifiOnly(const uint8_t*, size_t, const uint8_t* = nullptr, bool = false, InterfaceId = 0);''')
dispatch = 'const char* txBearerName(const TxResult&) { return "review"; }\n'
dispatch += method(interfaces, 'bool ReticulumInterfaceSet::isInterfaceSelected(')
dispatch += method(interfaces, 'bool ReticulumInterfaceSet::sendPacket(')
dispatch += method(interfaces, 'bool ReticulumInterfaceSet::sendPacketWifiOnly(')
prefix = prefix.replace('#include "targets.inc"', '#include "targets.inc"\n' + dispatch)
prefix = prefix.replace('constexpr uint32_t kPropagationTransferLimitKb', 'constexpr uint32_t kPathTtlMs = 3600000;\nconstexpr size_t kPathRequestTagSize = 16;\nconstexpr uint32_t kPropagationTransferLimitKb')
helpers = ''.join(method(adapter, signature) for signature in (
    'void formatHashPrefix(', 'bool hashesEqual('))
prefix = prefix.replace('void fillRandomBytes(', helpers + '\nvoid fillRandomBytes(')
prefix = prefix.replace('void combinedPublicKey(uint8_t* out)', 'void combinedPublicKey(uint8_t* out) const')
prefix = prefix.replace('void localDestinationHash(LocalDestinationKind kind, uint8_t* out)', 'void localDestinationHash(LocalDestinationKind kind, uint8_t* out) const')
prefix = prefix.replace('uint8_t announce_tx_signed[500]{}, announce_tx_payload[500]{}, announce_tx_packet[500]{};',
                        'uint8_t announce_tx_signed[500]{}, announce_tx_payload[500]{}, announce_tx_packet[500]{}, routed_packet[500]{};')
old_route = '''    bool routeAndSendPacket(const uint8_t*, size_t, bool)
    {
        assert(false && "Unexpected broadcast path");
        return false;
    }'''
assert prefix.count(old_route) == 1
prefix = prefix.replace(old_route, '''    using PathEntry = runtime::PathEntry;
    runtime::PathManager path_manager_;
    struct IngressOwner
    {
        reticulum::NetworkStampIngress ingress;
        reticulum::NetworkStampIngress& networkStampIngress() { return ingress; }
    } announce_ingestor_;
    reticulum::interfaces::InterfaceId active_ingress_interface_id_ = 0;
    bool routeAndSendPacket(const uint8_t*, size_t, bool, bool = false);
    bool isLocalDestinationHash(const uint8_t*, LocalDestinationKind*) const;
    void pathRequestDestinationHash(uint8_t*);
    template <typename... Args> void noteRxSummary(Args...) {}
    bool dispatchPathRequest(const uint8_t*, size_t);
    bool handlePathRequestPacket(const reticulum::ParsedPacket&);''')
prefix = prefix.replace('bool sendAnnounce(LocalDestinationKind, reticulum::PacketContext, reticulum::interfaces::InterfaceId);',
                        'bool sendAnnounce(LocalDestinationKind, reticulum::PacketContext, reticulum::interfaces::InterfaceId = 0);')
actual = ''.join(method(adapter, signature) for signature in (
    'bool LxmfAdapter::handlePathRequestPacket(', 'bool LxmfAdapter::routeAndSendPacket(',
    'bool LxmfAdapter::isLocalDestinationHash(', 'void LxmfAdapter::pathRequestDestinationHash('))
entry = adapter[adapter.index('bool LxmfAdapter::processOneRadioPacket('):]
duplicate = method(entry, '    if (path_manager_.isDuplicatePacket(packet_hash)')
remember = '    path_manager_.rememberPacket(packet_hash, millis(), kMaxPacketFilter);'
assert remember in entry
filter_constant = adapter[adapter.index('constexpr size_t kMaxPacketFilter'):]
filter_constant = filter_constant[:filter_constant.index(';') + 1]
actual += filter_constant + '\n'
actual += '''bool LxmfAdapter::dispatchPathRequest(const uint8_t* raw, size_t size)
{
    reticulum::ParsedPacket parsed;
    if (!reticulum::parsePacket(raw, size, &parsed)) return false;
    const bool geocaching_path_response = false, deferred_replay = false;
    const bool ingress_wifi = active_ingress_interface_id_ != reticulum::interfaces::kLoRaInterfaceId;
    char dest_hash[12] = {};
    uint8_t packet_hash[reticulum::kFullHashSize];
    reticulum::computePacketHash(raw, size, packet_hash);
'''
actual += duplicate + remember + '\n    return handlePathRequestPacket(parsed);\n}\n'
prefix = prefix.replace('#include "send.inc"', '#include "send.inc"\n' + actual)
main = r'''
void hex(const uint8_t* data, size_t size)
{
    for (size_t index = 0; index < size; ++index) std::printf("%02x", data[index]);
}
std::vector<uint8_t> unhex(const std::string& text)
{
    assert(text.size() % 2 == 0);
    std::vector<uint8_t> result;
    for (size_t index = 0; index < text.size(); index += 2)
        result.push_back(static_cast<uint8_t>(std::stoul(text.substr(index, 2), nullptr, 16)));
    return result;
}
int main(int argc, char** argv)
{
    chat::lxmf::rtnet::configuration.propagation.service_enabled = true;
    if (argc == 2 && std::string(argv[1]) == "--destinations")
    {
        Adapter instance;
        for (auto kind : {Adapter::LocalDestinationKind::Delivery, Adapter::LocalDestinationKind::Propagation,
                          Adapter::LocalDestinationKind::CallAudio})
        {
            uint8_t target[16];
            instance.localDestinationHash(kind, target);
            hex(target, 16); std::puts("");
        }
        return 0;
    }
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string name;
        unsigned ingress, lora, tcp_count, auto_count, request_count, expected_id, expected_count;
        assert(input >> name >> ingress >> lora >> tcp_count >> auto_count >> request_count >> expected_id >> expected_count);
        assert(tcp_count <= 4 && auto_count <= 2 && request_count <= 16);
        Adapter instance;
        auto& interfaces = instance.interfaces_;
        interfaces.lora_selected = lora;
        interfaces.lora_.ready = lora;
        interfaces.wifi_selected = tcp_count || auto_count;
        interfaces.tcp_count_ = tcp_count;
        for (unsigned index = 0; index < tcp_count; ++index)
        {
            interfaces.tcp_[index].id = 32 + index;
            interfaces.tcp_[index].socket_online_ = true;
        }
        for (unsigned index = 0; index < auto_count; ++index)
        {
            interfaces.auto_.peers_[index].active = true;
            interfaces.auto_.peers_[index].interface_id = 16 + index;
            interfaces.auto_.peers_[index].address[0] = index + 1;
        }
        instance.active_ingress_interface_id_ = ingress;
        transmissions.clear();
        bool handled = false;
        std::cout << "CASE " << name << ' ' << expected_id << ' ' << expected_count << '\n';
        for (unsigned index = 0; index < request_count; ++index)
        {
            assert(std::getline(std::cin, line));
            std::istringstream request(line);
            std::string wire;
            assert(request >> clock_ms >> wire);
            assert(sys::observe_system_epoch(sys::EpochSource::Manual, sys::epoch_seconds_now()));
            unsigned request_interface, send_accepted;
            assert(request >> request_interface >> send_accepted);
            instance.active_ingress_interface_id_ = request_interface;
            accept_io = send_accepted != 0;
            const auto raw = unhex(wire);
            chat::reticulum::ParsedPacket parsed;
            assert(chat::reticulum::parsePacket(raw.data(), raw.size(), &parsed));
            std::cout << "REQUEST " << wire << '\n';
            handled |= instance.dispatchPathRequest(raw.data(), raw.size());
        }
        for (const auto& tx : transmissions)
        {
            std::cout << "PACKET " << unsigned(tx.interface_id) << ' ';
            hex(tx.wire.data(), tx.wire.size()); std::puts("");
        }
        std::cout << "END " << handled << '\n';
    }
}
'''
generated = prefix + main
(build / 'path_response.cpp').write_text(generated, encoding='utf-8')
paths = [adapter_path, interfaces_path, fixture_path, Path(__file__), Path(__file__).with_name('CMakeLists.txt')]
paths += [root / name for name in (
    'tests/rns_lxmf_interop/announce/CMakeLists.txt',
    'tests/rns_lxmf_interop/announce/clock_store_fixture.h',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp',
    'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
    'modules/core_chat/src/infra/reticulum/path_request_wire.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_wire.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_path_response_budget.h',
    'modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp',
    'tests/rns_lxmf_interop/reference_path_responses.py')]
manifest = {'source_sha256': {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths},
            'generated_sha256': hashlib.sha256(generated.encode()).hexdigest()}
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
