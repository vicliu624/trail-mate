#pragma once
#include "chat/infra/lxmf/lxmf_path_response_budget.h"
#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/linux_reticulum_ingress.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_ingestor.h"
#include <Arduino.h>
#include <algorithm>
#include <array>
#include <cstring>

inline uint32_t test_now = 1;
inline uint32_t millis() { return test_now; }
namespace chat::lxmf
{
namespace reticulum = ::chat::reticulum;
using LocalDestinationKind = runtime::LocalDestinationKind;
inline constexpr size_t kLinkRequestBaseLen = 64, kLinkSignallingLen = 3;
inline constexpr uint8_t kLinkModeAes256Cbc = 1;
inline bool hashesEqual(const uint8_t* a, const uint8_t* b, size_t n) { return !std::memcmp(a, b, n); }
inline void formatHashPrefix(const uint8_t*, char* out, size_t) { *out = 0; }
inline bool isLoRaInterfaceId(uint8_t id) { return id == 1; }
inline uint8_t linkModeFromSignalling(const uint8_t* p, size_t n) { return p && n >= 3 ? p[0] >> 5 : 1; }
class LxmfAdapter
{
  public:
    LxmfIdentity identity_;
    runtime::AnnounceIngestor announce_ingestor_;
    runtime::PathResponseBudget path_response_budget_;
    uint8_t active_ingress_interface_id_ = 2;
    struct
    {
        float bandwidth_khz = 125;
        uint8_t spread_factor = 9, coding_rate = 5;
    } config_;
    std::array<uint8_t, 16> destination{};
    unsigned responses = 0, guard_passed = 0;
    bool isLocalDestinationHash(const uint8_t* hash, LocalDestinationKind* kind)
    {
        *kind = LocalDestinationKind::Delivery;
        return hashesEqual(hash, destination.data(), 16);
    }
    void pathRequestDestinationHash(uint8_t* hash) { reticulum::computePathRequestDestinationHash(hash); }
    bool sendAnnounce(LocalDestinationKind, reticulum::PacketContext, uint8_t)
    {
        ++responses;
        return true;
    }
    bool handlePathRequestPacket(const reticulum::ParsedPacket&);
    bool handleLinkRequestPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind);
};
#include "esp_link.inc"
#include "esp_path.inc"
} // namespace chat::lxmf

namespace trailmate::linux_app
{
namespace r = ::chat::reticulum;
namespace call
{
struct Snapshot
{
    bool media_supported = true;
};
inline Snapshot snapshot() { return {}; }
} // namespace call
class LinuxReticulumLinks
{
  public:
    using Sender = bool (*)(void*, const uint8_t*, size_t);
    const platform::linux_runtime::LinuxReticulumIdentity& identity_;
    r::NetworkStampIngress* network_stamp_ingress_ = nullptr;
    r::NetworkStampIngressOptions network_stamp_options_;
    uint8_t network_stamp_scratch_[48]{};
    struct
    {
        bool admit = true, receive = true;
    } call_hooks_;
    unsigned guard_passed = 0;
    explicit LinuxReticulumLinks(const platform::linux_runtime::LinuxReticulumIdentity& identity) : identity_(identity) {}
#include "linux_link_check.inc"
    bool request(const uint8_t*, size_t, const r::ParsedPacket&, uint32_t, Sender, void*);
    bool receive(const uint8_t* raw, size_t size, uint32_t now, Sender send, void* user, const ::chat::RxMeta*)
    {
        r::ParsedPacket packet;
        return r::parsePacket(raw, size, &packet) && packet.packet_type == r::PacketType::LinkRequest && request(raw, size, packet, now, send, user);
    }
    bool hasLink(const uint8_t*) { return true; }
};
#include "linux_link.inc"
struct LinuxReticulumTcp
{
    struct Frame
    {
        std::array<uint8_t, 500> data{};
        size_t size = 0;
        uint64_t connection_generation = 1;
        char interface_id[4] = "ip";
    };
};
struct LinuxReticulumAnnounce
{
    enum class Aspect
    {
        Delivery,
        Telephony
    };
    const platform::linux_runtime::LinuxReticulumIdentity& identity;
    void destination(Aspect aspect, uint8_t* hash)
    {
        uint8_t name[10];
        r::computeNameHash(aspect == Aspect::Delivery ? "lxmf" : "lxst", aspect == Aspect::Delivery ? "delivery" : "telephony", name);
        r::computeDestinationHash(name, identity.identityHash().data(), hash);
    }
};
struct NetworkProbe
{
    const platform::linux_runtime::LinuxReticulumIdentity& identity;
    LinuxReticulumIngress ingress;
    LinuxReticulumLinks links;
    LinuxReticulumAnnounce announce;
    struct Interface
    {
        uint64_t generation = 1;
        char id[4] = "ip";
        bool responded = false;
        uint32_t responded_at = 0;
    };
    struct Binding
    {
        uint8_t interface = 1;
        uint64_t generation = 1;
    };
    std::array<Interface, 1> interfaces{};
    Binding entry;
    bool anonymous = false;
    uint32_t now = 1, utc = 100;
    unsigned rejected = 0, bindings = 0, responses = 0;
    explicit NetworkProbe(const platform::linux_runtime::LinuxReticulumIdentity& id) : identity(id), ingress(id), links(id), announce{id}
    {
        links.network_stamp_ingress_ = &ingress.networkStampIngress();
    }
    static bool send(void*, const uint8_t*, size_t) { return true; }
    bool bind(const uint8_t*, size_t)
    {
        ++bindings;
        return true;
    }
    Binding* binding(const uint8_t*) { return &entry; }
    bool advertise(size_t, LinuxReticulumAnnounce::Aspect, bool)
    {
        ++responses;
        return true;
    }
#include "linux_receive.inc"
};
} // namespace trailmate::linux_app
