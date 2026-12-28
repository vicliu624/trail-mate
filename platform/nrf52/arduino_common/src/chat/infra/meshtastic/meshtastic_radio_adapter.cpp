#include "platform/nrf52/arduino_common/chat/infra/meshtastic/meshtastic_radio_adapter.h"

#include "chat/domain/contact_types.h"
#include "chat/infra/meshtastic/mt_codec_pb.h"
#include "chat/infra/meshtastic/mt_node_payload.h"
#include "chat/infra/meshtastic/mt_packet_wire.h"
#include "chat/infra/meshtastic/mt_pki_crypto.h"
#include "chat/infra/meshtastic/mt_protocol_helpers.h"
#include "chat/infra/meshtastic/mt_radio_config.h"
#include "chat/infra/meshtastic/mt_region.h"
#include "chat/runtime/meshtastic_position_core.h"
#include "chat/runtime/meshtastic_protocol_policy.h"
#include "chat/runtime/meshtastic_self_announcement_core.h"
#include "chat/runtime/self_identity_policy.h"
#include "chat/usecase/node_observations.h"
#include "meshtastic/mqtt.pb.h"
#include "platform/nrf52/arduino_common/chat/infra/radio_packet_io.h"
#include "platform/nrf52/arduino_common/device_identity.h"
#include "platform/nrf52/arduino_common/mesh/nrf52_settings_mesh_identity_store.h"
#include "platform/nrf52/arduino_common/sys/event_bus.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/settings_store.h"
#include "sys/clock.h"

#include <Arduino.h>
#include <Curve25519.h>
#include <RNG.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <string>
#include <type_traits>
#include <vector>

namespace platform::nrf52::arduino_common::chat::meshtastic
{
namespace
{
constexpr uint32_t kPacketHistoryTimeoutMs = 10UL * 60UL * 1000UL;
constexpr uint8_t kDefaultNextHopRetries = 2;
constexpr uint8_t kDefaultAckRetries = 3;
constexpr uint32_t kRetransmitIntervalMs = 1500;
constexpr uint32_t kImplicitAckTimeoutMs = 15000;
constexpr uint32_t kNodeInfoIntervalMs = 3UL * 60UL * 60UL * 1000UL;
constexpr uint32_t kKeyVerificationTimeoutMs = 60000UL;
constexpr uint32_t kPkiNodeSaveDebounceMs = 2000UL;
constexpr ::chat::NodeId kBroadcastNode = 0xFFFFFFFFUL;
constexpr uint8_t kDefaultPskIndex = 1;
constexpr uint8_t kBitfieldWantResponseMask = 0x02U;

using ::chat::meshtastic::allowPkiForPortnum;
using ::chat::meshtastic::computeKeyVerificationHashes;
using ::chat::meshtastic::expandShortPsk;
using ::chat::meshtastic::fillDecodedPacketCommon;
using ::chat::meshtastic::hashSharedKey;
using ::chat::meshtastic::initPkiNonce;
using ::chat::meshtastic::isZeroKey;
using ::chat::meshtastic::keyVerificationStage;
using ::chat::meshtastic::makeEncryptedPacketFromWire;
using ::chat::meshtastic::readPbString;
using ::chat::meshtastic::requirePkiForDirectPort;
using ::chat::meshtastic::shouldSetAirWantAck;
using ::chat::meshtastic::toHex;

void logMeshtasticRx(const char* format, ...);
uint32_t nowSeconds();

::chat::delivery::SendFailureKind failureKindFromRoutingError(
    meshtastic_Routing_Error reason)
{
    switch (reason)
    {
    case meshtastic_Routing_Error_NONE:
        return ::chat::delivery::SendFailureKind::None;
    case meshtastic_Routing_Error_TIMEOUT:
    case meshtastic_Routing_Error_MAX_RETRANSMIT:
    case meshtastic_Routing_Error_NO_RESPONSE:
    case meshtastic_Routing_Error_NO_ROUTE:
        return ::chat::delivery::SendFailureKind::AckTimeout;
    case meshtastic_Routing_Error_NO_INTERFACE:
    case meshtastic_Routing_Error_DUTY_CYCLE_LIMIT:
    case meshtastic_Routing_Error_RATE_LIMIT_EXCEEDED:
        return ::chat::delivery::SendFailureKind::RadioSendFailed;
    case meshtastic_Routing_Error_NO_CHANNEL:
        return ::chat::delivery::SendFailureKind::ChannelKeyMissing;
    case meshtastic_Routing_Error_PKI_UNKNOWN_PUBKEY:
    case meshtastic_Routing_Error_PKI_FAILED:
        return ::chat::delivery::SendFailureKind::PeerKeyMissing;
    case meshtastic_Routing_Error_GOT_NAK:
    case meshtastic_Routing_Error_BAD_REQUEST:
    case meshtastic_Routing_Error_NOT_AUTHORIZED:
    case meshtastic_Routing_Error_ADMIN_BAD_SESSION_KEY:
    case meshtastic_Routing_Error_ADMIN_PUBLIC_KEY_UNAUTHORIZED:
    case meshtastic_Routing_Error_TOO_LARGE:
        return ::chat::delivery::SendFailureKind::Rejected;
    }
    return ::chat::delivery::SendFailureKind::Unknown;
}

void logMeshtasticRx(const char* format, ...)
{
    char buffer[192] = {};
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.print(buffer);
    Serial2.print(buffer);
}

void toHexString(const uint8_t* data, size_t len, char* out, size_t out_len, size_t max_len = 64)
{
    if (!out || out_len == 0)
    {
        return;
    }

    out[0] = '\0';
    if (!data || len == 0)
    {
        return;
    }

    static constexpr char kHex[] = "0123456789ABCDEF";
    const size_t capped = std::min(len, max_len);
    size_t pos = 0;
    for (size_t i = 0; i < capped && pos + 2 < out_len; ++i)
    {
        const uint8_t b = data[i];
        out[pos++] = kHex[(b >> 4) & 0x0F];
        out[pos++] = kHex[b & 0x0F];
    }
    if (capped < len && pos + 2 < out_len)
    {
        out[pos++] = '.';
        out[pos++] = '.';
    }
    out[pos] = '\0';
}

std::array<uint8_t, 6> readMac()
{
    return device_identity::deriveMacAddressFromDeviceAddress(NRF_FICR->DEVICEADDR[0],
                                                              NRF_FICR->DEVICEADDR[1]);
}

const uint8_t* selectKey(const ::chat::MeshConfig& config,
                         ::chat::ChannelId channel,
                         size_t* out_len)
{
    if (out_len)
    {
        *out_len = 0;
    }

    if (channel == ::chat::ChannelId::SECONDARY)
    {
        const uint8_t key_len = ::chat::normalizeMeshtasticChannelKeyLen(config.secondary_key,
                                                                         sizeof(config.secondary_key),
                                                                         config.secondary_key_len);
        if (key_len > 0)
        {
            if (out_len)
            {
                *out_len = key_len;
            }
            return config.secondary_key;
        }
        return nullptr;
    }

    const uint8_t key_len = ::chat::normalizeMeshtasticChannelKeyLen(config.primary_key,
                                                                     sizeof(config.primary_key),
                                                                     config.primary_key_len);
    if (key_len > 0)
    {
        if (out_len)
        {
            *out_len = key_len;
        }
        return config.primary_key;
    }

    static uint8_t default_primary_psk[16] = {};
    size_t expanded_len = 0;
    expandShortPsk(kDefaultPskIndex, default_primary_psk, &expanded_len);
    if (out_len)
    {
        *out_len = expanded_len;
    }
    return expanded_len > 0 ? default_primary_psk : nullptr;
}

const char* channelNameFor(const ::chat::MeshConfig& config, ::chat::ChannelId channel)
{
    return ::chat::meshtastic::channelName(config, channel);
}

const char* channelDebugLabel(::chat::ChannelId channel)
{
    return (channel == ::chat::ChannelId::SECONDARY) ? "secondary" : "primary";
}

uint8_t channelHashFor(const ::chat::MeshConfig& config, ::chat::ChannelId channel)
{
    size_t key_len = 0;
    const uint8_t* key = selectKey(config, channel, &key_len);
    return ::chat::meshtastic::computeChannelHash(channelNameFor(config, channel), key, key_len);
}

bool decodeMeshtasticData(const uint8_t* plain, size_t plain_len, meshtastic_Data* out_decoded)
{
    if (!plain || plain_len == 0 || !out_decoded)
    {
        return false;
    }

    *out_decoded = meshtastic_Data_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(plain, plain_len);
    return pb_decode(&stream, meshtastic_Data_fields, out_decoded);
}

bool isPlausibleDecodedData(const meshtastic_Data& decoded)
{
    if (decoded.portnum == meshtastic_PortNum_UNKNOWN_APP ||
        decoded.portnum > meshtastic_PortNum_MAX)
    {
        return false;
    }

    return decoded.payload.size > 0 ||
           decoded.request_id != 0 ||
           decoded.reply_id != 0 ||
           decoded.want_response ||
           decoded.has_bitfield ||
           decoded.portnum == meshtastic_PortNum_ROUTING_APP;
}

bool tryDecodeWithChannelKey(const ::chat::MeshConfig& config,
                             ::chat::ChannelId channel,
                             const ::chat::meshtastic::PacketHeaderWire& header,
                             const uint8_t* payload,
                             size_t payload_size,
                             uint8_t* out_plain,
                             size_t* inout_plain_len,
                             meshtastic_Data* out_decoded,
                             const uint8_t** out_key,
                             size_t* out_key_len)
{
    if (!out_decoded)
    {
        return false;
    }

    if (!payload || !out_plain || !inout_plain_len || !out_decoded)
    {
        return false;
    }

    size_t key_len = 0;
    const uint8_t* key = selectKey(config, channel, &key_len);
    size_t plain_len = *inout_plain_len;

    if (key && key_len > 0)
    {
        if (!::chat::meshtastic::decryptPayload(header,
                                                payload,
                                                payload_size,
                                                key,
                                                key_len,
                                                out_plain,
                                                &plain_len))
        {
            return false;
        }
    }
    else
    {
        if (plain_len < payload_size)
        {
            *inout_plain_len = payload_size;
            return false;
        }

        std::memcpy(out_plain, payload, payload_size);
        plain_len = payload_size;
    }

    *out_decoded = meshtastic_Data_init_zero;
    if (!decodeMeshtasticData(out_plain, plain_len, out_decoded) ||
        !isPlausibleDecodedData(*out_decoded))
    {
        return false;
    }

    *inout_plain_len = plain_len;
    if (out_key)
    {
        *out_key = key;
    }
    if (out_key_len)
    {
        *out_key_len = key_len;
    }
    return true;
}

bool resolvePacketWithKnownKeys(const ::chat::MeshConfig& config,
                                const ::chat::meshtastic::PacketHeaderWire& header,
                                const uint8_t* payload,
                                size_t payload_size,
                                bool skip_channel,
                                ::chat::ChannelId skipped,
                                ::chat::ChannelId* out_channel,
                                const uint8_t** out_key,
                                size_t* out_key_len,
                                uint8_t* out_plain,
                                size_t* inout_plain_len,
                                meshtastic_Data* out_decoded)
{
    if (!out_decoded)
    {
        return false;
    }

    static constexpr ::chat::ChannelId kCandidates[] = {
        ::chat::ChannelId::PRIMARY,
        ::chat::ChannelId::SECONDARY,
    };

    for (::chat::ChannelId candidate : kCandidates)
    {
        if (skip_channel && candidate == skipped)
        {
            continue;
        }

        size_t candidate_plain_len = *inout_plain_len;
        const uint8_t* key = nullptr;
        size_t key_len = 0;
        if (!tryDecodeWithChannelKey(config,
                                     candidate,
                                     header,
                                     payload,
                                     payload_size,
                                     out_plain,
                                     &candidate_plain_len,
                                     out_decoded,
                                     &key,
                                     &key_len))
        {
            continue;
        }

        *inout_plain_len = candidate_plain_len;
        if (out_channel)
        {
            *out_channel = candidate;
        }
        if (out_key)
        {
            *out_key = key;
        }
        if (out_key_len)
        {
            *out_key_len = key_len;
        }
        return true;
    }

    return false;
}

const uint8_t* selectKeyByHash(const ::chat::MeshConfig& config,
                               uint8_t channel_hash,
                               size_t* out_len,
                               ::chat::ChannelId* out_channel)
{
    if (out_len)
    {
        *out_len = 0;
    }
    if (out_channel)
    {
        *out_channel = ::chat::ChannelId::PRIMARY;
    }

    size_t key_len = 0;
    const uint8_t* key = selectKey(config, ::chat::ChannelId::PRIMARY, &key_len);
    if (::chat::meshtastic::computeChannelHash(channelNameFor(config, ::chat::ChannelId::PRIMARY),
                                               key,
                                               key_len) == channel_hash)
    {
        if (out_len)
        {
            *out_len = key_len;
        }
        return key;
    }

    key = selectKey(config, ::chat::ChannelId::SECONDARY, &key_len);
    if (::chat::meshtastic::computeChannelHash(channelNameFor(config, ::chat::ChannelId::SECONDARY),
                                               key,
                                               key_len) == channel_hash)
    {
        if (out_len)
        {
            *out_len = key_len;
        }
        if (out_channel)
        {
            *out_channel = ::chat::ChannelId::SECONDARY;
        }
        return key;
    }

    return nullptr;
}

uint32_t nowSeconds()
{
    return sys::epoch_seconds_now();
}

::chat::runtime::MeshtasticPositionInput buildSelfPositionInput()
{
    return ::chat::runtime::currentPositionInput(platform::ui::gps::get_data(), nowSeconds());
}

} // namespace

MeshtasticRadioAdapter::MeshtasticRadioAdapter(const ::chat::runtime::SelfIdentityProvider* identity_provider,
                                               ::chat::contacts::ContactService* contact_service)
    : node_id_(device_identity::getSelfNodeId()),
      identity_provider_(identity_provider),
      contact_service_(contact_service)
{
    randomSeed(static_cast<unsigned long>(NRF_FICR->DEVICEADDR[0] ^ NRF_FICR->DEVICEADDR[1] ^ micros()));
    next_packet_id_ = static_cast<::chat::MessageId>(random(1, 0x7FFFFFFF));
    pki_ready_ = initPkiKeys();
    loadPkiNodeKeys();
}

::chat::MeshCapabilities MeshtasticRadioAdapter::getCapabilities() const
{
    ::chat::MeshCapabilities caps{};
    caps.supports_unicast_text = true;
    caps.supports_unicast_appdata = true;
    caps.supports_broadcast_appdata = true;
    caps.supports_appdata_ack = true;
    caps.provides_appdata_sender = true;
    caps.supports_node_info = true;
    caps.supports_pki = true;
    caps.supports_node_info_query = true;
    caps.supports_node_info_reply = true;
    caps.supports_node_info_reannounce = true;
    caps.supports_position_request = true;
    caps.supports_position_reply = true;
    caps.supports_trace_route_request = true;
    caps.supports_trace_route_reply = true;
    caps.supports_protocol_app_response = true;
    caps.supports_protocol_ack_tracking = true;
    return caps;
}

bool MeshtasticRadioAdapter::sendText(::chat::ChannelId channel, const std::string& text,
                                      ::chat::MessageId* out_msg_id, ::chat::NodeId peer)
{
    return sendTextWithId(channel, text, 0, out_msg_id, peer);
}

bool MeshtasticRadioAdapter::sendTextWithId(::chat::ChannelId channel, const std::string& text,
                                            ::chat::MessageId forced_msg_id,
                                            ::chat::MessageId* out_msg_id, ::chat::NodeId peer)
{
    if (!isReady() || text.empty() || !config_.tx_enabled)
    {
        return false;
    }

    ::chat::ChannelId out_channel = channel;
    if (encrypt_mode_ == 0 || encrypt_mode_ == 2)
    {
        out_channel = ::chat::ChannelId::PRIMARY;
    }

    if (requirePkiForDirectPort((peer == 0) ? kBroadcastNode : peer,
                                meshtastic_PortNum_TEXT_MESSAGE_APP))
    {
        const ::chat::MessageId packet_id = (forced_msg_id != 0) ? forced_msg_id : next_packet_id_;
        const bool ok = sendAppData(out_channel,
                                    meshtastic_PortNum_TEXT_MESSAGE_APP,
                                    reinterpret_cast<const uint8_t*>(text.data()),
                                    text.size(),
                                    peer,
                                    true,
                                    packet_id,
                                    false);
        if (ok && out_msg_id)
        {
            *out_msg_id = packet_id;
        }
        return ok;
    }

    auto& scratch = tx_scratch_;
    std::fill(scratch.app_data.begin(), scratch.app_data.end(), 0);
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);
    uint8_t* payload = scratch.app_data.data();
    size_t payload_size = scratch.app_data.size();
    const ::chat::MessageId packet_id = (forced_msg_id != 0) ? forced_msg_id : next_packet_id_++;
    if (forced_msg_id != 0 && forced_msg_id >= next_packet_id_)
    {
        next_packet_id_ = forced_msg_id + 1;
        if (next_packet_id_ == 0)
        {
            next_packet_id_ = 1;
        }
    }
    const ::chat::NodeId dest = (peer == 0) ? kBroadcastNode : peer;
    if (!::chat::meshtastic::encodeTextMessage(out_channel,
                                               text,
                                               node_id_,
                                               packet_id,
                                               dest,
                                               payload,
                                               &payload_size))
    {
        return false;
    }

    size_t key_len = 0;
    const uint8_t* key = selectKey(config_, out_channel, &key_len);
    const uint8_t channel_hash = ::chat::meshtastic::computeChannelHash(channelNameFor(config_, out_channel),
                                                                        key,
                                                                        key_len);
    const bool track_ack = true;
    const bool air_want_ack = shouldSetAirWantAck(dest, track_ack);

    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    if (!::chat::meshtastic::buildWirePacket(payload,
                                             payload_size,
                                             node_id_,
                                             packet_id,
                                             dest,
                                             channel_hash,
                                             config_.hop_limit,
                                             air_want_ack,
                                             key,
                                             key_len,
                                             wire,
                                             &wire_size))
    {
        return false;
    }

    meshtastic_Data& mqtt_data = scratch.decoded;
    mqtt_data = meshtastic_Data_init_default;
    mqtt_data.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    mqtt_data.want_response = false;
    mqtt_data.dest = dest;
    mqtt_data.source = node_id_;
    mqtt_data.has_bitfield = true;
    mqtt_data.payload.size = std::min(text.size(), sizeof(mqtt_data.payload.bytes));
    if (mqtt_data.payload.size > 0)
    {
        std::memcpy(mqtt_data.payload.bytes, text.data(), mqtt_data.payload.size);
    }

    if (!transmitPreparedWire(wire, wire_size, out_channel, &mqtt_data, track_ack, true, 0, true))
    {
        return false;
    }

    if (out_msg_id)
    {
        *out_msg_id = packet_id;
    }
    return true;
}

bool MeshtasticRadioAdapter::pollIncomingText(::chat::MeshIncomingText* out)
{
    return text_queue_.pop(out);
}

bool MeshtasticRadioAdapter::sendAppData(::chat::ChannelId channel, uint32_t portnum,
                                         const uint8_t* payload, size_t len,
                                         ::chat::NodeId dest, bool want_ack,
                                         ::chat::MessageId packet_id,
                                         bool want_response)
{
    if (!isReady() || (len > 0 && !payload) || !config_.tx_enabled)
    {
        return false;
    }

    ::chat::ChannelId out_channel = channel;
    if (encrypt_mode_ == 0 || encrypt_mode_ == 2)
    {
        out_channel = ::chat::ChannelId::PRIMARY;
    }

    const auto send_policy =
        ::chat::runtime::resolveMeshtasticAppDataSendPolicy(dest, want_ack, want_response);
    const bool effective_want_response = send_policy.effective_want_response;

    auto& scratch = tx_scratch_;
    std::fill(scratch.app_data.begin(), scratch.app_data.end(), 0);
    std::fill(scratch.aux_data.begin(), scratch.aux_data.end(), 0);
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);
    uint8_t* data_pb = scratch.app_data.data();
    size_t data_pb_size = scratch.app_data.size();
    if (!::chat::meshtastic::encodeAppData(portnum, payload, len, effective_want_response, data_pb, &data_pb_size))
    {
        return false;
    }

    if (packet_id == 0)
    {
        packet_id = next_packet_id_++;
    }
    else if (packet_id >= next_packet_id_)
    {
        next_packet_id_ = packet_id + 1;
        if (next_packet_id_ == 0)
        {
            next_packet_id_ = 1;
        }
    }

    const ::chat::NodeId wire_dest = send_policy.wire_dest;
    size_t key_len = 0;
    const uint8_t* key = selectKey(config_, out_channel, &key_len);
    uint8_t channel_hash = ::chat::meshtastic::computeChannelHash(channelNameFor(config_, out_channel),
                                                                  key,
                                                                  key_len);
    const uint8_t* wire_payload = data_pb;
    size_t wire_payload_len = data_pb_size;
    bool use_pki = false;
    bool wire_want_ack = send_policy.wire_want_ack;
    bool track_ack = send_policy.track_ack;
    if (requirePkiForDirectPort(wire_dest, portnum))
    {
        if (!pki_ready_ || !allowPkiForPortnum(portnum) || !hasPkiKey(wire_dest))
        {
            return false;
        }

        uint8_t* pki_buf = scratch.aux_data.data();
        size_t pki_len = scratch.aux_data.size();
        if (!encryptPkiPayload(wire_dest, packet_id, data_pb, data_pb_size, pki_buf, &pki_len))
        {
            return false;
        }

        wire_payload = pki_buf;
        wire_payload_len = pki_len;
        key = nullptr;
        key_len = 0;
        channel_hash = 0;
        track_ack = true;
        wire_want_ack = true;
        use_pki = true;
    }

    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    if (!::chat::meshtastic::buildWirePacket(wire_payload,
                                             wire_payload_len,
                                             node_id_,
                                             packet_id,
                                             wire_dest,
                                             channel_hash,
                                             config_.hop_limit,
                                             wire_want_ack,
                                             key,
                                             key_len,
                                             wire,
                                             &wire_size))
    {
        return false;
    }

    meshtastic_Data& mqtt_data = scratch.decoded;
    mqtt_data = meshtastic_Data_init_default;
    mqtt_data.portnum = static_cast<meshtastic_PortNum>(portnum);
    mqtt_data.want_response = effective_want_response;
    mqtt_data.dest = wire_dest;
    mqtt_data.source = node_id_;
    mqtt_data.has_bitfield = true;
    mqtt_data.payload.size = std::min(len, sizeof(mqtt_data.payload.bytes));
    if (mqtt_data.payload.size > 0)
    {
        std::memcpy(mqtt_data.payload.bytes, payload, mqtt_data.payload.size);
    }

    return transmitPreparedWire(wire,
                                wire_size,
                                out_channel,
                                use_pki ? nullptr : &mqtt_data,
                                track_ack,
                                true,
                                0,
                                wire_want_ack);
}

bool MeshtasticRadioAdapter::pollIncomingData(::chat::MeshIncomingData* out)
{
    return data_queue_.pop(out);
}

bool MeshtasticRadioAdapter::requestNodeInfo(::chat::NodeId dest, bool want_response)
{
    return buildAndQueueNodeInfo(dest == 0 ? kBroadcastNode : dest, want_response, ::chat::ChannelId::PRIMARY);
}

bool MeshtasticRadioAdapter::startKeyVerification(::chat::NodeId node_id)
{
    updateKeyVerificationState();
    if (kv_state_ != KeyVerificationState::Idle)
    {
        return false;
    }
    if (!pki_ready_ || !findPkiNodeKey(node_id))
    {
        return false;
    }

    kv_remote_node_ = node_id;
    kv_nonce_ = static_cast<uint64_t>(random());
    kv_nonce_ms_ = millis();
    kv_security_number_ = 0;
    kv_hash1_.fill(0);
    kv_hash2_.fill(0);

    meshtastic_KeyVerification init = meshtastic_KeyVerification_init_zero;
    init.nonce = kv_nonce_;
    if (!sendKeyVerificationPacket(kv_remote_node_, init, true))
    {
        resetKeyVerificationState();
        return false;
    }

    kv_state_ = KeyVerificationState::SenderInitiated;
    return true;
}

bool MeshtasticRadioAdapter::submitKeyVerificationNumber(::chat::NodeId node_id, uint64_t nonce, uint32_t number)
{
    return processKeyVerificationNumber(node_id, nonce, number);
}

bool MeshtasticRadioAdapter::isPkiReady() const
{
    return pki_ready_;
}

bool MeshtasticRadioAdapter::hasPkiKey(::chat::NodeId dest) const
{
    return findPkiNodeKey(dest) != nullptr;
}

void MeshtasticRadioAdapter::applyConfig(const ::chat::MeshConfig& config)
{
    config_ = config;
}

void MeshtasticRadioAdapter::setUserInfo(const char* long_name, const char* short_name)
{
    long_name_ = long_name ? long_name : "";
    short_name_ = short_name ? short_name : "";
}

void MeshtasticRadioAdapter::setNetworkLimits(bool duty_cycle_enabled, uint8_t util_percent)
{
    (void)duty_cycle_enabled;
    (void)util_percent;
}

void MeshtasticRadioAdapter::setPrivacyConfig(uint8_t encrypt_mode)
{
    encrypt_mode_ = encrypt_mode;
    if (!pki_ready_)
    {
        pki_ready_ = initPkiKeys();
        loadPkiNodeKeys();
    }
}

bool MeshtasticRadioAdapter::isReady() const
{
    return ::platform::nrf52::arduino_common::chat::infra::radioPacketIo() != nullptr;
}

::chat::NodeId MeshtasticRadioAdapter::getNodeId() const
{
    return node_id_;
}

void MeshtasticRadioAdapter::setMqttProxySettings(const MqttProxySettings& settings)
{
    const bool changed = mqtt_proxy_settings_.enabled != settings.enabled ||
                         mqtt_proxy_settings_.proxy_to_client_enabled != settings.proxy_to_client_enabled ||
                         mqtt_proxy_settings_.encryption_enabled != settings.encryption_enabled ||
                         mqtt_proxy_settings_.primary_uplink_enabled != settings.primary_uplink_enabled ||
                         mqtt_proxy_settings_.primary_downlink_enabled != settings.primary_downlink_enabled ||
                         mqtt_proxy_settings_.secondary_uplink_enabled != settings.secondary_uplink_enabled ||
                         mqtt_proxy_settings_.secondary_downlink_enabled != settings.secondary_downlink_enabled ||
                         mqtt_proxy_settings_.root != settings.root ||
                         mqtt_proxy_settings_.primary_channel_id != settings.primary_channel_id ||
                         mqtt_proxy_settings_.secondary_channel_id != settings.secondary_channel_id;
    mqtt_proxy_settings_ = settings;
    if (changed)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] settings enabled=%u proxy=%u enc=%u root=%s "
                        "primary='%s' up=%u down=%u secondary='%s' up=%u down=%u\n",
                        mqtt_proxy_settings_.enabled ? 1U : 0U,
                        mqtt_proxy_settings_.proxy_to_client_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.encryption_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.root.c_str(),
                        mqtt_proxy_settings_.primary_channel_id.c_str(),
                        mqtt_proxy_settings_.primary_uplink_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.primary_downlink_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.secondary_channel_id.c_str(),
                        mqtt_proxy_settings_.secondary_uplink_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.secondary_downlink_enabled ? 1U : 0U);
    }
}

bool MeshtasticRadioAdapter::pollMqttProxyMessage(meshtastic_MqttClientProxyMessage* out)
{
    return mqtt_proxy_queue_.popOldest(out);
}

bool MeshtasticRadioAdapter::hasMqttProxyMessage() const
{
    return !mqtt_proxy_queue_.empty();
}

bool MeshtasticRadioAdapter::handleMqttProxyMessage(const meshtastic_MqttClientProxyMessage& msg)
{
    const bool is_data = msg.which_payload_variant == meshtastic_MqttClientProxyMessage_data_tag;
    const size_t data_size = is_data ? static_cast<size_t>(msg.payload_variant.data.size) : 0U;
    const auto inbound_reason = ::chat::meshtastic::validateMqttProxyInbound(
        mqtt_proxy_settings_, is_data, data_size > 0);
    if (inbound_reason != ::chat::meshtastic::MqttProxyRejectReason::None)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] proxy reject reason=%s variant=%u len=%u enabled=%u proxy=%u\n",
                        ::chat::meshtastic::mqttProxyRejectReasonName(inbound_reason),
                        static_cast<unsigned>(msg.which_payload_variant),
                        static_cast<unsigned>(data_size),
                        mqtt_proxy_settings_.enabled ? 1U : 0U,
                        mqtt_proxy_settings_.proxy_to_client_enabled ? 1U : 0U);
        return false;
    }

    const auto* data_field = &msg.payload_variant.data;
    auto& scratch = mqtt_downlink_scratch_;
    std::memset(&scratch.packet, 0, sizeof(scratch.packet));
    std::memset(scratch.channel_id, 0, sizeof(scratch.channel_id));
    std::memset(scratch.gateway_id, 0, sizeof(scratch.gateway_id));
    if (!decodeMqttServiceEnvelope(data_field->bytes, data_field->size,
                                   &scratch.packet,
                                   scratch.channel_id, sizeof(scratch.channel_id),
                                   scratch.gateway_id, sizeof(scratch.gateway_id)))
    {
        logMeshtasticRx("[nrf52][mt][mqtt] proxy reject reason=%s topic='%s' len=%u\n",
                        ::chat::meshtastic::mqttProxyRejectReasonName(
                            ::chat::meshtastic::MqttProxyRejectReason::DecodeFailed),
                        msg.topic,
                        static_cast<unsigned>(data_field->size));
        return false;
    }

    return enqueueMqttEnvelope(scratch.packet, scratch.channel_id, scratch.gateway_id);
}

bool MeshtasticRadioAdapter::pollIncomingRawPacket(uint8_t* out_data, size_t& out_len, size_t max_len)
{
    if (!has_pending_raw_packet_ || !out_data || max_len == 0)
    {
        out_len = 0;
        return false;
    }

    const size_t copy_len = (last_raw_packet_len_ < max_len) ? last_raw_packet_len_ : max_len;
    std::memcpy(out_data, last_raw_packet_, copy_len);
    out_len = copy_len;
    has_pending_raw_packet_ = false;
    return true;
}

void MeshtasticRadioAdapter::handleRawPacket(const uint8_t* data, size_t size)
{
    if (!data || size == 0)
    {
        return;
    }

    if (size <= sizeof(last_raw_packet_))
    {
        std::memcpy(last_raw_packet_, data, size);
        last_raw_packet_len_ = size;
        has_pending_raw_packet_ = true;
    }

    // Keep large protobuf scratch buffers off the task stack. This path can nest
    // MQTT proxy packaging and BLE forwarding on nRF52.
    auto& rx = rx_scratch_;
    std::memset(&rx.header, 0, sizeof(rx.header));
    std::fill(rx.payload.begin(), rx.payload.end(), 0);
    std::fill(rx.plain.begin(), rx.plain.end(), 0);
    std::memset(&rx.decoded, 0, sizeof(rx.decoded));

    auto& header = rx.header;
    uint8_t* payload = rx.payload.data();
    size_t payload_size = rx.payload.size();
    if (!::chat::meshtastic::parseWirePacket(data, size, &header, payload, &payload_size))
    {
        logMeshtasticRx("[gat562][mt] parse fail len=%u\n", static_cast<unsigned>(size));
        return;
    }

    HistoryResult history{};
    if (header.from != node_id_)
    {
        history = updatePacketHistory(header, true);
        if (history.seen_recently && !history.was_upgraded)
        {
            logMeshtasticRx("[gat562][mt] dedup from=%08lX id=%lu relay=%u ch=%u\n",
                            static_cast<unsigned long>(header.from),
                            static_cast<unsigned long>(header.id),
                            static_cast<unsigned>(header.relay_node),
                            static_cast<unsigned>(header.channel));
            return;
        }
    }

    uint8_t* plain = rx.plain.data();
    size_t plain_len = rx.plain.size();
    ::chat::ChannelId channel = ::chat::ChannelId::PRIMARY;
    size_t key_len = 0;
    const uint8_t* key = selectKeyByHash(config_, header.channel, &key_len, &channel);
    const uint8_t primary_hash = channelHashFor(config_, ::chat::ChannelId::PRIMARY);
    const uint8_t secondary_hash = channelHashFor(config_, ::chat::ChannelId::SECONDARY);
    const bool want_ack_flag = (header.flags & ::chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK) != 0;

    auto& decoded = rx.decoded;
    bool decoded_ok = false;

    if (header.channel == 0)
    {
        (void)getNodeLastChannel(header.from, &channel);

        if (header.to != node_id_ || header.to == kBroadcastNode || payload_size <= 12)
        {
            return;
        }

        if (!pki_ready_)
        {
            (void)primary_hash;
            (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::LocalPkiNotReady,
                                   header.from,
                                   header.id,
                                   ::chat::ChannelId::PRIMARY);
            return;
        }

        if (!decryptPkiPayload(header.from, header.id, payload, payload_size, plain, &plain_len))
        {
            return;
        }
    }
    else if (!key)
    {
        if (!resolvePacketWithKnownKeys(config_,
                                        header,
                                        payload,
                                        payload_size,
                                        false,
                                        ::chat::ChannelId::PRIMARY,
                                        &channel,
                                        &key,
                                        &key_len,
                                        plain,
                                        &plain_len,
                                        &decoded))
        {
            logMeshtasticRx("[gat562][mt] unknown channel from=%08lX to=%08lX id=%lu ch=%u local[p=%u s=%u]\n",
                            static_cast<unsigned long>(header.from),
                            static_cast<unsigned long>(header.to),
                            static_cast<unsigned long>(header.id),
                            static_cast<unsigned>(header.channel),
                            static_cast<unsigned>(primary_hash),
                            static_cast<unsigned>(secondary_hash));
            return;
        }

        decoded_ok = true;
        logMeshtasticRx("[gat562][mt] channel fallback from=%08lX to=%08lX id=%lu rx_ch=%u local[p=%u s=%u] via=%s\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.to),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(header.channel),
                        static_cast<unsigned>(primary_hash),
                        static_cast<unsigned>(secondary_hash),
                        channelDebugLabel(channel));
    }
    else if (!::chat::meshtastic::decryptPayload(header, payload, payload_size,
                                                 key, key_len, plain, &plain_len))
    {
        logMeshtasticRx("[gat562][mt] decrypt fail from=%08lX to=%08lX id=%lu ch=%u key=%u ack=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.to),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(header.channel),
                        static_cast<unsigned>(key_len),
                        static_cast<unsigned>(want_ack_flag ? 1U : 0U));

        if (header.to == node_id_ && want_ack_flag)
        {
            if (header.channel == 0)
            {
                (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::PeerKeyMissing,
                                       header.from,
                                       header.id,
                                       ::chat::ChannelId::PRIMARY);
            }
            else if (header.channel != primary_hash && header.channel != secondary_hash)
            {
                (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::LocalNoChannel,
                                       header.from,
                                       header.id,
                                       ::chat::ChannelId::PRIMARY);
            }
        }
        return;
    }

    const uint8_t hop_limit = header.flags & ::chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
    const uint8_t hop_start =
        (header.flags & ::chat::meshtastic::PACKET_FLAGS_HOP_START_MASK) >>
        ::chat::meshtastic::PACKET_FLAGS_HOP_START_SHIFT;
    const bool is_broadcast = (header.to == kBroadcastNode);
    const bool to_us = (header.to == node_id_);
    const bool to_us_or_broadcast = to_us || is_broadcast;

    if (header.from == node_id_)
    {
        const uint64_t key = pendingKey(header.from, header.id);
        if (is_broadcast && pending_retransmits_.find(key))
        {
            logMeshtasticRx("[gat562][mt] implicit-ack observed self-broadcast id=%08lX relay=%u next=%u ch=%u\n",
                            static_cast<unsigned long>(header.id),
                            static_cast<unsigned>(header.relay_node),
                            static_cast<unsigned>(header.next_hop),
                            static_cast<unsigned>(header.channel));
            ::chat::RxMeta implicit_rx{};
            implicit_rx.rx_timestamp_ms = millis();
            implicit_rx.rx_timestamp_s = nowSeconds();
            implicit_rx.time_source = ::chat::RxTimeSource::DeviceUtc;
            implicit_rx.origin = ::chat::RxOrigin::Mesh;
            implicit_rx.channel_hash = header.channel;
            implicit_rx.next_hop = header.next_hop;
            implicit_rx.relay_node = header.relay_node;
            pending_retransmits_.erase(key);
            emitRoutingResult(header.id,
                              meshtastic_Routing_Error_NONE,
                              node_id_,
                              node_id_,
                              channel,
                              header.channel,
                              &implicit_rx);
            return;
        }

        logMeshtasticRx("[gat562][mt] self drop from=%08lX id=%lu relay=%u ch=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(header.relay_node),
                        static_cast<unsigned>(header.channel));
        return;
    }

    ::chat::RxMeta rx_meta{};
    rx_meta.rx_timestamp_ms = millis();
    rx_meta.rx_timestamp_s = nowSeconds();
    rx_meta.time_source = ::chat::RxTimeSource::DeviceUtc;
    rx_meta.from_is =
        (header.flags & ::chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK) != 0;
    rx_meta.origin = rx_meta.from_is ? ::chat::RxOrigin::External : ::chat::RxOrigin::Mesh;
    rx_meta.direct = (::chat::meshtastic::computeHopsAway(header.flags) == 0);
    rx_meta.hop_count = (hop_start >= hop_limit) ? static_cast<uint8_t>(hop_start - hop_limit) : 0;
    rx_meta.hop_limit = hop_limit;
    rx_meta.channel_hash = header.channel;
    rx_meta.wire_flags = header.flags;
    if (!std::isnan(last_rx_rssi_))
    {
        rx_meta.rssi_dbm_x10 = static_cast<int16_t>(last_rx_rssi_ * 10.0f);
    }
    if (!std::isnan(last_rx_snr_))
    {
        rx_meta.snr_db_x10 = static_cast<int16_t>(last_rx_snr_ * 10.0f);
    }
    rx_meta.next_hop = header.next_hop;
    rx_meta.relay_node = header.relay_node;

    if (!decoded_ok)
    {
        decoded_ok = decodeMeshtasticData(plain, plain_len, &decoded);
        if (!decoded_ok && header.channel != 0 && key)
        {
            size_t probe_plain_len = rx.plain.size();
            if (resolvePacketWithKnownKeys(config_,
                                           header,
                                           payload,
                                           payload_size,
                                           true,
                                           channel,
                                           &channel,
                                           &key,
                                           &key_len,
                                           plain,
                                           &probe_plain_len,
                                           &decoded))
            {
                plain_len = probe_plain_len;
                decoded_ok = true;
                logMeshtasticRx("[gat562][mt] hash collision fallback from=%08lX to=%08lX id=%lu rx_ch=%u via=%s\n",
                                static_cast<unsigned long>(header.from),
                                static_cast<unsigned long>(header.to),
                                static_cast<unsigned long>(header.id),
                                static_cast<unsigned>(header.channel),
                                channelDebugLabel(channel));
            }
        }
    }

    if (decoded_ok)
    {
        logMeshtasticRx("[gat562][mt] decoded from=%08lX to=%08lX id=%lu port=%u ch=%u hop=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.to),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(decoded.portnum),
                        static_cast<unsigned>(header.channel),
                        static_cast<unsigned>(hop_limit));
    }
    else
    {
        logMeshtasticRx("[gat562][mt] pb decode fail from=%08lX to=%08lX id=%lu plain=%u ch=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.to),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(plain_len),
                        static_cast<unsigned>(header.channel));
    }

    if (decoded_ok)
    {
        queueMqttProxyPublishFromWire(data, size, &decoded, channel);
    }

    updateNodeLastSeen(header.from, ::chat::meshtastic::computeHopsAway(header.flags), channel);

    if (decoded_ok && decoded.portnum == meshtastic_PortNum_ROUTING_APP && decoded.payload.size > 0)
    {
        handleRoutingPacket(header, decoded, channel, key, key_len, rx_meta);
    }

    maybeHandleObservedRelay(header);
    const bool duplicate = history.seen_recently && !history.was_upgraded;
    auto apply_observed_node_update = [&](::chat::NodeId node_id, const ::chat::contacts::NodeUpdate& update)
    {
        if (contact_service_)
        {
            contact_service_->applyNodeUpdate(node_id, update);
        }
    };

    if (decoded_ok &&
        ::chat::meshtastic::isNodeMetadataPayload(decoded.portnum) &&
        decoded.payload.size > 0 &&
        contact_service_)
    {
        ::chat::meshtastic::NodePayloadDecodeContext context{};
        context.fallback_node_id = header.from;
        context.snr = last_rx_snr_;
        context.rssi = last_rx_rssi_;
        context.timestamp = nowSeconds();
        context.hops_away = ::chat::meshtastic::computeHopsAway(header.flags);
        context.channel = static_cast<uint8_t>(channel);
        context.via_mqtt =
            (header.flags & ::chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK) != 0;

        ::chat::meshtastic::DecodedNodePayload node{};
        if (::chat::meshtastic::decodeNodeMetadataPayload(decoded, context, &node))
        {
            if (node.node_id != 0)
            {
                const ::chat::contacts::NodeUpdate update = node.toNodeUpdate();
                if (!duplicate || history.was_fallback)
                {
                    apply_observed_node_update(node.node_id, update);
                    if (node.has_public_key)
                    {
                        savePkiNodeKey(node.node_id,
                                       node.public_key.data(),
                                       node.public_key.size());
                        if (contact_service_ &&
                            node.public_key.size() ==
                                ::chat::kMeshPeerMeshtasticPublicKeyLen)
                        {
                            peer_record_scratch_ = {};
                            peer_record_scratch_.valid = true;
                            peer_record_scratch_.identity =
                                ::chat::makeMeshPeerNodeIdentity(
                                    ::chat::MeshProtocol::Meshtastic,
                                    node.node_id);
                            peer_record_scratch_.source =
                                ::chat::MeshPeerSource::RuntimeRx;
                            peer_record_scratch_.last_seen_s = nowSeconds();
                            peer_record_scratch_.meshtastic.has_public_key =
                                true;
                            std::memcpy(
                                peer_record_scratch_.meshtastic.public_key,
                                node.public_key.data(),
                                ::chat::kMeshPeerMeshtasticPublicKeyLen);
                            (void)contact_service_->recordPeer(
                                peer_record_scratch_);
                        }
                    }
                }
                maybeBroadcastNodeInfoAfterPeerAnnouncement(node.node_id,
                                                            millis(),
                                                            channel,
                                                            node.via_mqtt);

                if (!node.short_name.empty() || !node.long_name.empty())
                {
                    logMeshtasticRx("[gat562][mt] node metadata observed port=%u from=%08lX owner=%08lX short=\"%s\" long=\"%s\"\n",
                                    static_cast<unsigned>(decoded.portnum),
                                    static_cast<unsigned long>(header.from),
                                    static_cast<unsigned long>(node.node_id),
                                    node.short_name.c_str(),
                                    node.long_name.c_str());
                }
                else
                {
                    logMeshtasticRx("[gat562][mt] node metadata observed port=%u from=%08lX owner=%08lX\n",
                                    static_cast<unsigned>(decoded.portnum),
                                    static_cast<unsigned long>(header.from),
                                    static_cast<unsigned long>(node.node_id));
                }
            }
        }
        else
        {
            logMeshtasticRx("[gat562][mt] node metadata decode fail port=%u from=%08lX payload=%u\n",
                            static_cast<unsigned>(decoded.portnum),
                            static_cast<unsigned long>(header.from),
                            static_cast<unsigned>(decoded.payload.size));
        }
    }

    if (decoded_ok &&
        decoded.portnum == meshtastic_PortNum_POSITION_APP &&
        decoded.payload.size > 0 &&
        contact_service_)
    {
        ::chat::meshtastic::DecodedPositionPayload position{};
        if (::chat::meshtastic::decodePositionPayload(decoded,
                                                      header.from,
                                                      nowSeconds(),
                                                      &position))
        {
            ::chat::contacts::observations::position(*contact_service_, position.node_id, position.position,
                                                     ::chat::contacts::NodePositionOrigin::meshtastic());
        }
        else
        {
            logMeshtasticRx("[gat562][mt] position decode fail from=%08lX payload=%u\n",
                            static_cast<unsigned long>(header.from),
                            static_cast<unsigned>(decoded.payload.size));
        }
    }

    if (decoded_ok && header.channel != 0 && header.from != node_id_)
    {
        rememberNodeLastChannel(header.from, channel, millis());
    }

    if (want_ack_flag && to_us && decoded_ok)
    {
        (void)sendRoutingAck(header.from, header.id, header.channel, channel, key, key_len, 0);
    }

    const bool want_response =
        decoded_ok &&
        (decoded.want_response ||
         (decoded.has_bitfield && ((decoded.bitfield & kBitfieldWantResponseMask) != 0)));

    if (decoded_ok)
    {
        ::chat::runtime::IncomingPacket runtime_packet{};
        runtime_packet.protocol = ::chat::MeshProtocol::Meshtastic;
        runtime_packet.channel = channel;
        runtime_packet.from = header.from;
        runtime_packet.to = header.to;
        runtime_packet.packet_id = header.id;
        runtime_packet.request_id = decoded.request_id;
        runtime_packet.portnum = decoded.portnum;
        runtime_packet.want_response = want_response;
        runtime_packet.encrypted = key_len > 0;
        if (runtime_packet.payload.assign(decoded.payload.bytes, decoded.payload.size))
        {
            runtime_packet.rx_meta = rx_meta;
            protocol_effect_workspace_.primary.clear();
            protocol_runtime_.handleIncomingPacket(runtime_packet,
                                                   buildProtocolRuntimeContext(),
                                                   protocol_effect_workspace_.primary);
            (void)executeProtocolEffects(protocol_effect_workspace_.primary);
        }
        else
        {
            logMeshtasticRx("[gat562][mt] runtime payload drop port=%u len=%u cap=%u\n",
                            static_cast<unsigned>(decoded.portnum),
                            static_cast<unsigned>(decoded.payload.size),
                            static_cast<unsigned>(runtime_packet.payload.capacity()));
        }
    }

    if (decoded_ok && decoded.portnum == meshtastic_PortNum_KEY_VERIFICATION_APP && decoded.payload.size > 0)
    {
        meshtastic_KeyVerification kv = meshtastic_KeyVerification_init_zero;
        bool handled = false;

        if (header.channel == 0 && ::chat::meshtastic::decodeKeyVerificationMessage(plain, plain_len, &kv))
        {
            if (kv.hash1.size == 0 && kv.hash2.size == 0)
            {
                handled = handleKeyVerificationInit(header, kv);
            }
            else if (kv.hash1.size == 0 && kv.hash2.size == 32)
            {
                handled = handleKeyVerificationReply(header, kv);
            }
            else if (kv.hash1.size == 32 && kv.hash2.size == 0)
            {
                handled = handleKeyVerificationFinal(header, kv);
            }
        }

        if (!handled)
        {
            logMeshtasticRx("[gat562][mt] key verification ignored from=%08lX stage=%s\n",
                            static_cast<unsigned long>(header.from),
                            keyVerificationStage(kv));
        }
    }

    if (decoded_ok && decoded.portnum == meshtastic_PortNum_NODEINFO_APP)
    {
        const uint32_t now_ms = millis();
        const uint32_t last_reply_ms = getNodeInfoReplyMs(header.from);
        const auto reply_policy = ::chat::runtime::resolveMeshtasticNodeInfoReplyPolicy(
            want_response, to_us_or_broadcast, now_ms, last_reply_ms);
        if (reply_policy.should_reply)
        {
            if (buildAndQueueNodeInfo(header.from, false, channel))
            {
                setNodeInfoReplyMs(header.from, now_ms);
            }
        }
    }

    if (!duplicate || history.was_fallback)
    {
        (void)maybeRebroadcast(header, payload, payload_size, channel, decoded_ok ? &decoded : nullptr);
    }

    if (!to_us_or_broadcast || duplicate)
    {
        return;
    }

    const bool is_text_port =
        decoded_ok &&
        (decoded.portnum == meshtastic_PortNum_TEXT_MESSAGE_APP ||
         decoded.portnum == meshtastic_PortNum_TEXT_MESSAGE_COMPRESSED_APP);
    const bool text_compressed =
        decoded_ok && (decoded.portnum == meshtastic_PortNum_TEXT_MESSAGE_COMPRESSED_APP);

    if (is_text_port)
    {
        logMeshtasticRx("[gat562][mt][text] rx from=%08lX to=%08lX id=%lu port=%u payload=%u plain=%u compressed=%u encrypted=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.to),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(decoded.portnum),
                        static_cast<unsigned>(decoded.payload.size),
                        static_cast<unsigned>(plain_len),
                        text_compressed ? 1U : 0U,
                        key_len > 0 ? 1U : 0U);
    }

    ::chat::MeshIncomingText incoming{};
    char* text_buf = reinterpret_cast<char*>(rx_scratch_.plain.data());
    size_t text_len = 0;
    if (decoded_ok &&
        ::chat::meshtastic::decodeTextPayloadToBuffer(
            decoded,
            text_buf,
            rx_scratch_.plain.size(),
            &text_len))
    {
        incoming.from = header.from;
        incoming.to = header.to;
        incoming.msg_id = header.id;
        incoming.channel = channel;
        incoming.timestamp = (rx_meta.rx_timestamp_s != 0) ? rx_meta.rx_timestamp_s : nowSeconds();
        incoming.encrypted = key_len > 0;
        incoming.hop_limit = hop_limit;
        incoming.rx_meta = rx_meta;

        logMeshtasticRx("[gat562][mt] text queued from=%08lX to=%08lX id=%lu port=%u payload=%u compressed=%u len=%u text=\"%s\"\n",
                        static_cast<unsigned long>(incoming.from),
                        static_cast<unsigned long>(incoming.to),
                        static_cast<unsigned long>(incoming.msg_id),
                        static_cast<unsigned>(decoded.portnum),
                        static_cast<unsigned>(decoded.payload.size),
                        text_compressed ? 1U : 0U,
                        static_cast<unsigned>(text_len),
                        text_buf);

        ::chat::infra::IncomingQueuePushReport report{};
        if (text_queue_.push(incoming,
                             text_buf,
                             text_len,
                             ::chat::infra::IncomingQueuePriority::P1User,
                             &report))
        {
            if (report.dropped_existing)
            {
                logMeshtasticRx("[gat562][mt] text queue evicted prio=%u depth=%u\n",
                                static_cast<unsigned>(report.dropped_priority),
                                static_cast<unsigned>(text_queue_.size()));
            }
        }
        else
        {
            logMeshtasticRx("[gat562][mt] text queue drop new len=%u depth=%u\n",
                            static_cast<unsigned>(text_len),
                            static_cast<unsigned>(text_queue_.size()));
        }
        return;
    }

    if (is_text_port)
    {
        logMeshtasticRx("[gat562][mt] text decode fail from=%08lX id=%lu port=%u payload=%u plain=%u compressed=%u\n",
                        static_cast<unsigned long>(header.from),
                        static_cast<unsigned long>(header.id),
                        static_cast<unsigned>(decoded.portnum),
                        static_cast<unsigned>(decoded.payload.size),
                        static_cast<unsigned>(plain_len),
                        text_compressed ? 1U : 0U);
    }

    ::chat::MeshIncomingData app_data{};
    if (decoded_ok &&
        decoded.portnum != meshtastic_PortNum_TRACEROUTE_APP &&
        decoded.portnum != meshtastic_PortNum_TEXT_MESSAGE_APP &&
        decoded.portnum != meshtastic_PortNum_TEXT_MESSAGE_COMPRESSED_APP)
    {
        app_data.portnum = static_cast<uint32_t>(decoded.portnum);
        app_data.from = header.from;
        app_data.to = header.to;
        app_data.packet_id = header.id;
        app_data.request_id = decoded.request_id;
        app_data.channel = channel;
        app_data.channel_hash = header.channel;
        app_data.hop_limit = hop_limit;
        app_data.want_response = want_response;
        app_data.rx_meta = rx_meta;

        logMeshtasticRx("[gat562][mt] app queued from=%08lX to=%08lX id=%lu port=%u len=%u\n",
                        static_cast<unsigned long>(app_data.from),
                        static_cast<unsigned long>(app_data.to),
                        static_cast<unsigned long>(app_data.packet_id),
                        static_cast<unsigned>(app_data.portnum),
                        static_cast<unsigned>(decoded.payload.size));

        ::chat::infra::IncomingQueuePushReport report{};
        if (data_queue_.push(app_data,
                             decoded.payload.bytes,
                             decoded.payload.size,
                             ::chat::infra::IncomingQueuePriority::P1User,
                             &report))
        {
            if (report.dropped_existing)
            {
                logMeshtasticRx("[gat562][mt] app queue evicted prio=%u depth=%u\n",
                                static_cast<unsigned>(report.dropped_priority),
                                static_cast<unsigned>(data_queue_.size()));
            }
        }
        else
        {
            logMeshtasticRx("[gat562][mt] app queue drop new port=%u len=%u depth=%u\n",
                            static_cast<unsigned>(app_data.portnum),
                            static_cast<unsigned>(decoded.payload.size),
                            static_cast<unsigned>(data_queue_.size()));
        }
    }
}

void MeshtasticRadioAdapter::setLastRxStats(float rssi, float snr)
{
    last_rx_rssi_ = rssi;
    last_rx_snr_ = snr;
}

void MeshtasticRadioAdapter::processSendQueue()
{
    processPendingMqttDownlinks();

    const uint32_t now_ms = millis();
    maybeBroadcastNodeInfo(now_ms);
    for (std::size_t index = 0; index < pending_retransmits_.capacity();)
    {
        PendingRetransmitSlot* slot = pending_retransmits_.slotAt(index);
        if (!slot || !slot->used)
        {
            ++index;
            continue;
        }

        auto& pending = slot->meta;
        if (pending.next_tx_ms > now_ms)
        {
            ++index;
            continue;
        }

        auto* header = reinterpret_cast<::chat::meshtastic::PacketHeaderWire*>(slot->wire.data());
        if (pending.retries_left == 0)
        {
            if (pending.observe_only)
            {
                logMeshtasticRx("[gat562][mt] observe timeout id=%08lX dest=%08lX ch=%u local=%u want_ack=%u\n",
                                static_cast<unsigned long>(pending.packet_id),
                                static_cast<unsigned long>(pending.dest),
                                static_cast<unsigned>(pending.channel),
                                pending.local_origin ? 1U : 0U,
                                pending.want_ack ? 1U : 0U);
            }
            if (pending.local_origin && pending.want_ack)
            {
                emitRoutingResult(pending.packet_id,
                                  meshtastic_Routing_Error_MAX_RETRANSMIT,
                                  node_id_,
                                  pending.dest,
                                  pending.channel,
                                  pending.channel_hash,
                                  nullptr);
            }
            if (contact_service_ && pending.dest != 0 &&
                pending.dest != kBroadcastNode)
            {
                contact_service_->setNextHop(pending.dest, 0);
            }
            pending_retransmits_.eraseAt(index);
            continue;
        }

        if (pending.observe_only)
        {
            ++index;
            continue;
        }

        if (pending.retries_left == 1 && header->next_hop != 0)
        {
            header->next_hop = 0;
            pending.fallback_sent = true;
            if (contact_service_ && pending.dest != 0 &&
                pending.dest != kBroadcastNode)
            {
                contact_service_->setNextHop(pending.dest, 0);
            }
        }

        if (transmitWire(slot->wire.data(), slot->wire_size))
        {
            rememberLocalPacket(*header);
        }
        pending.retries_left--;
        pending.next_tx_ms = now_ms + kRetransmitIntervalMs;
        ++index;
    }
}

void MeshtasticRadioAdapter::flushDeferredPersistence(bool force)
{
    if (!pki_node_keys_dirty_)
    {
        return;
    }

    const uint32_t now_ms = millis();
    if (!force && static_cast<int32_t>(now_ms - pki_node_keys_save_due_ms_) < 0)
    {
        return;
    }

    if (!savePkiKeysToPrefs())
    {
        pki_node_keys_save_due_ms_ = millis() + kPkiNodeSaveDebounceMs;
    }
}

::chat::runtime::EffectiveSelfIdentity MeshtasticRadioAdapter::buildEffectiveIdentity() const
{
    ::chat::runtime::EffectiveSelfIdentity identity{};

    if (identity_provider_)
    {
        ::chat::runtime::SelfIdentityInput input{};
        if (identity_provider_->readSelfIdentityInput(&input))
        {
            if (!long_name_.empty())
            {
                input.configured_long_name = long_name_.c_str();
            }
            if (!short_name_.empty())
            {
                input.configured_short_name = short_name_.c_str();
            }
            (void)::chat::runtime::resolveEffectiveSelfIdentity(input, &identity);
            return identity;
        }
    }

    ::chat::runtime::SelfIdentityInput input{};
    input.node_id = node_id_;
    input.configured_long_name = long_name_.c_str();
    input.configured_short_name = short_name_.c_str();
    input.fallback_long_prefix = "node";
    input.fallback_ble_prefix = "node";
    input.allow_short_hex_fallback = true;
    (void)::chat::runtime::resolveEffectiveSelfIdentity(input, &identity);
    return identity;
}

bool MeshtasticRadioAdapter::transmitWire(const uint8_t* data, size_t size)
{
    auto* io = ::platform::nrf52::arduino_common::chat::infra::radioPacketIo();
    return io && io->transmit(data, size);
}

bool MeshtasticRadioAdapter::transmitPreparedWire(uint8_t* data, size_t size, ::chat::ChannelId channel,
                                                  const meshtastic_Data* decoded, bool track_retransmit,
                                                  bool local_origin, uint8_t retries_override,
                                                  bool observe_broadcast_ack)
{
    if (!data || size < sizeof(::chat::meshtastic::PacketHeaderWire))
    {
        return false;
    }

    auto* header = reinterpret_cast<::chat::meshtastic::PacketHeaderWire*>(data);
    logMeshtasticRx("[gat562][mt] tx from=%08lX to=%08lX id=%lu flags=0x%02X ch=%u next=%u relay=%u len=%u\n",
                    static_cast<unsigned long>(header->from),
                    static_cast<unsigned long>(header->to),
                    static_cast<unsigned long>(header->id),
                    static_cast<unsigned>(header->flags),
                    static_cast<unsigned>(header->channel),
                    static_cast<unsigned>(header->next_hop),
                    static_cast<unsigned>(header->relay_node),
                    static_cast<unsigned>(size));
    auto& wire_hex = tx_scratch_.wire_hex;
    std::fill(wire_hex.begin(), wire_hex.end(), '\0');
    toHexString(data, size, wire_hex.data(), wire_hex.size(), size);
    if (wire_hex[0] != '\0')
    {
        logMeshtasticRx("[gat562][mt] tx hex %s\n", wire_hex.data());
    }
    if (!transmitWire(data, size))
    {
        return false;
    }

    rememberLocalPacket(*header);
    if (decoded)
    {
        queueMqttProxyPublishFromWire(data, size, decoded, channel);
    }

    const bool is_unicast = header->to != kBroadcastNode;
    const bool wants_ack = (header->flags & ::chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK) != 0;
    if (local_origin && !is_unicast && !observe_broadcast_ack)
    {
        // Broadcast messages do not receive air ACKs, but the phone app still
        // expects a successful routing result to transition the local message
        // from "queued" to "sent".
        emitRoutingResult(header->id,
                          meshtastic_Routing_Error_NONE,
                          header->from,
                          header->to,
                          channel,
                          header->channel,
                          nullptr);
    }
    if (track_retransmit &&
        ((is_unicast && (header->next_hop != 0 || wants_ack)) ||
         (local_origin && !is_unicast && observe_broadcast_ack)))
    {
        queuePendingRetransmit(*header, data, size, channel, local_origin, retries_override, !is_unicast);
    }
    return true;
}

bool MeshtasticRadioAdapter::buildAndQueueNodeInfo(::chat::NodeId dest, bool want_response,
                                                   ::chat::ChannelId channel)
{
    auto mac = readMac();
    if (identity_provider_)
    {
        ::chat::runtime::SelfIdentityInput input{};
        if (identity_provider_->readSelfIdentityInput(&input) && input.mac_addr && input.mac_addr_len >= mac.size())
        {
            std::memcpy(mac.data(), input.mac_addr, mac.size());
        }
    }

    ::chat::runtime::MeshtasticAnnouncementRequest request{};
    request.identity = buildEffectiveIdentity();
    request.mesh_config = config_;
    request.channel = channel;
    request.packet_id = next_packet_id_++;
    request.dest_node = dest;
    request.hop_limit = config_.hop_limit;
    request.want_response = want_response;
    request.mac_addr = mac.data();
    if (pki_ready_)
    {
        request.public_key = pki_public_key_.data();
        request.public_key_len = pki_public_key_.size();
    }

    ::chat::runtime::MeshtasticAnnouncementPacket packet{};
    if (!::chat::runtime::MeshtasticSelfAnnouncementCore::buildNodeInfoPacket(request, &packet))
    {
        return false;
    }
    const bool ok = transmitWire(packet.wire, packet.wire_size);
    if (ok && dest == kBroadcastNode)
    {
        last_nodeinfo_ms_ = millis();
    }
    return ok;
}

bool MeshtasticRadioAdapter::buildAndQueueRoutingPacket(::chat::NodeId dest, uint32_t request_id,
                                                        uint8_t channel_hash, ::chat::ChannelId channel,
                                                        meshtastic_Routing_Error reason,
                                                        const uint8_t* key, size_t key_len,
                                                        uint8_t hop_limit)
{
    meshtastic_Routing routing = meshtastic_Routing_init_default;
    routing.which_variant = meshtastic_Routing_error_reason_tag;
    routing.error_reason = reason;

    uint8_t routing_buf[64] = {};
    pb_ostream_t rstream = pb_ostream_from_buffer(routing_buf, sizeof(routing_buf));
    if (!pb_encode(&rstream, meshtastic_Routing_fields, &routing))
    {
        return false;
    }

    auto& scratch = tx_scratch_;
    std::fill(scratch.app_data.begin(), scratch.app_data.end(), 0);
    std::fill(scratch.aux_data.begin(), scratch.aux_data.end(), 0);
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);

    meshtastic_Data& data = scratch.decoded;
    data = meshtastic_Data_init_default;
    data.portnum = meshtastic_PortNum_ROUTING_APP;
    data.want_response = false;
    data.dest = dest;
    data.source = node_id_;
    data.request_id = request_id;
    data.has_bitfield = true;
    data.bitfield = 0;
    data.payload.size = static_cast<pb_size_t>(rstream.bytes_written);
    std::memcpy(data.payload.bytes, routing_buf, data.payload.size);

    uint8_t* data_buf = scratch.app_data.data();
    pb_ostream_t dstream = pb_ostream_from_buffer(data_buf, scratch.app_data.size());
    if (!pb_encode(&dstream, meshtastic_Data_fields, &data))
    {
        return false;
    }

    const uint8_t* wire_payload = data_buf;
    size_t wire_payload_len = dstream.bytes_written;
    if (channel_hash == 0)
    {
        uint8_t* payload_buf = scratch.aux_data.data();
        size_t pki_len = scratch.aux_data.size();
        const ::chat::MessageId packet_id = next_packet_id_;
        if (!encryptPkiPayload(dest, packet_id, data_buf, dstream.bytes_written, payload_buf, &pki_len))
        {
            return false;
        }
        wire_payload = payload_buf;
        wire_payload_len = pki_len;
        key = nullptr;
        key_len = 0;
    }

    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    if (!::chat::meshtastic::buildWirePacket(wire_payload, wire_payload_len,
                                             node_id_, next_packet_id_++,
                                             dest, channel_hash, hop_limit, false,
                                             key, key_len, wire, &wire_size))
    {
        return false;
    }

    return transmitPreparedWire(wire, wire_size, channel, &data, false, true);
}

void MeshtasticRadioAdapter::maybeBroadcastNodeInfo(uint32_t now_ms)
{
    if (!config_.tx_enabled)
    {
        return;
    }
    if (last_nodeinfo_ms_ != 0 && (now_ms - last_nodeinfo_ms_) < kNodeInfoIntervalMs)
    {
        return;
    }
    (void)buildAndQueueNodeInfo(kBroadcastNode, false, ::chat::ChannelId::PRIMARY);
}

void MeshtasticRadioAdapter::maybeBroadcastNodeInfoAfterPeerAnnouncement(::chat::NodeId from_node,
                                                                         uint32_t now_ms,
                                                                         ::chat::ChannelId channel,
                                                                         bool from_mqtt)
{
    const auto policy = ::chat::runtime::resolveMeshtasticNodeInfoReannouncePolicy(
        isReady(),
        config_.tx_enabled,
        from_mqtt,
        from_node,
        node_id_,
        now_ms,
        last_nodeinfo_ms_);
    if (!policy.should_announce)
    {
        if (policy.reason == ::chat::runtime::MeshtasticNodeInfoReannounceReason::Suppressed)
        {
            logMeshtasticRx("[gat562][mt] nodeinfo announce suppressed from=%08lX age=%lu\n",
                            static_cast<unsigned long>(from_node),
                            static_cast<unsigned long>(policy.age_ms));
        }
        return;
    }

    if (buildAndQueueNodeInfo(kBroadcastNode, false, channel))
    {
        logMeshtasticRx("[gat562][mt] nodeinfo announce after peer from=%08lX ch=%u\n",
                        static_cast<unsigned long>(from_node),
                        static_cast<unsigned>(channel));
    }
    else
    {
        logMeshtasticRx("[gat562][mt] nodeinfo announce fail after peer from=%08lX ch=%u\n",
                        static_cast<unsigned long>(from_node),
                        static_cast<unsigned>(channel));
    }
}

bool MeshtasticRadioAdapter::sendRoutingAck(::chat::NodeId dest, uint32_t request_id, uint8_t channel_hash,
                                            ::chat::ChannelId channel, const uint8_t* key, size_t key_len,
                                            uint8_t hop_limit)
{
    return buildAndQueueRoutingPacket(dest, request_id, channel_hash, channel,
                                      meshtastic_Routing_Error_NONE, key, key_len, hop_limit);
}

bool MeshtasticRadioAdapter::sendRoutingError(::chat::NodeId dest, uint32_t request_id, uint8_t channel_hash,
                                              ::chat::ChannelId channel, const uint8_t* key, size_t key_len,
                                              meshtastic_Routing_Error reason, uint8_t hop_limit)
{
    return buildAndQueueRoutingPacket(dest, request_id, channel_hash, channel,
                                      reason, key, key_len, hop_limit);
}

::chat::runtime::RuntimeContext MeshtasticRadioAdapter::buildProtocolRuntimeContext() const
{
    ::chat::runtime::RuntimeContext context{};
    context.protocol = ::chat::MeshProtocol::Meshtastic;
    context.self_node = node_id_;
    context.now_ms = millis();

    const ::chat::runtime::MeshtasticPositionInput position = buildSelfPositionInput();
    context.self_position_valid = position.valid;
    context.self_latitude_deg = position.latitude_deg;
    context.self_longitude_deg = position.longitude_deg;
    context.self_has_altitude = position.has_altitude;
    context.self_altitude_m = position.altitude_m;
    context.self_has_speed = position.has_speed;
    context.self_speed_mps = position.speed_mps;
    context.self_has_course = position.has_course;
    context.self_course_deg = position.course_deg;
    context.self_satellites = position.satellites;
    context.self_position_timestamp_s = position.timestamp_s;
    return context;
}

bool MeshtasticRadioAdapter::sendProtocolPacketEffect(
    const ::chat::runtime::SendPacketEffect& packet)
{
    const uint8_t* payload = packet.payload.empty() ? nullptr : packet.payload.data();
    const size_t payload_len = packet.payload.size();
    if (packet.response_request_id == 0)
    {
        return sendAppData(packet.channel,
                           packet.portnum,
                           payload,
                           payload_len,
                           packet.dest,
                           packet.want_ack,
                           packet.request_id,
                           packet.want_response);
    }

    if (!isReady() || !config_.tx_enabled)
    {
        return false;
    }

    ::chat::ChannelId out_channel = packet.channel;
    if (packet.portnum == meshtastic_PortNum_POSITION_APP &&
        (encrypt_mode_ == 0 || encrypt_mode_ == 2))
    {
        out_channel = ::chat::ChannelId::PRIMARY;
    }

    auto& scratch = tx_scratch_;
    std::fill(scratch.app_data.begin(), scratch.app_data.end(), 0);
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);

    meshtastic_Data& data = scratch.decoded;
    data = meshtastic_Data_init_default;
    if (payload_len > sizeof(data.payload.bytes))
    {
        return false;
    }
    data.portnum = static_cast<meshtastic_PortNum>(packet.portnum);
    data.want_response = packet.want_response;
    data.dest = packet.dest;
    data.source = node_id_;
    data.request_id = packet.response_request_id;
    data.has_bitfield = true;
    data.bitfield = packet.want_response ? kBitfieldWantResponseMask : 0;
    data.payload.size = static_cast<pb_size_t>(payload_len);
    if (payload_len > 0)
    {
        std::memcpy(data.payload.bytes, payload, payload_len);
    }

    uint8_t* data_buf = scratch.app_data.data();
    pb_ostream_t dstream = pb_ostream_from_buffer(data_buf, scratch.app_data.size());
    if (!pb_encode(&dstream, meshtastic_Data_fields, &data))
    {
        return false;
    }

    size_t key_len = 0;
    const uint8_t* key = selectKey(config_, out_channel, &key_len);
    const uint8_t channel_hash = channelHashFor(config_, out_channel);

    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    const ::chat::MessageId wire_id =
        packet.request_id != 0 ? packet.request_id : next_packet_id_++;
    if (!::chat::meshtastic::buildWirePacket(data_buf,
                                             dstream.bytes_written,
                                             node_id_,
                                             wire_id,
                                             packet.dest,
                                             channel_hash,
                                             config_.hop_limit,
                                             packet.want_ack,
                                             key,
                                             key_len,
                                             wire,
                                             &wire_size))
    {
        return false;
    }

    return transmitPreparedWire(wire,
                                wire_size,
                                out_channel,
                                &data,
                                packet.want_ack,
                                true);
}

bool MeshtasticRadioAdapter::executeProtocolEffects(const ::chat::runtime::ProtocolEffects& effects)
{
    bool ok = true;
    for (const auto& effect : effects.items)
    {
        ok = executeProtocolEffect(effect) && ok;
    }
    return ok;
}

bool MeshtasticRadioAdapter::executeProtocolEffect(const ::chat::runtime::ProtocolEffect& effect)
{
    bool ok = false;
    ::chat::runtime::visitProtocolEffect(
        effect,
        [this, &ok](const auto& item)
        {
            using Effect = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<Effect, ::chat::runtime::SendNodeInfoEffect>)
            {
                ok = buildAndQueueNodeInfo(item.peer, item.want_response, item.channel);
            }
            else if constexpr (std::is_same_v<Effect, ::chat::runtime::SendRoutingErrorEffect>)
            {
                size_t key_len = 0;
                const uint8_t* key = selectKey(config_, item.channel, &key_len);
                const uint8_t channel_hash = channelHashFor(config_, item.channel);
                ok = sendRoutingError(item.peer,
                                      item.request_id,
                                      channel_hash,
                                      item.channel,
                                      key,
                                      key_len,
                                      static_cast<meshtastic_Routing_Error>(item.error_code),
                                      0);
            }
            else if constexpr (std::is_same_v<Effect, ::chat::runtime::ForgetPeerKeyEffect>)
            {
                forgetNodePublicKey(item.peer);
                ok = true;
            }
            else if constexpr (std::is_same_v<Effect, ::chat::runtime::SendPacketEffect>)
            {
                ok = sendProtocolPacketEffect(item);
            }
            else if constexpr (std::is_same_v<Effect, ::chat::runtime::PublishIncomingDataEffect>)
            {
                ::chat::infra::IncomingQueuePushReport report{};
                if (data_queue_.push(item.data,
                                     ::chat::infra::IncomingQueuePriority::P1User,
                                     &report))
                {
                    if (report.dropped_existing)
                    {
                        logMeshtasticRx("[gat562][mt] protocol data queue evicted prio=%u depth=%u\n",
                                        static_cast<unsigned>(report.dropped_priority),
                                        static_cast<unsigned>(data_queue_.size()));
                    }
                    ok = true;
                }
                else
                {
                    logMeshtasticRx("[gat562][mt] protocol data queue drop port=%u len=%u depth=%u\n",
                                    static_cast<unsigned>(item.data.portnum),
                                    static_cast<unsigned>(item.data.payload.size()),
                                    static_cast<unsigned>(data_queue_.size()));
                    ok = false;
                }
            }
        });
    return ok;
}

bool MeshtasticRadioAdapter::executePkiResync(::chat::runtime::MeshtasticPkiResyncCause cause,
                                              ::chat::NodeId peer,
                                              ::chat::MessageId request_id,
                                              ::chat::ChannelId channel)
{
    ::chat::runtime::MeshtasticPkiResyncInput input{};
    input.cause = cause;
    input.peer = peer;
    input.request_id = request_id;
    input.channel = channel;
    protocol_effect_workspace_.primary.clear();
    protocol_runtime_.handlePkiResync(input, protocol_effect_workspace_.primary);
    return executeProtocolEffects(protocol_effect_workspace_.primary);
}

void MeshtasticRadioAdapter::emitRoutingResult(uint32_t request_id, meshtastic_Routing_Error reason,
                                               ::chat::NodeId from, ::chat::NodeId to,
                                               ::chat::ChannelId channel, uint8_t channel_hash,
                                               const ::chat::RxMeta* rx_meta)
{
    if (request_id == 0)
    {
        return;
    }

    const bool own_self_echo = from == node_id_ && to == node_id_;
    const ::chat::MessageStatus status =
        reason != meshtastic_Routing_Error_NONE
            ? ::chat::MessageStatus::Failed
            : (own_self_echo ? ::chat::MessageStatus::Sent
                             : ::chat::MessageStatus::Delivered);
    sys::EventBus::publish(
        new sys::ChatSendResultEvent(request_id,
                                     status,
                                     ::chat::MeshProtocol::Meshtastic,
                                     failureKindFromRoutingError(reason)),
        0);

    meshtastic_Routing routing = meshtastic_Routing_init_default;
    routing.which_variant = meshtastic_Routing_error_reason_tag;
    routing.error_reason = reason;

    uint8_t routing_buf[32] = {};
    pb_ostream_t rstream = pb_ostream_from_buffer(routing_buf, sizeof(routing_buf));
    if (!pb_encode(&rstream, meshtastic_Routing_fields, &routing))
    {
        return;
    }

    ::chat::MeshIncomingData incoming{};
    incoming.portnum = meshtastic_PortNum_ROUTING_APP;
    incoming.from = from;
    incoming.to = to;
    incoming.packet_id = 0;
    incoming.request_id = request_id;
    incoming.channel = channel;
    incoming.channel_hash = channel_hash;
    incoming.hop_limit = rx_meta ? rx_meta->hop_limit : 0;
    if (rx_meta)
    {
        incoming.rx_meta = *rx_meta;
    }
    else
    {
        incoming.rx_meta.rx_timestamp_ms = millis();
        incoming.rx_meta.rx_timestamp_s = nowSeconds();
        incoming.rx_meta.time_source = ::chat::RxTimeSource::DeviceUtc;
        incoming.rx_meta.origin = ::chat::RxOrigin::Mesh;
        incoming.rx_meta.channel_hash = channel_hash;
    }
    ::chat::infra::IncomingQueuePushReport report{};
    if (!data_queue_.push(incoming,
                          routing_buf,
                          rstream.bytes_written,
                          ::chat::infra::IncomingQueuePriority::P0Critical,
                          &report))
    {
        logMeshtasticRx("[gat562][mt] routing queue drop new req=%08lX depth=%u\n",
                        static_cast<unsigned long>(request_id),
                        static_cast<unsigned>(data_queue_.size()));
    }
    else if (report.dropped_existing)
    {
        logMeshtasticRx("[gat562][mt] routing queue evicted prio=%u req=%08lX depth=%u\n",
                        static_cast<unsigned>(report.dropped_priority),
                        static_cast<unsigned long>(request_id),
                        static_cast<unsigned>(data_queue_.size()));
    }
}

uint8_t MeshtasticRadioAdapter::ourRelayId() const
{
    return static_cast<uint8_t>(node_id_ & 0xFFU);
}

uint8_t MeshtasticRadioAdapter::getLearnedNextHop(::chat::NodeId dest, uint8_t relay_node) const
{
    if (!contact_service_ || dest == 0 || dest == kBroadcastNode)
    {
        return 0;
    }

    const uint8_t next_hop = contact_service_->getNextHop(dest);
    if (next_hop == 0 || next_hop == relay_node)
    {
        return 0;
    }
    return next_hop;
}

void MeshtasticRadioAdapter::learnNextHop(::chat::NodeId dest, uint8_t next_hop)
{
    if (!contact_service_ || dest == 0 || dest == kBroadcastNode ||
        next_hop == 0 || next_hop == ourRelayId())
    {
        return;
    }
    (void)contact_service_->setNextHop(dest, next_hop);
}

MeshtasticRadioAdapter::PacketHistoryEntry* MeshtasticRadioAdapter::findHistory(::chat::NodeId sender, ::chat::MessageId packet_id)
{
    return packet_history_.find(sender, packet_id);
}

const MeshtasticRadioAdapter::PacketHistoryEntry* MeshtasticRadioAdapter::findHistory(::chat::NodeId sender, ::chat::MessageId packet_id) const
{
    return packet_history_.find(sender, packet_id);
}

bool MeshtasticRadioAdapter::hasRelayer(const PacketHistoryEntry& entry, uint8_t relayer, bool* sole)
{
    bool found = false;
    bool other_present = false;
    for (uint8_t value : entry.relayed_by)
    {
        if (value == relayer)
        {
            found = true;
        }
        else if (value != 0)
        {
            other_present = true;
        }
    }
    if (sole)
    {
        *sole = found && !other_present;
    }
    return found;
}

MeshtasticRadioAdapter::HistoryResult MeshtasticRadioAdapter::updatePacketHistory(const ::chat::meshtastic::PacketHeaderWire& header,
                                                                                  bool allow_update)
{
    HistoryResult result{};
    if (header.id == 0)
    {
        return result;
    }

    const uint32_t now_ms = millis();
    packet_history_.pruneExpired(now_ms, kPacketHistoryTimeoutMs);

    PacketHistoryEntry* existing = findHistory(header.from, header.id);
    const uint8_t hop_limit = header.flags & ::chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
    const uint8_t relay_id = ourRelayId();

    if (existing)
    {
        result.seen_recently = true;
        result.we_were_next_hop = (existing->next_hop == relay_id);
        result.was_upgraded = hop_limit > existing->highest_hop_limit;
        if (existing->next_hop != 0 && existing->next_hop != relay_id &&
            header.next_hop == 0 && header.relay_node != 0 &&
            hasRelayer(*existing, header.relay_node) &&
            !hasRelayer(*existing, relay_id) &&
            !hasRelayer(*existing, existing->next_hop))
        {
            result.was_fallback = true;
        }
    }

    if (!allow_update)
    {
        return result;
    }

    if (!existing)
    {
        existing = packet_history_.allocateDropOldest();
        existing->sender = header.from;
        existing->packet_id = header.id;
    }

    existing->last_rx_ms = now_ms;
    existing->highest_hop_limit = std::max(existing->highest_hop_limit, hop_limit);
    if (existing->next_hop == 0)
    {
        existing->next_hop = header.next_hop;
    }
    if (header.relay_node != 0 && !hasRelayer(*existing, header.relay_node))
    {
        auto slot = std::find(existing->relayed_by.begin(), existing->relayed_by.end(), 0);
        if (slot != existing->relayed_by.end())
        {
            *slot = header.relay_node;
        }
        else
        {
            existing->relayed_by[0] = header.relay_node;
        }
    }
    return result;
}

void MeshtasticRadioAdapter::rememberLocalPacket(const ::chat::meshtastic::PacketHeaderWire& header)
{
    if (header.id == 0)
    {
        return;
    }

    PacketHistoryEntry* entry = findHistory(header.from, header.id);
    if (!entry)
    {
        entry = packet_history_.allocateDropFirst();
        entry->sender = header.from;
        entry->packet_id = header.id;
    }

    entry->last_rx_ms = millis();
    entry->next_hop = header.next_hop;
    entry->highest_hop_limit = header.flags & ::chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
    entry->our_tx_hop_limit = entry->highest_hop_limit;
    entry->relayed_by.fill(0);
    if (header.relay_node != 0)
    {
        entry->relayed_by[0] = header.relay_node;
    }
}

bool MeshtasticRadioAdapter::maybeRebroadcast(const ::chat::meshtastic::PacketHeaderWire& header,
                                              const uint8_t* payload, size_t payload_size,
                                              ::chat::ChannelId channel, const meshtastic_Data* decoded)
{
    if (!config_.enable_relay || !payload || payload_size == 0)
    {
        return false;
    }
    if (header.from == node_id_ || header.to == node_id_)
    {
        return false;
    }

    uint8_t hop_limit = header.flags & ::chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
    if (hop_limit == 0)
    {
        return false;
    }

    if (header.next_hop != 0 && header.next_hop != ourRelayId())
    {
        return false;
    }

    size_t key_len = 0;
    const uint8_t* key = selectKey(config_, channel, &key_len);
    auto& scratch = tx_scratch_;
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);
    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    const bool want_ack = (header.flags & ::chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK) != 0;
    if (!::chat::meshtastic::buildWirePacket(payload, payload_size,
                                             header.from, header.id, header.to,
                                             header.channel, static_cast<uint8_t>(hop_limit - 1),
                                             want_ack, key, key_len, wire, &wire_size))
    {
        return false;
    }

    auto* out_header = reinterpret_cast<::chat::meshtastic::PacketHeaderWire*>(wire);
    out_header->relay_node = ourRelayId();
    out_header->next_hop = (header.next_hop == ourRelayId()) ? 0 : header.next_hop;
    return transmitPreparedWire(wire, wire_size, channel, decoded, header.next_hop != 0, false, 1);
}

void MeshtasticRadioAdapter::updateNodeLastSeen(::chat::NodeId node_id, uint8_t hops_away, ::chat::ChannelId channel)
{
    if (node_id == 0 || node_id == node_id_ || !contact_service_)
    {
        return;
    }

    ::chat::contacts::NodeUpdate update{};
    update.has_last_seen = true;
    update.last_seen = nowSeconds();
    update.has_snr = !std::isnan(last_rx_snr_);
    update.snr = last_rx_snr_;
    update.has_rssi = !std::isnan(last_rx_rssi_);
    update.rssi = last_rx_rssi_;
    update.has_protocol = true;
    update.protocol = static_cast<uint8_t>(::chat::contacts::NodeProtocolType::Meshtastic);
    update.has_role = false;
    update.role = ::chat::contacts::kNodeRoleUnknown;
    update.has_hops_away = hops_away != 0xFFU;
    update.hops_away = hops_away;
    update.has_hw_model = false;
    update.hw_model = 0;
    update.has_channel = true;
    update.channel = static_cast<uint8_t>(channel);

    contact_service_->applyNodeUpdate(node_id, update);
}

void MeshtasticRadioAdapter::handleRoutingPacket(const ::chat::meshtastic::PacketHeaderWire& header,
                                                 const meshtastic_Data& decoded,
                                                 ::chat::ChannelId channel,
                                                 const uint8_t* key, size_t key_len,
                                                 const ::chat::RxMeta& rx_meta)
{
    (void)key;
    (void)key_len;

    if (decoded.payload.size == 0)
    {
        return;
    }

    meshtastic_Routing routing = meshtastic_Routing_init_default;
    pb_istream_t rstream = pb_istream_from_buffer(decoded.payload.bytes, decoded.payload.size);
    if (!pb_decode(&rstream, meshtastic_Routing_fields, &routing))
    {
        return;
    }

    if (decoded.request_id != 0 && header.to == node_id_)
    {
        const meshtastic_Routing_Error reason =
            (routing.which_variant == meshtastic_Routing_error_reason_tag)
                ? routing.error_reason
                : meshtastic_Routing_Error_NONE;
        (void)stopPendingRetransmit(node_id_, decoded.request_id);
        (void)stopPendingRetransmit(header.from, decoded.request_id);
        emitRoutingResult(decoded.request_id, reason, header.from, header.to, channel, header.channel, &rx_meta);

        bool we_were_sole_relayer = false;
        const PacketHistoryEntry* hist = findHistory(node_id_, decoded.request_id);
        const bool ack_relayer_seen = hist && hasRelayer(*hist, header.relay_node);
        const bool we_were_relayer = hist && hasRelayer(*hist, ourRelayId(), &we_were_sole_relayer);
        if (reason == meshtastic_Routing_Error_NONE)
        {
            if ((we_were_relayer && ack_relayer_seen) ||
                (rx_meta.direct && we_were_sole_relayer) ||
                header.relay_node != 0)
            {
                learnNextHop(header.from, header.relay_node != 0 ? header.relay_node : static_cast<uint8_t>(header.from & 0xFFU));
            }
        }
        else if (reason == meshtastic_Routing_Error_GOT_NAK || reason == meshtastic_Routing_Error_NO_ROUTE)
        {
            if (contact_service_)
            {
                contact_service_->setNextHop(header.from, 0);
            }
        }

        if (reason == meshtastic_Routing_Error_PKI_UNKNOWN_PUBKEY ||
            reason == meshtastic_Routing_Error_NO_CHANNEL)
        {
            const auto cause = (reason == meshtastic_Routing_Error_PKI_UNKNOWN_PUBKEY)
                                   ? ::chat::runtime::MeshtasticPkiResyncCause::PeerReportsUnknownPubkey
                                   : ::chat::runtime::MeshtasticPkiResyncCause::PeerReportsNoChannel;
            (void)executePkiResync(cause, header.from, 0, channel);
        }
        return;
    }

    if ((decoded.request_id != 0 || decoded.reply_id != 0) && header.relay_node != 0)
    {
        learnNextHop(header.from, header.relay_node);
    }
}

void MeshtasticRadioAdapter::queuePendingRetransmit(const ::chat::meshtastic::PacketHeaderWire& header,
                                                    const uint8_t* wire, size_t wire_size,
                                                    ::chat::ChannelId channel,
                                                    bool local_origin, uint8_t retries_override,
                                                    bool observe_only)
{
    if (!wire || wire_size < sizeof(::chat::meshtastic::PacketHeaderWire) || header.id == 0)
    {
        return;
    }

    PendingRetransmitMeta pending{};
    pending.original_from = header.from;
    pending.dest = header.to;
    pending.packet_id = header.id;
    pending.channel = channel;
    pending.channel_hash = header.channel;
    pending.want_ack = (header.flags & ::chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK) != 0;
    pending.local_origin = local_origin;
    pending.observe_only = observe_only;
    if (observe_only)
    {
        pending.retries_left = 0;
        pending.next_tx_ms = millis() + kImplicitAckTimeoutMs;
    }
    else
    {
        pending.retries_left = retries_override != 0
                                   ? retries_override
                                   : (pending.want_ack ? kDefaultAckRetries : kDefaultNextHopRetries);
        pending.next_tx_ms = millis() + kRetransmitIntervalMs;
    }
    logMeshtasticRx("[gat562][mt] watch pending id=%08lX from=%08lX dest=%08lX observe=%u local=%u want_ack=%u next=%lu\n",
                    static_cast<unsigned long>(pending.packet_id),
                    static_cast<unsigned long>(pending.original_from),
                    static_cast<unsigned long>(pending.dest),
                    pending.observe_only ? 1U : 0U,
                    pending.local_origin ? 1U : 0U,
                    pending.want_ack ? 1U : 0U,
                    static_cast<unsigned long>(pending.next_tx_ms));

    const auto priority = pending.observe_only
                              ? ::chat::meshtastic::PendingWirePriority::P3
                              : ((pending.local_origin && pending.want_ack)
                                     ? ::chat::meshtastic::PendingWirePriority::P0
                                     : ::chat::meshtastic::PendingWirePriority::P1);
    ::chat::meshtastic::PendingWirePushReport report{};
    auto* slot = pending_retransmits_.upsert(pendingKey(header.from, header.id),
                                             priority,
                                             wire,
                                             wire_size,
                                             pending,
                                             &report);
    if (!slot)
    {
        logMeshtasticRx("[gat562][mt] pending drop new id=%08lX from=%08lX dest=%08lX priority=%u wire=%u max=%u depth=%u\n",
                        static_cast<unsigned long>(pending.packet_id),
                        static_cast<unsigned long>(pending.original_from),
                        static_cast<unsigned long>(pending.dest),
                        static_cast<unsigned>(priority),
                        static_cast<unsigned>(wire_size),
                        static_cast<unsigned>(pending_retransmits_.maxWireLen()),
                        static_cast<unsigned>(pending_retransmits_.size()));
        if (pending.local_origin && pending.want_ack)
        {
            emitRoutingResult(pending.packet_id,
                              meshtastic_Routing_Error_MAX_RETRANSMIT,
                              node_id_,
                              pending.dest,
                              pending.channel,
                              pending.channel_hash,
                              nullptr);
        }
        return;
    }

    if (report.result == ::chat::meshtastic::PendingWirePushReport::Result::DroppedExisting)
    {
        logMeshtasticRx("[gat562][mt] pending drop old key=%016llX priority=%u for id=%08lX priority=%u depth=%u\n",
                        static_cast<unsigned long long>(report.dropped_key),
                        static_cast<unsigned>(report.dropped_priority),
                        static_cast<unsigned long>(pending.packet_id),
                        static_cast<unsigned>(priority),
                        static_cast<unsigned>(pending_retransmits_.size()));
    }
}

bool MeshtasticRadioAdapter::stopPendingRetransmit(::chat::NodeId from, ::chat::MessageId packet_id)
{
    return pending_retransmits_.erase(pendingKey(from, packet_id));
}

void MeshtasticRadioAdapter::maybeHandleObservedRelay(const ::chat::meshtastic::PacketHeaderWire& header)
{
    if (header.from == 0 || header.id == 0 || header.relay_node == 0)
    {
        return;
    }

    const PacketHistoryEntry* hist = findHistory(node_id_, header.id);
    if (!hist)
    {
        return;
    }

    if (hist->next_hop != 0 && hist->next_hop == header.relay_node)
    {
        learnNextHop(header.to, header.relay_node);
        (void)stopPendingRetransmit(node_id_, header.id);
    }
}

uint64_t MeshtasticRadioAdapter::pendingKey(::chat::NodeId from, ::chat::MessageId packet_id)
{
    return (static_cast<uint64_t>(from) << 32) | packet_id;
}

MeshtasticRadioAdapter::PkiNodeKeyEntry*
MeshtasticRadioAdapter::findPkiNodeKey(::chat::NodeId node_id)
{
    for (auto& entry : pki_node_keys_)
    {
        if (entry.used && entry.node_id == node_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

const MeshtasticRadioAdapter::PkiNodeKeyEntry*
MeshtasticRadioAdapter::findPkiNodeKey(::chat::NodeId node_id) const
{
    for (const auto& entry : pki_node_keys_)
    {
        if (entry.used && entry.node_id == node_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

MeshtasticRadioAdapter::PkiNodeKeyEntry*
MeshtasticRadioAdapter::upsertPkiNodeKey(::chat::NodeId node_id,
                                         const uint8_t* key,
                                         uint32_t last_seen_s,
                                         bool* out_changed,
                                         bool* out_evicted)
{
    if (out_changed)
    {
        *out_changed = false;
    }
    if (out_evicted)
    {
        *out_evicted = false;
    }
    if (node_id == 0 || !key || (contact_service_ && !contact_service_->acceptsMeshtasticKey(node_id, key)))
    {
        return nullptr;
    }

    const uint32_t seen = last_seen_s != 0 ? last_seen_s : nowSeconds();
    if (auto* existing = findPkiNodeKey(node_id))
    {
        const bool changed = std::memcmp(existing->key.data(), key, existing->key.size()) != 0;
        if (changed)
        {
            std::memcpy(existing->key.data(), key, existing->key.size());
        }
        existing->last_seen_s = seen;
        if (out_changed)
        {
            *out_changed = changed;
        }
        return existing;
    }

    PkiNodeKeyEntry* slot = nullptr;
    for (auto& entry : pki_node_keys_)
    {
        if (!entry.used)
        {
            slot = &entry;
            break;
        }
    }
    if (!slot)
    {
        slot = &pki_node_keys_[0];
        for (auto& entry : pki_node_keys_)
        {
            if (entry.last_seen_s < slot->last_seen_s)
            {
                slot = &entry;
            }
        }
        if (out_evicted)
        {
            *out_evicted = true;
        }
    }

    *slot = PkiNodeKeyEntry{};
    slot->used = true;
    slot->node_id = node_id;
    slot->last_seen_s = seen;
    std::memcpy(slot->key.data(), key, slot->key.size());
    if (out_changed)
    {
        *out_changed = true;
    }
    return slot;
}

void MeshtasticRadioAdapter::clearPkiNodeKeys()
{
    for (auto& entry : pki_node_keys_)
    {
        entry = PkiNodeKeyEntry{};
    }
}

bool MeshtasticRadioAdapter::erasePkiNodeKey(::chat::NodeId node_id)
{
    if (auto* entry = findPkiNodeKey(node_id))
    {
        *entry = PkiNodeKeyEntry{};
        return true;
    }
    return false;
}

std::size_t MeshtasticRadioAdapter::pkiNodeKeyCount() const
{
    std::size_t count = 0;
    for (const auto& entry : pki_node_keys_)
    {
        if (entry.used)
        {
            ++count;
        }
    }
    return count;
}

MeshtasticRadioAdapter::NodeRuntimeEntry*
MeshtasticRadioAdapter::findNodeRuntime(::chat::NodeId node_id)
{
    for (auto& entry : node_runtime_)
    {
        if (entry.used && entry.node_id == node_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

const MeshtasticRadioAdapter::NodeRuntimeEntry*
MeshtasticRadioAdapter::findNodeRuntime(::chat::NodeId node_id) const
{
    for (const auto& entry : node_runtime_)
    {
        if (entry.used && entry.node_id == node_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

MeshtasticRadioAdapter::NodeRuntimeEntry*
MeshtasticRadioAdapter::upsertNodeRuntime(::chat::NodeId node_id, uint32_t now_ms)
{
    if (node_id == 0)
    {
        return nullptr;
    }
    if (auto* existing = findNodeRuntime(node_id))
    {
        existing->last_touch_ms = now_ms;
        return existing;
    }

    NodeRuntimeEntry* slot = nullptr;
    for (auto& entry : node_runtime_)
    {
        if (!entry.used)
        {
            slot = &entry;
            break;
        }
    }
    if (!slot)
    {
        slot = &node_runtime_[0];
        for (auto& entry : node_runtime_)
        {
            if (entry.last_touch_ms < slot->last_touch_ms)
            {
                slot = &entry;
            }
        }
    }

    *slot = NodeRuntimeEntry{};
    slot->used = true;
    slot->node_id = node_id;
    slot->last_touch_ms = now_ms;
    return slot;
}

void MeshtasticRadioAdapter::eraseNodeRuntime(::chat::NodeId node_id)
{
    if (auto* entry = findNodeRuntime(node_id))
    {
        *entry = NodeRuntimeEntry{};
    }
}

bool MeshtasticRadioAdapter::getNodeLastChannel(::chat::NodeId node_id,
                                                ::chat::ChannelId* out) const
{
    const auto* entry = findNodeRuntime(node_id);
    if (!entry || !entry->has_last_channel)
    {
        return false;
    }
    if (out)
    {
        *out = entry->last_channel;
    }
    return true;
}

void MeshtasticRadioAdapter::rememberNodeLastChannel(::chat::NodeId node_id,
                                                     ::chat::ChannelId channel,
                                                     uint32_t now_ms)
{
    if (auto* entry = upsertNodeRuntime(node_id, now_ms))
    {
        entry->last_channel = channel;
        entry->has_last_channel = true;
    }
}

uint32_t MeshtasticRadioAdapter::getNodeInfoReplyMs(::chat::NodeId node_id) const
{
    const auto* entry = findNodeRuntime(node_id);
    return entry ? entry->nodeinfo_reply_ms : 0;
}

void MeshtasticRadioAdapter::setNodeInfoReplyMs(::chat::NodeId node_id, uint32_t now_ms)
{
    if (auto* entry = upsertNodeRuntime(node_id, now_ms))
    {
        entry->nodeinfo_reply_ms = now_ms;
    }
}

bool MeshtasticRadioAdapter::initPkiKeys()
{
    ::platform::nrf52::arduino_common::mesh::Nrf52SettingsLocalIdentityStore store;
    ::mesh::LocalIdentity stored_identity{};
    auto loaded = store.load(stored_identity);
    bool have_keys = loaded.ok &&
                     !isZeroKey(stored_identity.private_key,
                                sizeof(stored_identity.private_key));
    if (have_keys)
    {
        std::memcpy(pki_public_key_.data(), stored_identity.public_key, pki_public_key_.size());
        std::memcpy(pki_private_key_.data(), stored_identity.private_key, pki_private_key_.size());
    }

    if (!have_keys)
    {
        RNG.begin("trail-mate");
        auto mac = readMac();
        RNG.stir(mac.data(), mac.size());
        uint32_t noise = random();
        RNG.stir(reinterpret_cast<const uint8_t*>(&noise), sizeof(noise));
        Curve25519::dh1(pki_public_key_.data(), pki_private_key_.data());
        have_keys = !isZeroKey(pki_private_key_.data(), pki_private_key_.size());
        if (have_keys)
        {
            ::mesh::LocalIdentity generated{};
            std::memcpy(generated.public_key, pki_public_key_.data(), sizeof(generated.public_key));
            std::memcpy(generated.private_key, pki_private_key_.data(), sizeof(generated.private_key));
            generated.valid = true;
            (void)store.save(generated);
        }
    }

    return have_keys;
}

void MeshtasticRadioAdapter::loadPkiNodeKeys()
{
    ::platform::nrf52::arduino_common::mesh::Nrf52SettingsPeerKeyStore store;
    size_t key_count = 0;
    auto loaded = store.loadAll(pki_save_entries_.data(),
                                pki_save_entries_.size(),
                                &key_count);
    if (!loaded.ok)
    {
        if (loaded.failure != ::mesh::StoreFailure::NotFound)
        {
            logMeshtasticRx("[gat562][mt] pki key load failed status=%u\n",
                            static_cast<unsigned>(loaded.failure));
        }
        return;
    }

    clearPkiNodeKeys();
    for (size_t index = 0; index < key_count; ++index)
    {
        const auto& peer_key = pki_save_entries_[index];
        bool evicted = false;
        (void)upsertPkiNodeKey(peer_key.node_id.value,
                               peer_key.public_key,
                               peer_key.updated_at_ms,
                               nullptr,
                               &evicted);
        if (evicted)
        {
            logMeshtasticRx("[gat562][mt] pki key load evicted oldest node=%08lX cap=%u\n",
                            static_cast<unsigned long>(peer_key.node_id.value),
                            static_cast<unsigned>(pki_node_keys_.size()));
        }
    }
}

void MeshtasticRadioAdapter::savePkiNodeKey(::chat::NodeId node_id,
                                            const uint8_t* key,
                                            size_t key_len)
{
    if (node_id == 0)
    {
        return;
    }

    if (!key || key_len != 32)
    {
        logMeshtasticRx("[gat562][mt] ignore invalid pki key node=%08lX len=%u\n",
                        static_cast<unsigned long>(node_id),
                        static_cast<unsigned>(key_len));
        return;
    }

    bool changed = false;
    bool evicted = false;
    if (!upsertPkiNodeKey(node_id, key, nowSeconds(), &changed, &evicted))
    {
        return;
    }

    if (changed || evicted)
    {
        markPkiKeysDirty();

        logMeshtasticRx("[gat562][mt] pki key updated node=%08lX evicted=%u depth=%u\n",
                        static_cast<unsigned long>(node_id),
                        evicted ? 1U : 0U,
                        static_cast<unsigned>(pkiNodeKeyCount()));
    }

    // Refresh recency even when the key bytes did not change.
    touchPkiNodeKey(node_id);
}

void MeshtasticRadioAdapter::markPkiKeysDirty()
{
    pki_node_keys_dirty_ = true;
    pki_node_keys_save_due_ms_ = millis() + kPkiNodeSaveDebounceMs;
}

void MeshtasticRadioAdapter::forgetNodePublicKey(::chat::NodeId node_id)
{
    if (node_id == 0)
    {
        return;
    }

    (void)erasePkiNodeKey(node_id);
    eraseNodeRuntime(node_id);
    markPkiKeysDirty();
}

bool MeshtasticRadioAdapter::savePkiKeysToPrefs()
{
    size_t count = 0;
    for (const auto& item : pki_node_keys_)
    {
        if (!item.used)
        {
            continue;
        }
        if (count >= pki_save_entries_.size())
        {
            break;
        }
        ::mesh::PeerPublicKey entry{};
        entry.node_id = ::mesh::NodeId{item.node_id};
        entry.updated_at_ms = item.last_seen_s;
        entry.verified = false;
        std::memcpy(entry.public_key, item.key.data(), sizeof(entry.public_key));
        pki_save_entries_[count++] = entry;
    }

    ::platform::nrf52::arduino_common::mesh::Nrf52SettingsPeerKeyStore store;
    auto saved = store.replaceAll(count == 0 ? nullptr : pki_save_entries_.data(), count);
    if (saved.ok)
    {
        pki_node_keys_dirty_ = false;
    }
    return saved.ok;
}

void MeshtasticRadioAdapter::touchPkiNodeKey(::chat::NodeId node_id)
{
    if (auto* entry = findPkiNodeKey(node_id))
    {
        entry->last_seen_s = nowSeconds();
    }
}

bool MeshtasticRadioAdapter::decryptPkiPayload(::chat::NodeId from, ::chat::MessageId packet_id,
                                               const uint8_t* cipher, size_t cipher_len,
                                               uint8_t* out_plain, size_t* out_plain_len)
{
    if (!cipher || cipher_len <= 12 || !out_plain || !out_plain_len || !pki_ready_)
    {
        return false;
    }

    auto* key_entry = findPkiNodeKey(from);
    if (!key_entry)
    {
        (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::PeerKeyMissing,
                               from,
                               packet_id,
                               ::chat::ChannelId::PRIMARY);
        return false;
    }

    touchPkiNodeKey(from);
    uint8_t shared[32] = {};
    uint8_t local_priv[32] = {};
    std::memcpy(shared, key_entry->key.data(), sizeof(shared));
    std::memcpy(local_priv, pki_private_key_.data(), sizeof(local_priv));
    if (!Curve25519::dh2(shared, local_priv))
    {
        (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::PeerKeyStale,
                               from,
                               packet_id,
                               ::chat::ChannelId::PRIMARY);
        return false;
    }
    hashSharedKey(shared, sizeof(shared));

    const uint8_t* auth = cipher + (cipher_len - 12);
    uint32_t extra_nonce = 0;
    std::memcpy(&extra_nonce, auth + 8, sizeof(extra_nonce));

    uint8_t nonce[::chat::meshtastic::kPkiNonceSize] = {};
    initPkiNonce(from, static_cast<uint64_t>(packet_id), extra_nonce, nonce);

    const size_t plain_len = cipher_len - 12;
    if (*out_plain_len < plain_len)
    {
        *out_plain_len = plain_len;
        return false;
    }
    if (!::chat::meshtastic::decryptPkiAesCcm(shared, sizeof(shared), nonce, 8,
                                              cipher, plain_len, nullptr, 0, auth, out_plain))
    {
        (void)executePkiResync(::chat::runtime::MeshtasticPkiResyncCause::PeerKeyStale,
                               from,
                               packet_id,
                               ::chat::ChannelId::PRIMARY);
        return false;
    }

    *out_plain_len = plain_len;
    return true;
}

bool MeshtasticRadioAdapter::encryptPkiPayload(::chat::NodeId dest, ::chat::MessageId packet_id,
                                               const uint8_t* plain, size_t plain_len,
                                               uint8_t* out_cipher, size_t* out_cipher_len)
{
    if (!plain || !out_cipher || !out_cipher_len || !pki_ready_)
    {
        return false;
    }

    auto* key_entry = findPkiNodeKey(dest);
    if (!key_entry)
    {
        return false;
    }

    touchPkiNodeKey(dest);
    uint8_t shared[32] = {};
    uint8_t local_priv[32] = {};
    std::memcpy(shared, key_entry->key.data(), sizeof(shared));
    std::memcpy(local_priv, pki_private_key_.data(), sizeof(local_priv));
    if (!Curve25519::dh2(shared, local_priv))
    {
        return false;
    }
    hashSharedKey(shared, sizeof(shared));

    const uint32_t extra_nonce = static_cast<uint32_t>(random());
    uint8_t nonce[::chat::meshtastic::kPkiNonceSize] = {};
    initPkiNonce(node_id_, static_cast<uint64_t>(packet_id), extra_nonce, nonce);

    const size_t needed = plain_len + 8 + sizeof(extra_nonce);
    if (*out_cipher_len < needed)
    {
        *out_cipher_len = needed;
        return false;
    }

    uint8_t auth[16] = {};
    if (!::chat::meshtastic::encryptPkiAesCcm(shared, sizeof(shared), nonce, 8,
                                              nullptr, 0,
                                              plain, plain_len,
                                              out_cipher, auth))
    {
        return false;
    }

    std::memcpy(out_cipher + plain_len, auth, 8);
    std::memcpy(out_cipher + plain_len + 8, &extra_nonce, sizeof(extra_nonce));
    *out_cipher_len = needed;
    return true;
}

void MeshtasticRadioAdapter::updateKeyVerificationState()
{
    if (kv_state_ == KeyVerificationState::Idle)
    {
        return;
    }
    const uint32_t now_ms = millis();
    if (kv_nonce_ms_ != 0 && (now_ms - kv_nonce_ms_) > kKeyVerificationTimeoutMs)
    {
        resetKeyVerificationState();
        return;
    }
    kv_nonce_ms_ = now_ms;
}

void MeshtasticRadioAdapter::resetKeyVerificationState()
{
    kv_state_ = KeyVerificationState::Idle;
    kv_nonce_ = 0;
    kv_nonce_ms_ = 0;
    kv_security_number_ = 0;
    kv_remote_node_ = 0;
    kv_hash1_.fill(0);
    kv_hash2_.fill(0);
}

void MeshtasticRadioAdapter::buildVerificationCode(char* out, size_t out_len) const
{
    if (!out || out_len < 10)
    {
        if (out && out_len > 0)
        {
            out[0] = '\0';
        }
        return;
    }
    for (int i = 0; i < 4; ++i)
    {
        out[i] = static_cast<char>((kv_hash1_[i] >> 2) + '0');
        out[i + 5] = static_cast<char>((kv_hash1_[i + 4] >> 2) + '0');
    }
    out[4] = ' ';
    out[9] = '\0';
}

bool MeshtasticRadioAdapter::handleKeyVerificationInit(const ::chat::meshtastic::PacketHeaderWire& header,
                                                       const meshtastic_KeyVerification& kv)
{
    updateKeyVerificationState();
    if (kv_state_ != KeyVerificationState::Idle || header.to != node_id_ || header.to == kBroadcastNode || !pki_ready_)
    {
        return false;
    }
    auto* key_entry = findPkiNodeKey(header.from);
    if (!key_entry)
    {
        return false;
    }

    kv_nonce_ = kv.nonce;
    kv_nonce_ms_ = millis();
    kv_remote_node_ = header.from;
    kv_security_number_ = static_cast<uint32_t>(random(1, 1000000));
    if (!computeKeyVerificationHashes(kv_security_number_,
                                      kv_nonce_,
                                      kv_remote_node_,
                                      node_id_,
                                      key_entry->key.data(),
                                      key_entry->key.size(),
                                      pki_public_key_.data(),
                                      pki_public_key_.size(),
                                      kv_hash1_.data(),
                                      kv_hash2_.data()))
    {
        resetKeyVerificationState();
        return false;
    }

    meshtastic_KeyVerification reply = meshtastic_KeyVerification_init_zero;
    reply.nonce = kv_nonce_;
    reply.hash2.size = static_cast<pb_size_t>(kv_hash2_.size());
    std::memcpy(reply.hash2.bytes, kv_hash2_.data(), kv_hash2_.size());
    if (!sendKeyVerificationPacket(kv_remote_node_, reply, false))
    {
        resetKeyVerificationState();
        return false;
    }

    kv_state_ = KeyVerificationState::ReceiverAwaitingHash1;
    sys::EventBus::publish(new sys::KeyVerificationNumberInformEvent(kv_remote_node_, kv_nonce_, kv_security_number_), 0);
    return true;
}

bool MeshtasticRadioAdapter::handleKeyVerificationReply(const ::chat::meshtastic::PacketHeaderWire& header,
                                                        const meshtastic_KeyVerification& kv)
{
    updateKeyVerificationState();
    if (kv_state_ != KeyVerificationState::SenderInitiated ||
        header.to != node_id_ || header.to == kBroadcastNode ||
        kv.nonce != kv_nonce_ || header.from != kv_remote_node_ ||
        kv.hash1.size != 0 || kv.hash2.size != 32)
    {
        return false;
    }

    std::memcpy(kv_hash2_.data(), kv.hash2.bytes, kv_hash2_.size());
    kv_state_ = KeyVerificationState::SenderAwaitingNumber;
    kv_nonce_ms_ = millis();
    sys::EventBus::publish(new sys::KeyVerificationNumberRequestEvent(kv_remote_node_, kv_nonce_), 0);
    return true;
}

bool MeshtasticRadioAdapter::processKeyVerificationNumber(::chat::NodeId remote_node, uint64_t nonce, uint32_t number)
{
    updateKeyVerificationState();
    if (kv_state_ != KeyVerificationState::SenderAwaitingNumber ||
        kv_remote_node_ != remote_node || kv_nonce_ != nonce)
    {
        return false;
    }

    auto* key_entry = findPkiNodeKey(remote_node);
    if (!key_entry)
    {
        resetKeyVerificationState();
        return false;
    }

    std::array<uint8_t, 32> scratch_hash{};
    kv_security_number_ = number;
    if (!computeKeyVerificationHashes(kv_security_number_,
                                      kv_nonce_,
                                      node_id_,
                                      kv_remote_node_,
                                      pki_public_key_.data(),
                                      pki_public_key_.size(),
                                      key_entry->key.data(),
                                      key_entry->key.size(),
                                      kv_hash1_.data(),
                                      scratch_hash.data()))
    {
        return false;
    }
    if (std::memcmp(scratch_hash.data(), kv_hash2_.data(), kv_hash2_.size()) != 0)
    {
        return false;
    }

    meshtastic_KeyVerification response = meshtastic_KeyVerification_init_zero;
    response.nonce = kv_nonce_;
    response.hash1.size = static_cast<pb_size_t>(kv_hash1_.size());
    std::memcpy(response.hash1.bytes, kv_hash1_.data(), kv_hash1_.size());
    if (!sendKeyVerificationPacket(kv_remote_node_, response, true))
    {
        return false;
    }

    kv_state_ = KeyVerificationState::SenderAwaitingUser;
    kv_nonce_ms_ = millis();
    char code[12] = {};
    buildVerificationCode(code, sizeof(code));
    sys::EventBus::publish(new sys::KeyVerificationFinalEvent(kv_remote_node_, kv_nonce_, true, code), 0);
    return true;
}

bool MeshtasticRadioAdapter::handleKeyVerificationFinal(const ::chat::meshtastic::PacketHeaderWire& header,
                                                        const meshtastic_KeyVerification& kv)
{
    updateKeyVerificationState();
    if (kv_state_ != KeyVerificationState::ReceiverAwaitingHash1 ||
        header.to != node_id_ || header.to == kBroadcastNode ||
        kv.nonce != kv_nonce_ || header.from != kv_remote_node_ ||
        kv.hash1.size != 32 || kv.hash2.size != 0)
    {
        return false;
    }
    if (std::memcmp(kv.hash1.bytes, kv_hash1_.data(), kv_hash1_.size()) != 0)
    {
        return false;
    }

    kv_state_ = KeyVerificationState::ReceiverAwaitingUser;
    kv_nonce_ms_ = millis();
    char code[12] = {};
    buildVerificationCode(code, sizeof(code));
    sys::EventBus::publish(new sys::KeyVerificationFinalEvent(kv_remote_node_, kv_nonce_, false, code), 0);
    return true;
}

bool MeshtasticRadioAdapter::sendKeyVerificationPacket(::chat::NodeId dest, const meshtastic_KeyVerification& kv,
                                                       bool want_response)
{
    if (!pki_ready_ || !hasPkiKey(dest))
    {
        return false;
    }

    uint8_t kv_buf[96] = {};
    pb_ostream_t kv_stream = pb_ostream_from_buffer(kv_buf, sizeof(kv_buf));
    if (!pb_encode(&kv_stream, meshtastic_KeyVerification_fields, &kv))
    {
        return false;
    }

    auto& scratch = tx_scratch_;
    std::fill(scratch.app_data.begin(), scratch.app_data.end(), 0);
    std::fill(scratch.aux_data.begin(), scratch.aux_data.end(), 0);
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);

    uint8_t* data_buf = scratch.app_data.data();
    size_t data_size = scratch.app_data.size();
    if (!::chat::meshtastic::encodeAppData(meshtastic_PortNum_KEY_VERIFICATION_APP,
                                           kv_buf,
                                           kv_stream.bytes_written,
                                           want_response,
                                           data_buf,
                                           &data_size))
    {
        return false;
    }

    uint8_t* pki_buf = scratch.aux_data.data();
    size_t pki_len = scratch.aux_data.size();
    const ::chat::MessageId packet_id = next_packet_id_++;
    if (!encryptPkiPayload(dest, packet_id, data_buf, data_size, pki_buf, &pki_len))
    {
        return false;
    }

    uint8_t* wire = scratch.wire.data();
    size_t wire_size = scratch.wire.size();
    if (!::chat::meshtastic::buildWirePacket(pki_buf, pki_len,
                                             node_id_, packet_id,
                                             dest, 0, config_.hop_limit, false,
                                             nullptr, 0, wire, &wire_size))
    {
        return false;
    }

    return transmitPreparedWire(wire, wire_size, ::chat::ChannelId::PRIMARY, nullptr, false, true);
}

std::string MeshtasticRadioAdapter::mqttNodeIdString() const
{
    char node_id[16];
    snprintf(node_id, sizeof(node_id), "!%08lx", static_cast<unsigned long>(node_id_));
    return std::string(node_id);
}

const char* MeshtasticRadioAdapter::mqttChannelIdFor(::chat::ChannelId channel) const
{
    return ::chat::meshtastic::mqttChannelIdFor(mqtt_proxy_settings_, channel);
}

bool MeshtasticRadioAdapter::hasAnyMqttDownlinkEnabled() const
{
    return ::chat::meshtastic::hasAnyMqttDownlinkEnabled(mqtt_proxy_settings_);
}

bool MeshtasticRadioAdapter::shouldPublishToMqtt(::chat::ChannelId channel, bool from_mqtt, bool is_pki) const
{
    return ::chat::meshtastic::shouldPublishToMqtt(
        mqtt_proxy_settings_, channel, from_mqtt, is_pki);
}

uint8_t MeshtasticRadioAdapter::mqttChannelHashForId(const char* channel_id, bool* out_known,
                                                     ::chat::ChannelId* out_channel) const
{
    const auto match =
        ::chat::meshtastic::resolveMqttProxyDownlinkChannel(mqtt_proxy_settings_, channel_id);
    bool known = match.known;
    ::chat::ChannelId channel = match.channel;
    size_t key_len = 0;
    const uint8_t* key = nullptr;
    uint8_t hash = 0;

    if (match.pki)
    {
        hash = 0;
    }
    else if (match.known && match.channel == ::chat::ChannelId::PRIMARY)
    {
        key = selectKey(config_, ::chat::ChannelId::PRIMARY, &key_len);
        hash = ::chat::meshtastic::computeChannelHash(
            channelNameFor(config_, ::chat::ChannelId::PRIMARY),
            key,
            key_len);
    }
    else if (match.known && match.channel == ::chat::ChannelId::SECONDARY)
    {
        key = selectKey(config_, ::chat::ChannelId::SECONDARY, &key_len);
        hash = ::chat::meshtastic::computeChannelHash(
            channelNameFor(config_, ::chat::ChannelId::SECONDARY),
            key,
            key_len);
    }

    if (out_known)
    {
        *out_known = known;
    }
    if (out_channel)
    {
        *out_channel = channel;
    }
    return hash;
}

bool MeshtasticRadioAdapter::decodeMqttServiceEnvelope(const uint8_t* payload, size_t payload_len,
                                                       meshtastic_MeshPacket* out_packet,
                                                       char* out_channel_id, size_t channel_id_len,
                                                       char* out_gateway_id, size_t gateway_id_len) const
{
    if (!payload || payload_len == 0 || !out_packet || !out_channel_id || !out_gateway_id ||
        channel_id_len == 0 || gateway_id_len == 0)
    {
        return false;
    }

    *out_packet = meshtastic_MeshPacket_init_zero;
    out_channel_id[0] = '\0';
    out_gateway_id[0] = '\0';

    pb_istream_t stream = pb_istream_from_buffer(payload, payload_len);
    while (stream.bytes_left > 0)
    {
        pb_wire_type_t wire_type = PB_WT_VARINT;
        uint32_t tag = 0;
        bool eof = false;
        if (!pb_decode_tag(&stream, &wire_type, &tag, &eof))
        {
            return false;
        }
        if (eof)
        {
            break;
        }

        if (tag == meshtastic_ServiceEnvelope_packet_tag)
        {
            if (wire_type != PB_WT_STRING)
            {
                return false;
            }
            pb_istream_t substream;
            if (!pb_make_string_substream(&stream, &substream))
            {
                return false;
            }
            bool ok = pb_decode(&substream, meshtastic_MeshPacket_fields, out_packet);
            pb_close_string_substream(&stream, &substream);
            if (!ok)
            {
                return false;
            }
        }
        else if (tag == meshtastic_ServiceEnvelope_channel_id_tag)
        {
            if (wire_type != PB_WT_STRING)
            {
                return false;
            }
            pb_istream_t substream;
            if (!pb_make_string_substream(&stream, &substream))
            {
                return false;
            }
            bool ok = readPbString(&substream, out_channel_id, channel_id_len);
            pb_close_string_substream(&stream, &substream);
            if (!ok)
            {
                return false;
            }
        }
        else if (tag == meshtastic_ServiceEnvelope_gateway_id_tag)
        {
            if (wire_type != PB_WT_STRING)
            {
                return false;
            }
            pb_istream_t substream;
            if (!pb_make_string_substream(&stream, &substream))
            {
                return false;
            }
            bool ok = readPbString(&substream, out_gateway_id, gateway_id_len);
            pb_close_string_substream(&stream, &substream);
            if (!ok)
            {
                return false;
            }
        }
        else if (!pb_skip_field(&stream, wire_type))
        {
            return false;
        }
    }

    return out_packet->which_payload_variant == meshtastic_MeshPacket_decoded_tag ||
           out_packet->which_payload_variant == meshtastic_MeshPacket_encrypted_tag;
}

bool MeshtasticRadioAdapter::enqueueMqttEnvelope(const meshtastic_MeshPacket& packet,
                                                 const char* channel_id,
                                                 const char* gateway_id)
{
    if (!channel_id || *channel_id == '\0')
    {
        return false;
    }

    PendingMqttDownlink pending{};
    pending.packet = packet;
    std::strncpy(pending.channel_id, channel_id, sizeof(pending.channel_id) - 1U);
    pending.channel_id[sizeof(pending.channel_id) - 1U] = '\0';
    if (gateway_id)
    {
        std::strncpy(pending.gateway_id, gateway_id, sizeof(pending.gateway_id) - 1U);
        pending.gateway_id[sizeof(pending.gateway_id) - 1U] = '\0';
    }

    bool dropped = false;
    pending_mqtt_downlinks_.pushDropOldest(pending, &dropped);
    logMeshtasticRx("[nrf52][mt][mqtt] downlink queued topic_ch='%s' gateway='%s' from=%08lX to=%08lX id=%08lX q=%u dropped=%u\n",
                    pending.channel_id,
                    pending.gateway_id,
                    static_cast<unsigned long>(packet.from),
                    static_cast<unsigned long>(packet.to),
                    static_cast<unsigned long>(packet.id),
                    static_cast<unsigned>(pending_mqtt_downlinks_.size()),
                    dropped ? 1U : 0U);
    return true;
}

void MeshtasticRadioAdapter::processPendingMqttDownlinks()
{
    for (std::size_t count = 0; count < kPendingMqttDownlinkDrainPerTick; ++count)
    {
        PendingMqttDownlink pending{};
        if (!pending_mqtt_downlinks_.popOldest(&pending))
        {
            return;
        }

        (void)injectMqttEnvelope(pending.packet, pending.channel_id, pending.gateway_id);
    }
}

bool MeshtasticRadioAdapter::injectMqttEnvelope(const meshtastic_MeshPacket& packet,
                                                const char* channel_id,
                                                const char* gateway_id)
{
    if (!::chat::meshtastic::mqttProxyRuntimeEnabled(mqtt_proxy_settings_))
    {
        logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s enabled=%u proxy=%u\n",
                        ::chat::meshtastic::mqttProxyRejectReasonName(
                            ::chat::meshtastic::MqttProxyRejectReason::ProxyDisabled),
                        mqtt_proxy_settings_.enabled ? 1U : 0U,
                        mqtt_proxy_settings_.proxy_to_client_enabled ? 1U : 0U);
        return false;
    }

    bool known_channel = false;
    ::chat::ChannelId channel_index = ::chat::ChannelId::PRIMARY;
    const uint8_t channel_hash = mqttChannelHashForId(channel_id, &known_channel, &channel_index);
    const auto channel_reason = ::chat::meshtastic::validateMqttDownlinkChannel(known_channel);
    if (channel_reason != ::chat::meshtastic::MqttProxyRejectReason::None)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s channel='%s' primary='%s' p_down=%u secondary='%s' s_down=%u\n",
                        ::chat::meshtastic::mqttProxyRejectReasonName(channel_reason),
                        channel_id ? channel_id : "",
                        mqtt_proxy_settings_.primary_channel_id.c_str(),
                        mqtt_proxy_settings_.primary_downlink_enabled ? 1U : 0U,
                        mqtt_proxy_settings_.secondary_channel_id.c_str(),
                        mqtt_proxy_settings_.secondary_downlink_enabled ? 1U : 0U);
        return false;
    }

    const auto accept_policy = ::chat::runtime::resolveMeshtasticMqttDownlinkPolicy(
        gateway_id,
        node_id_,
        packet.from,
        packet.to,
        config_.tx_enabled);
    if (!accept_policy.accept_locally)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] downlink ignore reason=%s gateway='%s' from=%08lX id=%08lX\n",
                        ::chat::runtime::meshtasticMqttDownlinkReasonName(accept_policy.reason),
                        gateway_id ? gateway_id : "",
                        static_cast<unsigned long>(packet.from),
                        static_cast<unsigned long>(packet.id));
        return false;
    }

    const bool is_decoded_payload = packet.which_payload_variant == meshtastic_MeshPacket_decoded_tag;
    const meshtastic_PortNum decoded_portnum =
        is_decoded_payload ? packet.decoded.portnum : meshtastic_PortNum_UNKNOWN_APP;
    const bool is_metadata_only_payload =
        is_decoded_payload &&
        ::chat::meshtastic::isMqttMetadataOnlyDownlinkPort(decoded_portnum);
    const auto decoded_reason = ::chat::meshtastic::validateMqttDecodedDownlinkPayload(
        mqtt_proxy_settings_, is_decoded_payload, decoded_portnum);
    if (decoded_reason != ::chat::meshtastic::MqttProxyRejectReason::None)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s port=%u enc=%u\n",
                        ::chat::meshtastic::mqttProxyRejectReasonName(decoded_reason),
                        is_decoded_payload ? static_cast<unsigned>(decoded_portnum) : 0U,
                        mqtt_proxy_settings_.encryption_enabled ? 1U : 0U);
        return false;
    }

    auto& scratch = mqtt_downlink_scratch_;
    std::fill(scratch.wire.begin(), scratch.wire.end(), 0);
    uint8_t* wire_buffer = scratch.wire.data();
    size_t wire_size = sizeof(::chat::meshtastic::PacketHeaderWire);

    if (packet.which_payload_variant == meshtastic_MeshPacket_encrypted_tag)
    {
        ::chat::meshtastic::PacketHeaderWire header{};
        header.to = packet.to;
        header.from = packet.from;
        header.id = packet.id;
        header.flags = (packet.hop_limit & ::chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK) |
                       ((packet.hop_start << ::chat::meshtastic::PACKET_FLAGS_HOP_START_SHIFT) &
                        ::chat::meshtastic::PACKET_FLAGS_HOP_START_MASK) |
                       ::chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK;
        if (packet.want_ack)
        {
            header.flags |= ::chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK;
        }
        header.channel = packet.channel != 0 ? packet.channel : channel_hash;
        header.next_hop = packet.next_hop;
        header.relay_node = packet.relay_node;
        std::memcpy(wire_buffer, &header, sizeof(header));

        const size_t enc_size =
            std::min(static_cast<size_t>(packet.encrypted.size), sizeof(packet.encrypted.bytes));
        if (wire_size + enc_size > scratch.wire.size())
        {
            logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s encrypted=%u wire_cap=%u\n",
                            ::chat::meshtastic::mqttProxyRejectReasonName(
                                ::chat::meshtastic::MqttProxyRejectReason::PayloadTooLarge),
                            static_cast<unsigned>(enc_size),
                            static_cast<unsigned>(scratch.wire.size()));
            return false;
        }
        std::memcpy(wire_buffer + wire_size, packet.encrypted.bytes, enc_size);
        wire_size += enc_size;
    }
    else
    {
        std::memset(&scratch.decoded, 0, sizeof(scratch.decoded));
        scratch.decoded = packet.decoded;
        meshtastic_Data& decoded = scratch.decoded;
        decoded.dest = packet.to;
        decoded.source = packet.from;
        decoded.has_bitfield = true;

        std::fill(scratch.buffer.begin(), scratch.buffer.end(), 0);
        pb_ostream_t dstream = pb_ostream_from_buffer(scratch.buffer.data(), scratch.buffer.size());
        if (!pb_encode(&dstream, meshtastic_Data_fields, &decoded))
        {
            logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s port=%u\n",
                            ::chat::meshtastic::mqttProxyRejectReasonName(
                                ::chat::meshtastic::MqttProxyRejectReason::DataEncodeFailed),
                            static_cast<unsigned>(decoded.portnum));
            return false;
        }

        size_t psk_len = 0;
        const uint8_t* psk = selectKey(config_, channel_index, &psk_len);
        size_t rebuilt_size = scratch.wire.size();
        if (!::chat::meshtastic::buildWirePacket(scratch.buffer.data(), dstream.bytes_written,
                                                 packet.from, packet.id,
                                                 packet.to, channel_hash, packet.hop_limit, packet.want_ack,
                                                 psk, psk_len, wire_buffer, &rebuilt_size))
        {
            logMeshtasticRx("[nrf52][mt][mqtt] downlink reject reason=%s id=%08lX ch=0x%02X data=%u\n",
                            ::chat::meshtastic::mqttProxyRejectReasonName(
                                ::chat::meshtastic::MqttProxyRejectReason::WireBuildFailed),
                            static_cast<unsigned long>(packet.id),
                            static_cast<unsigned>(channel_hash),
                            static_cast<unsigned>(dstream.bytes_written));
            return false;
        }
        wire_size = rebuilt_size;
        auto* rebuilt_header = reinterpret_cast<::chat::meshtastic::PacketHeaderWire*>(wire_buffer);
        rebuilt_header->flags |= ::chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK;
        if (packet.hop_start != 0)
        {
            rebuilt_header->flags &= ~::chat::meshtastic::PACKET_FLAGS_HOP_START_MASK;
            rebuilt_header->flags |= ((packet.hop_start << ::chat::meshtastic::PACKET_FLAGS_HOP_START_SHIFT) &
                                      ::chat::meshtastic::PACKET_FLAGS_HOP_START_MASK);
        }
        rebuilt_header->next_hop = packet.next_hop;
        rebuilt_header->relay_node = packet.relay_node;
    }

    auto* tx_header = reinterpret_cast<::chat::meshtastic::PacketHeaderWire*>(wire_buffer);
    logMeshtasticRx("[nrf52][mt][mqtt] downlink inject topic_ch='%s' gateway='%s' from=%08lX to=%08lX id=%08lX\n",
                    channel_id ? channel_id : "",
                    gateway_id ? gateway_id : "",
                    static_cast<unsigned long>(tx_header->from),
                    static_cast<unsigned long>(tx_header->to),
                    static_cast<unsigned long>(tx_header->id));
    if (is_metadata_only_payload)
    {
        logMeshtasticRx("[nrf52][mt][mqtt] downlink mesh tx skipped reason=metadata_only port=%u id=%08lX\n",
                        static_cast<unsigned>(decoded_portnum),
                        static_cast<unsigned long>(tx_header->id));
    }
    else
    {
        const auto tx_policy = ::chat::runtime::resolveMeshtasticMqttDownlinkPolicy(
            gateway_id,
            node_id_,
            tx_header->from,
            tx_header->to,
            config_.tx_enabled);
        if (!tx_policy.transmit_to_mesh)
        {
            logMeshtasticRx("[nrf52][mt][mqtt] downlink mesh tx skipped reason=%s id=%08lX\n",
                            ::chat::runtime::meshtasticMqttDownlinkReasonName(tx_policy.reason),
                            static_cast<unsigned long>(tx_header->id));
        }
        else
        {
            const bool tx_ok = transmitWire(wire_buffer, wire_size);
            logMeshtasticRx("[nrf52][mt][mqtt] downlink mesh tx id=%08lX ch=0x%02X len=%u ok=%u\n",
                            static_cast<unsigned long>(tx_header->id),
                            static_cast<unsigned>(tx_header->channel),
                            static_cast<unsigned>(wire_size),
                            tx_ok ? 1U : 0U);
        }
    }

    handleRawPacket(wire_buffer, wire_size);
    return true;
}

bool MeshtasticRadioAdapter::queueMqttProxyPublish(const meshtastic_MeshPacket& packet,
                                                   const char* channel_id)
{
    if (!::chat::meshtastic::mqttProxyRuntimeEnabled(mqtt_proxy_settings_) ||
        !channel_id || *channel_id == '\0')
    {
        return false;
    }

    auto& scratch = mqtt_publish_scratch_;
    std::memset(&scratch.proxy, 0, sizeof(scratch.proxy));
    std::memset(&scratch.envelope, 0, sizeof(scratch.envelope));
    std::string node_id = mqttNodeIdString();
    meshtastic_ServiceEnvelope& env = scratch.envelope;
    env.packet = const_cast<meshtastic_MeshPacket*>(&packet);
    env.channel_id = const_cast<char*>(channel_id);
    env.gateway_id = const_cast<char*>(node_id.c_str());

    pb_ostream_t estream = pb_ostream_from_buffer(scratch.proxy.payload_variant.data.bytes,
                                                  sizeof(scratch.proxy.payload_variant.data.bytes));
    if (!pb_encode(&estream, meshtastic_ServiceEnvelope_fields, &env))
    {
        return false;
    }

    meshtastic_MqttClientProxyMessage& proxy = scratch.proxy;
    proxy.which_payload_variant = meshtastic_MqttClientProxyMessage_data_tag;
    const std::string root = mqtt_proxy_settings_.root.empty() ? std::string("msh") : mqtt_proxy_settings_.root;
    const std::string topic = root + "/2/e/" + channel_id + "/" + node_id;
    std::strncpy(proxy.topic, topic.c_str(), sizeof(proxy.topic) - 1);
    proxy.topic[sizeof(proxy.topic) - 1] = '\0';
    proxy.payload_variant.data.size = static_cast<pb_size_t>(estream.bytes_written);
    proxy.retained = false;

    bool dropped = false;
    mqtt_proxy_queue_.pushDropOldest(proxy, &dropped);
    logMeshtasticRx("[gat562][mt][mqtt] queued topic=%s env=%u variant=%u port=%u q=%u\n",
                    proxy.topic,
                    static_cast<unsigned>(proxy.payload_variant.data.size),
                    static_cast<unsigned>(packet.which_payload_variant),
                    packet.which_payload_variant == meshtastic_MeshPacket_decoded_tag
                        ? static_cast<unsigned>(packet.decoded.portnum)
                        : 0U,
                    static_cast<unsigned>(mqtt_proxy_queue_.size()));
    if (dropped)
    {
        logMeshtasticRx("[gat562][mt][mqtt] queue dropped oldest depth=%u\n",
                        static_cast<unsigned>(mqtt_proxy_queue_.size()));
    }
    return true;
}

bool MeshtasticRadioAdapter::queueMqttProxyPublishFromWire(const uint8_t* wire_data,
                                                           size_t wire_size,
                                                           const meshtastic_Data* decoded,
                                                           ::chat::ChannelId channel_index)
{
    if (!wire_data || wire_size < sizeof(::chat::meshtastic::PacketHeaderWire))
    {
        return false;
    }

    ::chat::meshtastic::PacketHeaderWire header{};
    auto& scratch = mqtt_publish_scratch_;
    std::fill(scratch.buffer.begin(), scratch.buffer.end(), 0);
    size_t payload_size = scratch.buffer.size();
    if (!::chat::meshtastic::parseWirePacket(wire_data, wire_size, &header, scratch.buffer.data(), &payload_size))
    {
        return false;
    }

    const bool from_mqtt = (header.flags & ::chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK) != 0;
    const bool is_pki = (header.channel == 0);
    const auto publish_reason = ::chat::meshtastic::validateMqttProxyPublish(
        mqtt_proxy_settings_, channel_index, from_mqtt, is_pki);
    if (publish_reason != ::chat::meshtastic::MqttProxyRejectReason::None)
    {
        if (publish_reason != ::chat::meshtastic::MqttProxyRejectReason::MqttLoopback &&
            (publish_reason != ::chat::meshtastic::MqttProxyRejectReason::ProxyDisabled ||
             mqtt_proxy_settings_.enabled || mqtt_proxy_settings_.proxy_to_client_enabled))
        {
            logMeshtasticRx("[nrf52][mt][mqtt] uplink reject reason=%s from=%08lX id=%08lX ch=%u "
                            "idx=%u enabled=%u proxy=%u up=%u/%u\n",
                            ::chat::meshtastic::mqttProxyRejectReasonName(publish_reason),
                            static_cast<unsigned long>(header.from),
                            static_cast<unsigned long>(header.id),
                            static_cast<unsigned>(header.channel),
                            static_cast<unsigned>(channel_index),
                            mqtt_proxy_settings_.enabled ? 1U : 0U,
                            mqtt_proxy_settings_.proxy_to_client_enabled ? 1U : 0U,
                            mqtt_proxy_settings_.primary_uplink_enabled ? 1U : 0U,
                            mqtt_proxy_settings_.secondary_uplink_enabled ? 1U : 0U);
        }
        return false;
    }

    const char* channel_id = is_pki ? "PKI" : mqttChannelIdFor(channel_index);
    if (!channel_id || *channel_id == '\0')
    {
        return false;
    }

    if (mqtt_proxy_settings_.encryption_enabled || is_pki)
    {
        std::memset(&scratch.packet, 0, sizeof(scratch.packet));
        if (!makeEncryptedPacketFromWire(wire_data, wire_size, &scratch.packet))
        {
            return false;
        }
        return queueMqttProxyPublish(scratch.packet, channel_id);
    }

    if (!decoded)
    {
        return false;
    }

    std::memset(&scratch.packet, 0, sizeof(scratch.packet));
    fillDecodedPacketCommon(&scratch.packet, *decoded, header, channel_index);
    return queueMqttProxyPublish(scratch.packet, channel_id);
}

} // namespace platform::nrf52::arduino_common::chat::meshtastic
