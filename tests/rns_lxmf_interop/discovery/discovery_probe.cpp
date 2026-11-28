#include "chat/domain/reticulum_network_stamp_config.h"
#include "chat/infra/lxmf/lxmf_destination_registry.h"
#include "chat/infra/lxmf/lxmf_path_manager.h"
#include "chat/infra/reticulum/network_stamp_egress.h"
#include "chat/infra/reticulum/path_request_wire.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_runtime_budget.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

uint32_t clock_ms = 100;
uint32_t millis() { return clock_ms; }
struct Curve25519
{
    static void dh1(uint8_t*, uint8_t*) { throw std::runtime_error("unexpected curve work in disabled-stamp discovery"); }
};
namespace platform::ui::reticulum_network_work
{
unsigned cancellations = 0;
void cancel(const void*) { ++cancellations; }
} // namespace platform::ui::reticulum_network_work
namespace chat::reticulum::interfaces
{
using InterfaceId = uint8_t;
constexpr InterfaceId kInvalidInterfaceId = 0;
} // namespace chat::reticulum::interfaces
namespace chat::lxmf
{
namespace rtnet
{
const reticulum::NetworkStampConfig& legacyStampPolicy()
{
    static const auto value = []
    {
        reticulum::NetworkStampConfig policy;
        policy.stamp_link_requests = false;
        return policy;
    }();
    return value;
}
struct Active
{
    reticulum::NetworkStampConfig stamps = legacyStampPolicy();
};
const Active& active()
{
    static const Active value;
    return value;
}
} // namespace rtnet
constexpr size_t kPathRequestTagSize = reticulum::kTruncatedHashSize;
constexpr uint32_t kPathRequestMinIntervalMs = 20000, kPathTtlMs = 3600000;
constexpr size_t kMaxPendingPathRequests = 32;
bool isZeroBytes(const uint8_t* data, size_t size)
{
    for (size_t index = 0; index < size; ++index)
        if (data[index]) return false;
    return true;
}
void fillRandomBytes(uint8_t* data, size_t size) { std::memset(data, 0x44, size); }
struct Frame
{
    uint8_t carrier;
    std::vector<uint8_t> wire;
};
class LxmfAdapter
{
  public:
    using PeerInfo = runtime::PeerInfo;
    using PathEntry = runtime::PathEntry;
    using RuntimeBudget = runtime::RuntimeBudget;
    struct
    {
        bool ready = true;
        bool isReady() const { return ready; }
        std::array<uint8_t, 16> owner{1};
        const uint8_t* identityHash() const { return owner.data(); }
    } identity_;
    struct Interfaces
    {
        bool lora = false, wifi = false, accept_lora = true, accept_wifi = true;
        std::vector<Frame> frames;
        bool sendPacketOn(uint8_t id, const uint8_t* data, size_t size)
        {
            const bool accepted = id == 1 ? lora && accept_lora : wifi && accept_wifi;
            if (accepted) frames.push_back({id, {data, data + size}});
            return accepted;
        }
        bool sendPacket(const uint8_t* data, size_t size)
        {
            const bool sent_lora = sendPacketOn(1, data, size);
            const bool sent_wifi = sendPacketOn(32, data, size);
            return sent_lora || sent_wifi;
        }
        bool sendPacketWifiOnly(const uint8_t* data, size_t size) { return sendPacketOn(32, data, size); }
        bool isInterfaceSelected(uint8_t id) const { return id == 1 ? lora : wifi; }
    } interfaces_;
    struct
    {
        uint8_t path_request_packet[500]{}, routed_packet[500]{}, link_request_payload[500]{};
    } scratch_;
    runtime::PathManager path_manager_;
    runtime::DestinationRegistry destination_registry_;
    reticulum::NetworkStampEgress network_stamp_egress_;
    LxmfAdapter()
    {
        reticulum::NetworkStampJobBinding binding;
        binding.identity_generation = binding.policy_generation = binding.owner_generation = 1;
        std::copy_n(identity_.identityHash(), 16, binding.owner);
        network_stamp_egress_.bind(binding);
    }
    bool networkStampContextCurrent() const
    {
        const auto& policy = rtnet::active().stamps;
        assert(!policy.stamp_destinations && !policy.stamp_path_requests && !policy.stamp_link_requests);
        return identity_.ready;
    }
    void pumpNetworkLinkPreparation()
    {
        uint32_t deadline;
        assert(!network_stamp_egress_.timedPendingDeadline(millis(), deadline));
    }
    void refreshNetworkStampWork() { pumpNetworkLinkPreparation(); }
    void pumpNetworkStampEgress(const RuntimeBudget&);
    bool isReady() const { return identity_.ready && (interfaces_.lora || interfaces_.wifi); }
    bool sendPathRequest(PeerInfo&);
    bool sendPathRequestForDestination(const uint8_t*, bool = false);
    bool routeAndSendPacket(const uint8_t*, size_t, bool, bool = false);
};
#include "requests.inc"
#include "route.inc"
#include "stamp_pump.inc"
} // namespace chat::lxmf

bool all_compatible = true;
using Adapter = chat::lxmf::LxmfAdapter;
std::array<uint8_t, 16> destination{0x11, 0x22, 0x33};
void emit(const char* name, Adapter& adapter, bool result, bool expected_result,
          unsigned expected_lora, unsigned expected_wifi, bool expected_pending,
          int expected_admission = -1)
{
    // The public preparation API is asynchronous now. Drive its unchanged
    // production pump before observing the original carrier/wire assertions.
    adapter.pumpNetworkStampEgress({});
    unsigned lora = 0, wifi = 0;
    for (const auto& frame : adapter.interfaces_.frames)
        frame.carrier == 1 ? ++lora : ++wifi;
    const bool pending = adapter.path_manager_.findPendingPathRequest(destination.data()) != nullptr;
    if (expected_admission < 0) expected_admission = expected_result;
    const bool compatible = result == bool(expected_admission) &&
                            (!adapter.interfaces_.frames.empty()) == expected_result &&
                            lora == expected_lora && wifi == expected_wifi && pending == expected_pending;
    all_compatible &= compatible;
    std::cout << "CASE " << name << ' ' << result << ' ' << lora << ' ' << wifi << ' ' << pending << ' ' << compatible << '\n';
    for (const auto& frame : adapter.interfaces_.frames)
    {
        std::cout << "PACKET " << unsigned(frame.carrier) << ' ';
        for (uint8_t byte : frame.wire) std::cout << std::hex << std::setfill('0') << std::setw(2) << unsigned(byte);
        std::cout << std::dec << '\n';
    }
}
int main()
{
    {
        Adapter adapter;
        adapter.interfaces_.lora = adapter.interfaces_.wifi = true;
        emit("ip_only_request_control", adapter, adapter.sendPathRequestForDestination(destination.data(), true), true, 0, 1, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = true;
        emit("ip_only_without_wifi_control", adapter, adapter.sendPathRequestForDestination(destination.data(), true), false, 0, 0, false, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = true;
        emit("unknown_lora_only", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 1, 0, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = true;
        Adapter::PeerInfo peer{};
        std::memcpy(peer.destination_hash, destination.data(), destination.size());
        emit("known_lora_only_control", adapter, adapter.sendPathRequest(peer), true, 1, 0, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = adapter.interfaces_.wifi = true;
        emit("unknown_dual", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 1, 1, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.wifi = true;
        emit("unknown_wifi_only_control", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 0, 1, true);
    }
    {
        Adapter adapter;
        emit("offline_does_not_mark_pending", adapter, adapter.sendPathRequestForDestination(destination.data()), false, 0, 0, false, true);
        adapter.interfaces_.lora = true;
        emit("offline_then_lora_ready", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 1, 0, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = adapter.interfaces_.wifi = true;
        adapter.interfaces_.accept_wifi = false;
        emit("dual_wifi_rejects_lora_accepts", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 1, 0, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.wifi = true;
        adapter.sendPathRequestForDestination(destination.data());
        adapter.pumpNetworkStampEgress({});
        adapter.interfaces_.frames.clear();
        clock_ms += 1;
        emit("same_destination_cooldown_control", adapter, adapter.sendPathRequestForDestination(destination.data()), false, 0, 0, true);
        adapter.interfaces_.wifi = false;
        adapter.interfaces_.lora = true;
        clock_ms += chat::lxmf::kPathRequestMinIntervalMs;
        emit("cooldown_then_lora_retry", adapter, adapter.sendPathRequestForDestination(destination.data()), true, 1, 0, true);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = adapter.interfaces_.wifi = true;
        uint8_t packet[500]{}, tag[16]{};
        std::memset(tag, 0x44, sizeof(tag));
        size_t size = sizeof(packet);
        assert(chat::reticulum::buildPathRequest(destination.data(), tag, packet, &size));
        emit("explicit_wifi_only_route_control", adapter, adapter.routeAndSendPacket(packet, size, false, true), true, 0, 1, false);
    }
    {
        Adapter adapter;
        adapter.interfaces_.lora = adapter.interfaces_.wifi = true;
        std::array<uint8_t, 16> zero{};
        emit("zero_destination_control", adapter, adapter.sendPathRequestForDestination(zero.data()), false, 0, 0, false);
        emit("null_destination_control", adapter, adapter.sendPathRequestForDestination(nullptr), false, 0, 0, false);
        adapter.identity_.ready = false;
        emit("identity_not_ready_control", adapter, adapter.sendPathRequestForDestination(destination.data()), false, 0, 0, false);
    }
    return all_compatible ? 0 : 1;
}
