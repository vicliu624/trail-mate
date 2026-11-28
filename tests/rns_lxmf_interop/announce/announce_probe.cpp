// Real adapter scheduling/announcement encoding, target collection and targeted
// routing. Socket/radio readiness and packet acceptance are I/O collaborators.
#include "chat/domain/reticulum_network_stamp_config.h"
#include "chat/infra/lxmf/lxmf_announce_bootstrap.h"
#include "chat/infra/lxmf/lxmf_announce_defaults.h"
#include "chat/infra/lxmf/lxmf_announce_plan.h"
#include "chat/infra/lxmf/lxmf_announce_readiness.h"
#include "chat/infra/lxmf/lxmf_path_response_budget.h"
#include "chat/infra/lxmf/lxmf_runtime_state.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include "chat/infra/reticulum/network_stamp_egress.h"
#include "clock_store_fixture.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_scheduler.h"
#include "platform/ui/wifi_access_runtime.h"
#include "sys/epoch_observation.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <openssl/evp.h>
#include <vector>

#ifndef TRAIL_MATE_TEST_REAL_WIFI_POLICY
namespace platform::ui::wifi_access
{
TrafficBudget traffic_budget(Client, Priority, const uint8_t*, AccessKind)
{
    TrafficBudget budget{};
    budget.allow_write = true;
    budget.tx_byte_budget = 4096;
    return budget;
}
} // namespace platform::ui::wifi_access
#endif

#ifndef TRAIL_MATE_TEST_CLOCK_PROVIDER
namespace sys
{
uint32_t epoch_seconds_now() { return 1794441600; }
} // namespace sys
#endif

uint32_t clock_ms = 0;
uint32_t millis() { return clock_ms; }
struct QuietSerial
{
    void println(const char*) {}
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
struct Transmission
{
    uint8_t interface_id;
    std::vector<uint8_t> wire;
};
std::vector<Transmission> transmissions;
bool accept_io = true;
bool fail_call_only = false;
uint8_t fail_interface = 0;
unsigned failed_attempts = 0;
bool capture(uint8_t id, const uint8_t* data, size_t size)
{
    chat::reticulum::ParsedPacket packet;
    uint8_t call_name[chat::reticulum::kNameHashSize];
    chat::reticulum::computeNameHash("lxst", "telephony", call_name);
    assert(chat::reticulum::parsePacket(data, size, &packet));
    const bool call = packet.payload_len >= 74 && !std::memcmp(packet.payload + 64, call_name, sizeof(call_name));
    if (!accept_io || (id == fail_interface && (!fail_call_only || call)))
    {
        ++failed_attempts;
        return false;
    }
    transmissions.push_back({id, {data, data + size}});
    return true;
}
namespace chat::reticulum::interfaces
{
enum class InterfaceKind : uint8_t
{
    LoRa,
    WifiGateway,
    Auto
};
using InterfaceId = uint8_t;
constexpr InterfaceId kInvalidInterfaceId = 0, kLoRaInterfaceId = 1, kAutoInterfaceIdBase = 16;
struct AnnounceTarget
{
    InterfaceId interface_id;
    InterfaceKind kind;
    uint32_t generation;
};
struct TxResult
{
    bool lora_required = false, lora_ready = false, lora_ok = false;
    bool wifi_required = false, wifi_ready = false, wifi_ok = false;
    InterfaceId sent_interface = 0;
    uint8_t sent_count = 0;
    bool reachedRequiredInterfaces() const { return (!lora_required || lora_ok) && (!wifi_required || wifi_ok); }
};
class WifiGatewayReticulumInterface
{
  public:
    bool socket_online_ = false, socket_open_pending_ = false;
    uint32_t connection_generation_ = 0;
    InterfaceId id = 32;
    bool reconnect_on_send = false;
    void markSocketOnline();
    bool isReady() const { return socket_online_; }
    InterfaceId interfaceId() const { return id; }
    uint32_t connectionGeneration() const { return connection_generation_; }
    bool sendPacket(const uint8_t* data, size_t size, const uint8_t*, bool)
    {
        if (reconnect_on_send)
        {
            socket_online_ = false;
            markSocketOnline();
            reconnect_on_send = false;
        }
        return capture(id, data, size);
    }
};
#include "tcp_generation.inc"
class AutoReticulumInterface
{
  public:
    static constexpr size_t kMaxAnnouncePeers = 6;
    struct Peer
    {
        uint8_t address[16]{};
        uint32_t scope_id = 0, last_seen_ms = 0, last_reverse_announce_ms = 0, generation = 0;
        InterfaceId interface_id = 0;
        bool active = false;
    };
    std::array<Peer, 6> peers_{};
    uint32_t next_peer_generation_ = 0;
    bool ready = true;
    bool sockets_ready_ = true;
    bool isReady() const { return ready && sockets_ready_ && peerCount(); }
    void reopenSockets()
    {
#include "auto_reconnect.inc"
    }
    bool owns(InterfaceId id) const { return id >= 16 && id < 22; }
    uint8_t peerCount() const
    {
        uint8_t count = 0;
        for (const auto& peer : peers_)
            if (peer.active) ++count;
        return count;
    }
    Peer* upsertPeer(const uint8_t[16], uint32_t);
    uint32_t announceGeneration(InterfaceId) const;
    bool sendPacketOn(InterfaceId id, const uint8_t* data, size_t size, const uint8_t*, bool) { return capture(id, data, size); }
};
#include "auto_generation.inc"
#include "auto_peer.inc"
class ReticulumInterfaceSet
{
  public:
    static constexpr size_t kMaxAnnounceTargets = 11;
    struct LoRa
    {
        bool ready = true;
        bool isReady() const { return ready; }
        bool sendPacket(const uint8_t* data, size_t size) { return capture(1, data, size); }
    } lora_;
    AutoReticulumInterface auto_;
    std::array<WifiGatewayReticulumInterface, 4> tcp_{};
    uint8_t tcp_count_ = 1;
    bool lora_selected = true, wifi_selected = true;
    bool announce_lora_ready_ = false;
    uint32_t announce_lora_generation_ = 0;
    TxResult last_tx_result_;
    void maintain() {}
    bool loraSelectedForRuntime() const { return lora_selected; }
    bool wifiSelectedForRuntime() const { return wifi_selected; }
    bool hasReadyInterface() const
    {
        if (lora_selected && lora_.isReady()) return true;
        return wifi_selected && hasReadyWifiGateway();
    }
    bool hasReadyWifiGateway() const
    {
        if (auto_.isReady()) return true;
        for (size_t index = 0; index < tcp_count_; ++index)
            if (tcp_[index].isReady()) return true;
        return false;
    }
    bool wifiGatewayConfigured() const { return wifi_selected; }
    const TxResult& lastTxResult() const { return last_tx_result_; }
    size_t collectAnnounceTargets(AnnounceTarget*, size_t);
    uint32_t announceGeneration(InterfaceId) const;
    bool sendPacketOn(InterfaceId, const uint8_t*, size_t, const uint8_t* = nullptr, bool = false);
    bool sendPacketWifiOnly(const uint8_t*, size_t)
    {
        assert(false && "Unexpected broadcast Wi-Fi path");
        return false;
    }
};
#include "interface_send.inc"
#include "targets.inc"
} // namespace chat::reticulum::interfaces
namespace chat::lxmf
{
namespace rtnet
{
struct Active
{
    reticulum::NetworkStampConfig stamps;
    struct
    {
        bool service_enabled = false;
    } propagation;
} configuration;
const Active& active() { return configuration; }
} // namespace rtnet
bool isLoRaInterfaceId(reticulum::interfaces::InterfaceId id)
{
    return id == reticulum::interfaces::kLoRaInterfaceId;
}
constexpr uint32_t kPropagationTransferLimitKb = 64, kPropagationSyncLimitKb = 64;
constexpr uint32_t kPropagationMetaName = 0x01;
#include "propagation_app.inc"
void fillRandomBytes(uint8_t* bytes, size_t size)
{
    std::memset(bytes, 0x44, size);
}
uint64_t currentTimestampSeconds() { return 1794441600; }
void formatHashHex(const uint8_t*, size_t, char* out, size_t capacity)
{
    if (capacity) *out = 0;
}
const char* localDestinationKindLabel(runtime::LocalDestinationKind) { return "test"; }
class LxmfAdapter
{
  public:
    using LocalDestinationKind = runtime::LocalDestinationKind;
    struct Identity
    {
        std::array<uint8_t, 32> seed{};
        std::array<uint8_t, 16> identity_hash{};
        runtime::AnnounceBootstrapPermits announce_bootstrap;
        uint32_t generation = 1;
        uint32_t authorGeneration() const { return generation; }
        bool hasFreshAnnouncePermit(uint8_t purpose) const { return announce_bootstrap.allows(purpose); }
        void consumeFreshAnnouncePermit(uint8_t purpose) const { announce_bootstrap.consume(purpose); }
        void noteAnnounceState(uint8_t purpose, ReticulumAnnounceState state) const { announce_bootstrap.noteState(purpose, state); }
        bool isReady() const { return true; }
        void combinedPublicKey(uint8_t* out)
        {
            std::memset(out, 0x42, 32);
            auto* key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, seed.data(), seed.size());
            size_t size = 32;
            assert(key && EVP_PKEY_get_raw_public_key(key, out + 32, &size) == 1);
            EVP_PKEY_free(key);
        }
        const uint8_t* identityHash()
        {
            uint8_t public_key[64];
            combinedPublicKey(public_key);
            reticulum::computeIdentityHash(public_key, identity_hash.data());
            return identity_hash.data();
        }
        bool sign(const uint8_t* data, size_t size, uint8_t* signature)
        {
            auto* key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, seed.data(), seed.size());
            auto* context = EVP_MD_CTX_new();
            size_t output_size = 64;
            const bool ok = key && context && EVP_DigestSignInit(context, nullptr, nullptr, nullptr, key) == 1 &&
                            EVP_DigestSign(context, signature, &output_size, data, size) == 1;
            EVP_MD_CTX_free(context);
            EVP_PKEY_free(key);
            return ok;
        }
    } identity_;
    struct
    {
        bool reticulum_anonymous_peer = false;
        float bandwidth_khz = 125;
        uint8_t spread_factor = 9, coding_rate = 5;
    } config_;
    struct
    {
        uint8_t announce_tx_signed[500]{}, announce_tx_payload[500]{}, announce_tx_packet[500]{};
    } scratch_;
    reticulum::interfaces::ReticulumInterfaceSet interfaces_;
    runtime::AnnounceScheduler announce_scheduler_;
    runtime::AnnouncePlan announce_plan_;
    runtime::PathResponseBudget path_response_budget_;
    bool network_announce_pending_ = false, network_announce_attempted_ = false;
    // This pre-existing clock/routing fixture supplies a current, unstamped
    // network context. B stamp generation has its separate actual-endpoint
    // fixture; enabling it here must never silently bypass that implementation.
    bool networkStampContextCurrent() const
    {
        assert(!rtnet::active().stamps.stamp_destinations);
        return identity_.isReady();
    }
    reticulum::NetworkEgressState prepareNetworkAnnounceStamp(LocalDestinationKind kind, const uint8_t*& proof)
    {
        assert(!rtnet::active().stamps.stamp_destinations);
        assert(kind == LocalDestinationKind::Delivery || kind == LocalDestinationKind::Propagation ||
               kind == LocalDestinationKind::CallAudio);
        assert(networkStampContextCurrent());
        proof = nullptr;
        return reticulum::NetworkEgressState::Ready;
    }
    uint32_t announce_time_observation_revision_ = 0;
    static constexpr uint32_t kAnnounceIntervalMs = kDefaultAnnounceIntervalMs;
#include "timing.inc"
    bool isReady() const
    {
        return interfaces_.hasReadyInterface();
    }
    const char* effectiveDisplayName() const { return "Announce test"; }
    void localDestinationHash(LocalDestinationKind kind, uint8_t* out)
    {
        uint8_t public_key[64], identity[16], name[10];
        identity_.combinedPublicKey(public_key);
        reticulum::computeIdentityHash(public_key, identity);
        reticulum::computeNameHash(kind == LocalDestinationKind::CallAudio ? "lxst" : "lxmf",
                                   kind == LocalDestinationKind::CallAudio ? "telephony" : kind == LocalDestinationKind::Propagation ? "propagation"
                                                                                                                                     : "delivery",
                                   name);
        reticulum::computeDestinationHash(name, identity, out);
    }
    bool routeAndSendPacket(const uint8_t*, size_t, bool)
    {
        assert(false && "Unexpected broadcast path");
        return false;
    }
    void maybeAnnounce(bool = true);
    bool broadcastSelfIdentity();
    bool sendPendingAnnounces(uint32_t);
    bool sendAnnounce(LocalDestinationKind, reticulum::PacketContext, reticulum::interfaces::InterfaceId,
                      ::platform::ui::reticulum_announce_clock::NextStatus* = nullptr);
};
#include "cycle.inc"
#include "manual.inc"
#include "send.inc"
} // namespace chat::lxmf
using Adapter = chat::lxmf::LxmfAdapter;
void tick(Adapter& adapter, uint32_t now, bool periodic = true)
{
    clock_ms = now;
    adapter.maybeAnnounce(periodic);
}
void reset(Adapter& adapter, uint32_t now = 0)
{
    transmissions.clear();
    fail_interface = 0;
    fail_call_only = false;
    accept_io = true;
    failed_attempts = 0;
    assert(sys::observe_system_epoch(sys::EpochSource::Manual, sys::epoch_seconds_now()));
    adapter.announce_scheduler_.resetAfterConfig(now, adapter.config_.reticulum_anonymous_peer);
    adapter.announce_plan_.reset();
}
unsigned count(uint8_t id)
{
    unsigned result = 0;
    for (const auto& tx : transmissions)
        if (tx.interface_id == id) ++result;
    return result;
}
void emit(const char* scenario)
{
    std::cout << "CASE " << scenario << '\n';
    for (const auto& tx : transmissions)
    {
        std::cout << "PACKET " << unsigned(tx.interface_id) << ' ';
        for (auto byte : tx.wire) std::printf("%02x", byte);
        std::cout << '\n';
    }
}
int main()
{
    constexpr uint32_t first = Adapter::kInitialAnnounceDelayMs, retry = Adapter::kPendingAnnounceRetryMs;
    for (bool propagation : {false, true})
    {
        chat::lxmf::rtnet::configuration.propagation.service_enabled = propagation;
        Adapter adapter;
        reset(adapter);
        tick(adapter, first - 1);
        assert(transmissions.empty());
        for (unsigned index = 0; index < 20; ++index) tick(adapter, first + index * retry);
        assert(count(1) == (propagation ? 2U : 1U));
        emit(propagation ? "offline_with_propagation" : "offline_wifi");
    }
    chat::lxmf::rtnet::configuration.propagation.service_enabled = false;
    {
        Adapter adapter;
        reset(adapter);
        tick(adapter, first);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + retry);
        assert(count(1) == 1 && count(32) == 2);
        tick(adapter, first + 2 * retry);
        assert(count(1) == 1 && count(32) == 2);
        emit("late_wifi");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.lora_.ready = false;
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first);
        adapter.interfaces_.lora_.ready = true;
        tick(adapter, first + retry);
        assert(count(1) == 1 && count(32) == 2);
        emit("late_lora");
    }
    {
        Adapter adapter;
        reset(adapter);
        clock_ms = first;
        assert(adapter.broadcastSelfIdentity());
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + retry);
        assert(count(1) == 1 && count(32) == 2);
        clock_ms += retry;
        assert(adapter.broadcastSelfIdentity());
        assert(count(1) == 2 && count(32) == 4);
        emit("manual_catchup_and_repeat");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first);
        adapter.interfaces_.tcp_[0].socket_online_ = false;
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + 1);
        assert(count(1) == 1 && count(32) == 4);
        emit("tcp_reconnect_between_polls");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        adapter.interfaces_.tcp_[0].reconnect_on_send = true;
        tick(adapter, first);
        tick(adapter, first + retry);
        assert(count(1) == 1 && count(32) == 2);
        emit("tcp_reconnect_during_send");
    }
    {
        Adapter adapter;
        reset(adapter);
        tick(adapter, first);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        fail_interface = 32;
        for (unsigned index = 0; index < 20; ++index) tick(adapter, first + (index + 1) * retry);
        assert(count(1) == 1 && failed_attempts == 6);
        fail_interface = 0;
        adapter.interfaces_.tcp_[0].socket_online_ = false;
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + 21 * retry);
        assert(count(1) == 1 && count(32) == 2);
        emit("bounded_failure_reconnect");
    }
    {
        Adapter adapter;
        reset(adapter);
        tick(adapter, first);
        uint8_t address[16]{1};
        auto* peer = adapter.interfaces_.auto_.upsertPeer(address, 1);
        assert(peer);
        tick(adapter, first + 1);
        assert(count(1) == 1 && count(16) == 2);
        *peer = {};
        address[0] = 2;
        assert(adapter.interfaces_.auto_.upsertPeer(address, 1));
        tick(adapter, first + 2);
        assert(count(1) == 1 && count(16) == 4);
        emit("auto_slot_reuse");
    }
    {
        Adapter adapter;
        reset(adapter);
        tick(adapter, first);
        tick(adapter, first + Adapter::kAnnounceIntervalMs, false);
        assert(count(1) == 1);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + Adapter::kAnnounceIntervalMs + 1, false);
        assert(count(1) == 1 && count(32) == 2);
        tick(adapter, first + Adapter::kAnnounceIntervalMs + 2, true);
        assert(count(1) == 2 && count(32) == 4);
        emit("sleep_catchup_periodic_wake");
    }
    {
        Adapter adapter;
        reset(adapter);
        tick(adapter, first);
        adapter.announce_scheduler_.resetAfterConfig(first + retry, false);
        adapter.announce_plan_.reset();
        tick(adapter, first + retry + first - 1);
        assert(count(1) == 1);
        tick(adapter, first + retry + first);
        assert(count(1) == 2);
        emit("configuration_cycle");
    }
    {
        Adapter adapter;
        adapter.config_.reticulum_anonymous_peer = true;
        reset(adapter);
        tick(adapter, first);
        assert(!adapter.broadcastSelfIdentity());
        assert(transmissions.empty());
        emit("anonymous");
    }
    {
        Adapter adapter;
        constexpr uint32_t start = UINT32_MAX - 2000U;
        reset(adapter, start);
        tick(adapter, start + first);
        assert(count(1) == 1);
        tick(adapter, start + first + retry);
        assert(count(1) == 1);
        tick(adapter, start + first + Adapter::kAnnounceIntervalMs);
        assert(count(1) == 2);
        emit("clock_wrap");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.tcp_count_ = 2;
        adapter.interfaces_.tcp_[1].id = 33;
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first);
        adapter.interfaces_.tcp_[1].markSocketOnline();
        tick(adapter, first + retry);
        assert(count(1) == 1 && count(32) == 2 && count(33) == 2);
        emit("two_independent_tcp_interfaces");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        fail_interface = 32;
        fail_call_only = true;
        for (unsigned index = 0; index < 20; ++index) tick(adapter, first + index * retry);
        assert(count(1) == 1 && count(32) == 1 && failed_attempts == 3);
        fail_interface = 0;
        clock_ms += retry;
        assert(adapter.broadcastSelfIdentity());
        assert(count(1) == 2 && count(32) == 3);
        emit("independent_purpose_retry_manual_reset");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.lora_.ready = false;
        tick(adapter, first);
        assert(transmissions.empty());
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first + retry);
        assert(count(32) == 2);
        adapter.interfaces_.lora_.ready = true;
        tick(adapter, first + 2 * retry);
        assert(count(1) == 1 && count(32) == 2);
        emit("all_offline_then_ready");
    }
    {
        Adapter adapter;
        reset(adapter);
        adapter.interfaces_.tcp_[0].markSocketOnline();
        tick(adapter, first);
        adapter.interfaces_.lora_.ready = false;
        tick(adapter, first + 1, false);
        adapter.interfaces_.lora_.ready = true;
        tick(adapter, first + 2, false);
        assert(count(1) == 2 && count(32) == 2);
        emit("lora_ready_generation");
    }
    {
        Adapter adapter;
        reset(adapter);
        uint8_t address[16]{1};
        assert(adapter.interfaces_.auto_.upsertPeer(address, 1));
        tick(adapter, first);
        adapter.interfaces_.auto_.reopenSockets();
        tick(adapter, first + 1);
        assert(count(1) == 1 && count(16) == 4);
        emit("auto_socket_reconnect");
    }
    {
        Adapter adapter;
        reset(adapter);
        uint8_t address[16]{1};
        for (uint8_t index = 0; index < 6; ++index)
        {
            address[0] = index + 1;
            assert(adapter.interfaces_.auto_.upsertPeer(address, 1));
        }
        adapter.interfaces_.tcp_count_ = 4;
        for (uint8_t index = 0; index < 4; ++index)
        {
            adapter.interfaces_.tcp_[index].id = 32 + index;
            adapter.interfaces_.tcp_[index].markSocketOnline();
        }
        tick(adapter, first);
        tick(adapter, first + retry);
        assert(transmissions.size() == 21);
        emit("full_target_capacity");
    }
    {
        Adapter adapter;
        reset(adapter);
        auto& tcp = adapter.interfaces_.tcp_[0];
        tcp.connection_generation_ = UINT32_MAX;
        tcp.markSocketOnline();
        assert(tcp.connectionGeneration() == 1);
        tcp.markSocketOnline();
        assert(tcp.connectionGeneration() == 1);
        tick(adapter, first);
        assert(count(1) == 1 && count(32) == 2);
        emit("connection_generation_wrap_and_idempotence");
    }
}
