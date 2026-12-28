/**
 * @file chat_types.h
 * @brief Core type definitions for chat functionality
 */

#pragma once

#include "chat/domain/reticulum_identity.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace chat
{

constexpr std::size_t kMeshCoreChannelKeyLen = 16;
constexpr std::size_t kPrimarySecondaryChannelMaxCount = 2;
constexpr std::size_t kMeshCoreChannelMaxCount = 8;
constexpr std::size_t kMeshCoreChannelNameMaxLen = 32;
constexpr std::size_t kMeshtasticChannelKeyDefaultLen = 16;
constexpr std::size_t kMeshtasticChannelKeyMaxLen = 32;
constexpr std::size_t kReticulumGroupNameMaxLen = 32;
constexpr std::size_t kReticulumGroupDestinationMaxCount = 4;

inline bool isAllZeroKeyBytes(const uint8_t* key, std::size_t len)
{
    if (!key || len == 0)
    {
        return true;
    }
    for (std::size_t index = 0; index < len; ++index)
    {
        if (key[index] != 0)
        {
            return false;
        }
    }
    return true;
}

inline uint8_t normalizeMeshtasticChannelKeyLen(const uint8_t* key,
                                                std::size_t capacity,
                                                uint8_t stored_len)
{
    if (!key || capacity < kMeshtasticChannelKeyDefaultLen)
    {
        return 0;
    }

    if ((stored_len == kMeshtasticChannelKeyDefaultLen ||
         stored_len == kMeshtasticChannelKeyMaxLen) &&
        stored_len <= capacity)
    {
        return isAllZeroKeyBytes(key, stored_len) ? 0 : stored_len;
    }

    const std::size_t inspect_len =
        capacity >= kMeshtasticChannelKeyMaxLen ? kMeshtasticChannelKeyMaxLen
                                                : kMeshtasticChannelKeyDefaultLen;
    if (isAllZeroKeyBytes(key, inspect_len))
    {
        return 0;
    }

    if (capacity >= kMeshtasticChannelKeyMaxLen &&
        !isAllZeroKeyBytes(key + kMeshtasticChannelKeyDefaultLen,
                           kMeshtasticChannelKeyDefaultLen))
    {
        return kMeshtasticChannelKeyMaxLen;
    }
    return kMeshtasticChannelKeyDefaultLen;
}

/**
 * @brief Channel identifier
 * Primary channel (0) is the default public channel
 */
enum class ChannelId : uint8_t
{
    PRIMARY = 0,   // Public channel (default broadcast)
    SECONDARY = 1, // Squad channel (encrypted)
    TEAM = 250,    // UI-only team pseudo-channel; never goes on the mesh.
    MAX_CHANNELS = 255
};

inline uint8_t normalizeMeshCoreChannelSlot(uint8_t slot)
{
    return (slot < kMeshCoreChannelMaxCount) ? slot : 0;
}

inline ChannelId meshCoreChannelIdFromSlot(uint8_t slot)
{
    return static_cast<ChannelId>(normalizeMeshCoreChannelSlot(slot));
}

inline uint8_t meshCoreChannelSlotFromId(ChannelId channel)
{
    const uint8_t slot = static_cast<uint8_t>(channel);
    return normalizeMeshCoreChannelSlot(slot);
}

struct MeshCoreChannelConfig
{
    bool enabled;
    char name[kMeshCoreChannelNameMaxLen];
    uint8_t key[kMeshCoreChannelKeyLen];

    MeshCoreChannelConfig() : enabled(false), name{}, key{} {}
};

/**
 * @brief Node identifier (32-bit, compatible with Meshtastic)
 */
using NodeId = uint32_t;

/**
 * @brief Message identifier (32-bit)
 */
using MessageId = uint32_t;

/**
 * @brief Mesh protocol selection
 */
enum class MeshProtocol : uint8_t
{
    Meshtastic = 1,
    MeshCore = 2,
    // Legacy value 3 now normalizes to the Reticulum runtime. It is retained
    // only so old settings do not fail to load while RNode is removed from the
    // user-facing protocol selector.
    RNode = 3,
    // Legacy raw value 4 from the earlier LXMF-named runtime.
    LXMF = 4,
    // Product and runtime protocol name. It intentionally keeps raw value 4 so
    // existing persisted LXMF settings load as Reticulum.
    Reticulum = LXMF
};

/**
 * @brief Active discovery actions (protocol-specific)
 */
enum class MeshDiscoveryAction : uint8_t
{
    ScanLocal = 1,
    SendIdLocal = 2,
    SendIdBroadcast = 3
};

enum class MeshOperationFailure : uint8_t
{
    None = 0,
    InvalidInput,
    Unsupported,
    NotReady,
    TxDisabled,
    RadioOffline,
    DutyCycleLimited,
    LocalIdentityMissing,
    PeerKeyMissing,
    ChannelKeyMissing,
    EncodeFailed,
    CryptoFailed,
    RadioTxFailed,
    Busy,
    Unknown,
};

struct MeshActionResult
{
    bool ok = false;
    MeshOperationFailure failure = MeshOperationFailure::None;
    int detail = 0;

    static MeshActionResult success()
    {
        MeshActionResult result;
        result.ok = true;
        result.failure = MeshOperationFailure::None;
        return result;
    }

    static MeshActionResult fail(MeshOperationFailure failure, int detail = 0)
    {
        MeshActionResult result;
        result.ok = false;
        result.failure = failure;
        result.detail = detail;
        return result;
    }
};

struct MeshSendResult
{
    bool ok = false;
    MessageId msg_id = 0;
    MeshOperationFailure failure = MeshOperationFailure::None;
    int detail = 0;
    ReticulumPeerIdentity reticulum_identity{};

    static MeshSendResult success(MessageId id)
    {
        MeshSendResult result;
        result.ok = true;
        result.msg_id = id;
        result.failure = MeshOperationFailure::None;
        return result;
    }

    static MeshSendResult fail(MeshOperationFailure failure, MessageId id = 0, int detail = 0)
    {
        MeshSendResult result;
        result.ok = false;
        result.msg_id = id;
        result.failure = failure;
        result.detail = detail;
        return result;
    }
};

/**
 * @brief RX time source for received packets
 */
enum class RxTimeSource : uint8_t
{
    Unknown = 0,
    Uptime = 1,
    DeviceUtc = 2,
    GpsUtc = 3
};

/**
 * @brief RX origin classification
 */
enum class RxOrigin : uint8_t
{
    Unknown = 0,
    Mesh = 1,     // Legacy LoRa/radio-origin value.
    External = 2, // Legacy internet/MQTT-origin value.
    LoRa = 3,
    WiFi = 4
};

/**
 * @brief RX metadata for mesh packets
 */
struct RxMeta
{
    uint32_t rx_timestamp_s;
    uint32_t rx_timestamp_ms;
    RxTimeSource time_source;
    RxOrigin origin;
    bool direct;
    bool from_is;
    uint8_t hop_count;
    uint8_t hop_limit;
    uint8_t channel_hash;
    uint8_t wire_flags;
    int16_t rssi_dbm_x10;
    int16_t snr_db_x10;
    uint32_t freq_hz;
    uint32_t bw_hz;
    uint8_t sf;
    uint8_t cr;
    uint32_t next_hop;
    uint32_t relay_node;

    RxMeta()
        : rx_timestamp_s(0),
          rx_timestamp_ms(0),
          time_source(RxTimeSource::Unknown),
          origin(RxOrigin::Unknown),
          direct(false),
          from_is(false),
          hop_count(0xFF),
          hop_limit(0xFF),
          channel_hash(0xFF),
          wire_flags(0xFF),
          rssi_dbm_x10(std::numeric_limits<int16_t>::min()),
          snr_db_x10(std::numeric_limits<int16_t>::min()),
          freq_hz(0),
          bw_hz(0),
          sf(0),
          cr(0),
          next_hop(0),
          relay_node(0)
    {
    }
};

/**
 * @brief Conversation identifier (channel + peer)
 * peer = 0 means channel-wide/broadcast
 */
struct ConversationId
{
    MeshProtocol protocol;
    ChannelId channel;
    NodeId peer; // 0 for broadcast/channel thread
    ReticulumPeerIdentity reticulum_identity{};

    ConversationId(ChannelId ch = ChannelId::PRIMARY,
                   NodeId p = 0,
                   MeshProtocol proto = MeshProtocol::Meshtastic)
        : protocol(proto), channel(ch), peer(p) {}

    bool operator<(const ConversationId& other) const
    {
        if (protocol != other.protocol)
        {
            return static_cast<uint8_t>(protocol) < static_cast<uint8_t>(other.protocol);
        }
        if (channel != other.channel)
        {
            return static_cast<uint8_t>(channel) < static_cast<uint8_t>(other.channel);
        }
        const bool lhs_reticulum = protocol == MeshProtocol::Reticulum &&
                                   hasReticulumDestinationIdentity(reticulum_identity);
        const bool rhs_reticulum = other.protocol == MeshProtocol::Reticulum &&
                                   hasReticulumDestinationIdentity(other.reticulum_identity);
        if (lhs_reticulum && rhs_reticulum)
        {
            return compareReticulumDestinationHash(reticulum_identity,
                                                   other.reticulum_identity) < 0;
        }
        if (peer != other.peer)
        {
            return peer < other.peer;
        }
        if (lhs_reticulum != rhs_reticulum)
        {
            return !lhs_reticulum && rhs_reticulum;
        }
        return false;
    }
    bool operator==(const ConversationId& other) const
    {
        if (protocol != other.protocol || channel != other.channel)
        {
            return false;
        }

        const bool lhs_reticulum = protocol == MeshProtocol::Reticulum &&
                                   hasReticulumDestinationIdentity(reticulum_identity);
        const bool rhs_reticulum = other.protocol == MeshProtocol::Reticulum &&
                                   hasReticulumDestinationIdentity(other.reticulum_identity);
        if (lhs_reticulum && rhs_reticulum)
        {
            return sameReticulumDestinationHash(reticulum_identity,
                                                other.reticulum_identity);
        }
        if (lhs_reticulum != rhs_reticulum)
        {
            return false;
        }
        return peer == other.peer;
    }
};

/**
 * @brief Message status
 */
enum class MessageStatus
{
    Incoming, // Received message
    Queued,   // Queued for sending
    Sent,     // Successfully sent
    Failed,   // Failed to send
    Delivered // Confirmed by a remote receipt or proof
};

/**
 * @brief Chat message structure
 */
struct ChatMessage
{
    // Issued by local history on read. Zero denotes an unstored row.
    // Never serialized into a packet or used for delivery correlation.
    uint64_t store_sequence = 0;
    MeshProtocol protocol;
    ChannelId channel;
    NodeId from; // 0 for local messages
    NodeId peer; // conversation peer (0 for broadcast)
    MessageId msg_id;
    uint32_t timestamp; // Unix timestamp (seconds)
    std::string text;
    uint8_t team_location_icon; // Team location semantic icon id (0 = none)
    bool has_geo;
    int32_t geo_lat_e7;
    int32_t geo_lon_e7;
    ReticulumPeerIdentity reticulum_identity{};
    bool has_reticulum_lxmf_hash;
    uint8_t reticulum_lxmf_hash[kReticulumLxmfHashSize] = {};
    bool source_unverified;
    RxOrigin rx_origin;
    MessageStatus status;

    ChatMessage() : protocol(MeshProtocol::Meshtastic),
                    channel(ChannelId::PRIMARY), from(0), peer(0), msg_id(0),
                    timestamp(0),
                    team_location_icon(0),
                    has_geo(false),
                    geo_lat_e7(0),
                    geo_lon_e7(0),
                    has_reticulum_lxmf_hash(false),
                    source_unverified(false),
                    rx_origin(RxOrigin::Unknown),
                    status(MessageStatus::Incoming) {}
};

inline bool hasReticulumLxmfMessageHash(const ChatMessage& msg)
{
    return msg.protocol == MeshProtocol::Reticulum &&
           msg.has_reticulum_lxmf_hash &&
           !isAllZeroKeyBytes(msg.reticulum_lxmf_hash,
                              kReticulumLxmfHashSize);
}

inline ConversationId conversationIdForMessage(const ChatMessage& msg)
{
    ConversationId id(msg.channel, msg.peer, msg.protocol);
    if (msg.protocol == MeshProtocol::Reticulum &&
        hasReticulumDestinationIdentity(msg.reticulum_identity))
    {
        id.reticulum_identity = msg.reticulum_identity;
    }
    return id;
}

/**
 * @brief Conversation metadata for UI
 */
struct ConversationMeta
{
    ConversationId id;
    std::string name;
    std::string preview;
    uint32_t last_timestamp;
    int unread;
    ReticulumPeerIdentity reticulum_identity{};

    ConversationMeta() : id(), last_timestamp(0), unread(0) {}
};

/**
 * @brief Incoming text message from mesh
 */
struct MeshIncomingText
{
    ChannelId channel;
    NodeId from;
    NodeId to;
    MessageId msg_id;
    uint32_t timestamp;
    std::string text;
    uint8_t hop_limit; // Remaining hops
    bool encrypted;    // Whether message was encrypted
    ReticulumPeerIdentity reticulum_identity{};
    bool has_reticulum_lxmf_hash = false;
    uint8_t reticulum_lxmf_hash[kReticulumLxmfHashSize] = {};
    bool source_unverified = false;
    RxMeta rx_meta;
};

inline bool hasReticulumLxmfMessageHash(const MeshIncomingText& msg)
{
    return msg.has_reticulum_lxmf_hash &&
           !isAllZeroKeyBytes(msg.reticulum_lxmf_hash,
                              kReticulumLxmfHashSize);
}

/**
 * @brief Incoming non-text mesh payload
 */
struct MeshIncomingData
{
    uint32_t portnum;
    NodeId from;
    NodeId to;
    MessageId packet_id;
    uint32_t request_id;
    ChannelId channel;
    uint8_t channel_hash;
    uint8_t hop_limit;
    bool want_response;
    std::vector<uint8_t> payload;
    RxMeta rx_meta;

    MeshIncomingData()
        : portnum(0), from(0), to(0), packet_id(0), request_id(0),
          channel(ChannelId::PRIMARY), channel_hash(0), hop_limit(0xFF),
          want_response(false) {}
};

/**
 * @brief Mesh configuration
 */
enum class MeshCorePayloadSendProfile : uint8_t
{
    V1Only = 0,
    AutoPreferV2 = 1,
    V2Only = 2,
};

enum class MeshCoreForwardProfile : uint8_t
{
    Any = 0,
    MultibyteOnly = 1,
};

struct ReticulumGroupDestinationConfig
{
    bool enabled = false;
    char name[kReticulumGroupNameMaxLen] = {};
    ReticulumPeerIdentity identity{};
};

constexpr std::size_t kReticulumGatewayHostMaxLen = 63;
constexpr std::size_t kMeshCoreMqttHostMaxLen = 63;
constexpr std::size_t kMeshCoreMqttRootMaxLen = 63;
constexpr std::size_t kMeshCoreMqttUsernameMaxLen = 63;
constexpr std::size_t kMeshCoreMqttPasswordMaxLen = 63;

enum class ReticulumInterfacePolicy : uint8_t
{
    All = 0,
    LoRaOnly = 1,
    WifiGatewayOnly = 2,
};

enum class ReticulumCallWireProfile : uint8_t
{
    SidebandLxst = 0,
    MeshChatCallAudio = 1,
};

struct MeshConfig
{
    // Meshtastic radio configuration
    uint8_t region;           // LoRa region (0=US, 1=EU, etc.)
    bool use_preset;          // true: use modem_preset, false: use manual params
    uint8_t modem_preset;     // Modem preset index
    float bandwidth_khz;      // Manual bandwidth when use_preset=false
    uint8_t spread_factor;    // Manual SF when use_preset=false
    uint8_t coding_rate;      // Manual CR denominator (5..8) when use_preset=false
    int8_t tx_power;          // TX power in dBm
    uint8_t hop_limit;        // Maximum hop limit (1-7)
    bool tx_enabled;          // Disable TX when false
    bool override_duty_cycle; // Ignore duty cycle based throttling when true
    uint16_t channel_num;     // 0 = auto hash, otherwise 1..N channel slot
    float frequency_offset_mhz;
    float override_frequency_mhz; // 0 = disabled
    bool enable_relay;            // Reserved relay switch (not currently routed)
    bool ignore_mqtt;             // Ignore incoming packets that arrived via MQTT
    bool config_ok_to_mqtt;       // Set ok_to_mqtt bit on outgoing packets

    // Meshtastic channel identity and encryption keys
    char primary_channel_name[32];
    char secondary_channel_name[32];
    uint32_t primary_channel_id;
    uint32_t secondary_channel_id;
    uint8_t primary_key[kMeshtasticChannelKeyMaxLen];   // Meshtastic PSK storage; MeshCore uses first 16 bytes.
    uint8_t primary_key_len;                            // Meshtastic PSK length: 0, 16, or 32.
    uint8_t secondary_key[kMeshtasticChannelKeyMaxLen]; // Meshtastic PSK storage; MeshCore uses first 16 bytes.
    uint8_t secondary_key_len;                          // Meshtastic PSK length: 0, 16, or 32.

    // MeshCore radio/channel tuning
    uint8_t meshcore_region_preset; // 0=Custom, >0 preset id
    float meshcore_freq_mhz;
    float meshcore_bw_khz;
    uint8_t meshcore_sf;
    uint8_t meshcore_cr;
    bool meshcore_client_repeat;
    float meshcore_rx_delay_base;
    float meshcore_airtime_factor;
    uint8_t meshcore_flood_max;
    bool meshcore_multi_acks;
    MeshCorePayloadSendProfile meshcore_send_profile;
    MeshCoreForwardProfile meshcore_forward_profile;
    uint8_t meshcore_channel_slot;
    MeshCoreChannelConfig meshcore_channels[kMeshCoreChannelMaxCount];
    char meshcore_channel_name[32]; // Legacy mirror of the active MeshCore channel name.
    bool meshcore_mqtt_enabled;
    bool meshcore_mqtt_uplink_enabled;
    bool meshcore_mqtt_downlink_enabled;
    char meshcore_mqtt_host[kMeshCoreMqttHostMaxLen + 1];
    uint16_t meshcore_mqtt_port;
    char meshcore_mqtt_root[kMeshCoreMqttRootMaxLen + 1];
    char meshcore_mqtt_username[kMeshCoreMqttUsernameMaxLen + 1];
    char meshcore_mqtt_password[kMeshCoreMqttPasswordMaxLen + 1];

    // Reticulum bearer strategy. The user-facing protocol remains Reticulum;
    // legacy booleans are the persisted projection of reticulum_interface_policy.
    bool reticulum_lora_enabled;
    bool reticulum_wifi_gateway_enabled;
    bool reticulum_wifi_auto_connect;
    bool reticulum_anonymous_peer;
    char reticulum_wifi_gateway_host[kReticulumGatewayHostMaxLen + 1];
    uint16_t reticulum_wifi_gateway_port;
    ReticulumInterfacePolicy reticulum_interface_policy;
    bool reticulum_allow_location_requests;
    ReticulumGroupDestinationConfig reticulum_groups[kReticulumGroupDestinationMaxCount];

    MeshConfig()
        : region(0),
          use_preset(true),
          modem_preset(0),
          bandwidth_khz(250.0f),
          spread_factor(11),
          coding_rate(5),
          tx_power(14),
          hop_limit(2),
          tx_enabled(true),
          override_duty_cycle(false),
          channel_num(0),
          frequency_offset_mhz(0.0f),
          override_frequency_mhz(0.0f),
          enable_relay(true),
          ignore_mqtt(false),
          config_ok_to_mqtt(false),
          primary_channel_id(0),
          secondary_channel_id(0),
          primary_key_len(0),
          secondary_key_len(0),
          meshcore_region_preset(0),
          meshcore_freq_mhz(915.0f),
          meshcore_bw_khz(125.0f),
          meshcore_sf(9),
          meshcore_cr(5),
          meshcore_client_repeat(false),
          meshcore_rx_delay_base(0.0f),
          meshcore_airtime_factor(1.0f),
          meshcore_flood_max(16),
          meshcore_multi_acks(false),
          meshcore_send_profile(MeshCorePayloadSendProfile::AutoPreferV2),
          meshcore_forward_profile(MeshCoreForwardProfile::MultibyteOnly),
          meshcore_channel_slot(0),
          meshcore_mqtt_enabled(false),
          meshcore_mqtt_uplink_enabled(true),
          meshcore_mqtt_downlink_enabled(true),
          meshcore_mqtt_port(1883),
          reticulum_lora_enabled(true),
          reticulum_wifi_gateway_enabled(true),
          reticulum_wifi_auto_connect(true),
          reticulum_anonymous_peer(false),
          reticulum_wifi_gateway_port(4242),
          reticulum_interface_policy(ReticulumInterfacePolicy::All),
          reticulum_allow_location_requests(false)
    {
        strncpy(primary_channel_name, "LongFast", sizeof(primary_channel_name) - 1);
        primary_channel_name[sizeof(primary_channel_name) - 1] = '\0';
        strncpy(secondary_channel_name, "Secondary", sizeof(secondary_channel_name) - 1);
        secondary_channel_name[sizeof(secondary_channel_name) - 1] = '\0';
        memset(primary_key, 0, sizeof(primary_key));
        memset(secondary_key, 0, sizeof(secondary_key));
        resetMeshCoreChannels();
        meshcore_mqtt_host[0] = '\0';
        strncpy(meshcore_mqtt_root, "meshcore", sizeof(meshcore_mqtt_root) - 1);
        meshcore_mqtt_root[sizeof(meshcore_mqtt_root) - 1] = '\0';
        meshcore_mqtt_username[0] = '\0';
        meshcore_mqtt_password[0] = '\0';
        reticulum_wifi_gateway_host[0] = '\0';
    }

    MeshCoreChannelConfig& meshCoreChannel(uint8_t slot)
    {
        return meshcore_channels[normalizeMeshCoreChannelSlot(slot)];
    }

    const MeshCoreChannelConfig& meshCoreChannel(uint8_t slot) const
    {
        return meshcore_channels[normalizeMeshCoreChannelSlot(slot)];
    }

    MeshCoreChannelConfig& activeMeshCoreChannel()
    {
        return meshCoreChannel(meshcore_channel_slot);
    }

    const MeshCoreChannelConfig& activeMeshCoreChannel() const
    {
        return meshCoreChannel(meshcore_channel_slot);
    }

    void syncMeshCoreLegacyChannelMirror()
    {
        meshcore_channel_slot = normalizeMeshCoreChannelSlot(meshcore_channel_slot);
        const MeshCoreChannelConfig& active = activeMeshCoreChannel();
        std::memcpy(meshcore_channel_name, active.name, sizeof(meshcore_channel_name));
        meshcore_channel_name[sizeof(meshcore_channel_name) - 1] = '\0';
        std::memset(secondary_key, 0, sizeof(secondary_key));
        std::memcpy(secondary_key, active.key, kMeshCoreChannelKeyLen);
    }

    void importMeshCoreLegacyChannelMirror()
    {
        meshcore_channel_slot = normalizeMeshCoreChannelSlot(meshcore_channel_slot);
        MeshCoreChannelConfig& active = activeMeshCoreChannel();
        if (meshcore_channel_name[0] != '\0')
        {
            std::memcpy(active.name, meshcore_channel_name, sizeof(active.name));
            active.name[sizeof(active.name) - 1] = '\0';
        }
        if (!isAllZeroKeyBytes(secondary_key, kMeshCoreChannelKeyLen))
        {
            std::memcpy(active.key, secondary_key, kMeshCoreChannelKeyLen);
        }
        if (meshcore_channel_slot == 0)
        {
            active.enabled = true;
        }
        else if (active.name[0] != '\0' ||
                 !isAllZeroKeyBytes(active.key, kMeshCoreChannelKeyLen))
        {
            active.enabled = true;
        }
        syncMeshCoreLegacyChannelMirror();
    }

    void resetMeshCoreChannels()
    {
        meshcore_channel_slot = 0;
        for (std::size_t index = 0; index < kMeshCoreChannelMaxCount; ++index)
        {
            meshcore_channels[index] = MeshCoreChannelConfig();
        }
        meshcore_channels[0].enabled = true;
        std::strncpy(meshcore_channels[0].name, "Public", sizeof(meshcore_channels[0].name) - 1);
        meshcore_channels[0].name[sizeof(meshcore_channels[0].name) - 1] = '\0';
        syncMeshCoreLegacyChannelMirror();
    }
};

} // namespace chat
