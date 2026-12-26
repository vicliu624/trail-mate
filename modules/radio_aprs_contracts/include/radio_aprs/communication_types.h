#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

// These are new application contracts, not extensions of persisted MeshProtocol.
namespace communication
{

template <std::size_t Capacity>
struct Text
{
    // Explicit byte count; consumers must not assume NUL termination.
    std::array<char, Capacity> bytes{};
    std::uint16_t size = 0;
};

enum class Protocol : std::uint8_t
{
    Unknown,
    Meshtastic,
    MeshCore,
    Reticulum,
    Aprs,
};

struct AprsStationId
{
    Text<6> callsign;
    std::uint8_t ssid = 0;
};

struct AprsGroupAddress
{
    Text<9> addressee;
};

struct MeshNodeAddress
{
    std::uint32_t node = 0;
};

struct ReticulumDestination
{
    std::array<std::uint8_t, 16> hash{};
};

struct Address
{
    Protocol protocol = Protocol::Unknown;
    // MeshCore/Meshtastic identities are distinguished by protocol, never name.
    std::variant<std::monostate, MeshNodeAddress, ReticulumDestination, AprsStationId, AprsGroupAddress> value;
};

struct ConversationKey
{
    Address local;
    Address peer;
};

enum class IngressDomain : std::uint8_t
{
    Unknown,
    Local,
    Radio,
    Internet,
};

enum class Bearer : std::uint8_t
{
    Unknown,
    Local,
    LoRa,
    BleGatt,
    Serial,
    Tcp,
};

struct Provenance
{
    Protocol protocol = Protocol::Unknown;
    IngressDomain domain = IngressDomain::Unknown;
    Bearer bearer = Bearer::Unknown;
    std::uint64_t session = 0;
    std::uint64_t boot_id = 0;
    std::uint32_t observed_at_ms = 0;
    bool has_epoch = false;
    std::uint64_t epoch_seconds = 0;
};

// Shared read-model envelopes for future message/contact/map projections.
// They do not register new UI protocol enum values or change existing stores.
struct ContactView
{
    Address address;
    Text<32> display_name;
    bool favorite = false;
    bool ignored = false;
    Provenance last_heard;
    bool has_symbol = false;
    char symbol_table = '/';
    char symbol_code = '[';
};

enum class AprsEntityKind : std::uint8_t
{
    Station,
    Object,
    Item
};
struct PositionView
{
    Address station;
    Provenance source;
    double latitude = 0.0;
    double longitude = 0.0;
    bool valid = false;
    bool stale = false;
    char symbol_table = '/';
    char symbol_code = '[';
    // Mic-E, position, weather, object, item, status, other (bits 0..6).
    std::uint8_t category = 6;
    Text<9> destination;
    Text<80> path;
    AprsEntityKind entity_kind = AprsEntityKind::Station;
    Text<9> entity_name;
};

} // namespace communication
