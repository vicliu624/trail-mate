#if defined(ESP_PLATFORM) && !defined(ARDUINO)

#include "meshtastic_radio_adapter.h"

#include "chat/domain/contact_types.h"
#include "chat/infra/meshtastic/mt_node_payload.h"
#include "chat/infra/meshtastic/mt_packet_wire.h"
#include "chat/infra/meshtastic/mt_protocol_helpers.h"
#include "chat/infra/meshtastic/mt_radio_config.h"
#include "chat/runtime/meshtastic_self_announcement_core.h"
#include "chat/runtime/self_identity_policy.h"
#include "chat/time_utils.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "meshtastic/config.pb.h"
#include "meshtastic/mesh.pb.h"
#include "pb_encode.h"
#include "sys/event_bus.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace platform::esp::radio
{
namespace
{

constexpr const char* kTag = "idf-mt";
constexpr uint8_t kDefaultPskIndex = 1;
constexpr uint16_t kIrqHeaderErr = 0x0020;
constexpr uint16_t kIrqCrcErr = 0x0040;
constexpr uint16_t kIrqTimeout = 0x0200;
constexpr uint8_t kBitfieldWantResponseMask = 0x02;
constexpr uint32_t kRadioOk = 0;
constexpr uint32_t kRadioDiagnosticIntervalMs = 5000;

uint32_t now_millis()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

uint8_t to_channel_index(chat::ChannelId channel)
{
    return (channel == chat::ChannelId::SECONDARY) ? 1U : 0U;
}

chat::ChannelId channel_from_hash(uint8_t hash, uint8_t primary_hash, uint8_t secondary_hash)
{
    if (hash == secondary_hash)
    {
        return chat::ChannelId::SECONDARY;
    }
    (void)primary_hash;
    return chat::ChannelId::PRIMARY;
}

void fill_rx_meta(chat::RxMeta& rx_meta,
                  const chat::meshtastic::PacketHeaderWire& header,
                  float rssi,
                  float snr,
                  uint32_t freq_hz,
                  uint32_t bw_hz,
                  uint8_t sf,
                  uint8_t cr)
{
    rx_meta.rx_timestamp_ms = now_millis();
    const uint32_t epoch_s = chat::now_epoch_seconds();
    if (chat::is_valid_epoch(epoch_s))
    {
        rx_meta.rx_timestamp_s = epoch_s;
        rx_meta.time_source = chat::RxTimeSource::DeviceUtc;
    }
    else
    {
        rx_meta.rx_timestamp_s = rx_meta.rx_timestamp_ms / 1000U;
        rx_meta.time_source = chat::RxTimeSource::Uptime;
    }

    rx_meta.origin = chat::RxOrigin::Mesh;
    rx_meta.channel_hash = header.channel;
    rx_meta.wire_flags = header.flags;
    rx_meta.next_hop = header.next_hop;
    rx_meta.relay_node = header.relay_node;
    rx_meta.hop_count = chat::meshtastic::computeHopsAway(header.flags);
    rx_meta.hop_limit = header.flags & chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
    rx_meta.direct = (rx_meta.hop_count == 0);
    rx_meta.from_is = false;
    rx_meta.rssi_dbm_x10 = static_cast<int16_t>(std::lround(rssi * 10.0f));
    rx_meta.snr_db_x10 = static_cast<int16_t>(std::lround(snr * 10.0f));
    rx_meta.freq_hz = freq_hz;
    rx_meta.bw_hz = bw_hz;
    rx_meta.sf = sf;
    rx_meta.cr = cr;
}

} // namespace

MeshtasticRadioAdapter::MeshtasticRadioAdapter(LoraBoard& board)
    : board_(board),
      radio_pump_(board)
{
    initNodeIdentity();
}

void* MeshtasticRadioAdapter::operator new(std::size_t size)
{
    void* ptr = heap_caps_malloc_prefer(size,
                                        2,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return ptr != nullptr ? ptr : ::operator new(size);
}

void MeshtasticRadioAdapter::operator delete(void* ptr) noexcept
{
    heap_caps_free(ptr);
}

void MeshtasticRadioAdapter::operator delete(void* ptr, std::size_t) noexcept
{
    operator delete(ptr);
}

chat::MeshCapabilities MeshtasticRadioAdapter::getCapabilities() const
{
    chat::MeshCapabilities caps{};
    caps.supports_unicast_text = true;
    caps.supports_unicast_appdata = true;
    caps.supports_broadcast_appdata = true;
    caps.supports_node_info = true;
    caps.supports_discovery_actions = true;
    caps.supports_node_info_query = true;
    caps.supports_node_info_reply = true;
    caps.supports_node_info_reannounce = true;
    return caps;
}

bool MeshtasticRadioAdapter::sendText(chat::ChannelId channel,
                                      const std::string& text,
                                      chat::MessageId* out_msg_id,
                                      chat::NodeId peer)
{
    if (out_msg_id)
    {
        *out_msg_id = 0;
    }
    if (!ready_ || text.empty())
    {
        return false;
    }

    const chat::NodeId dest = (peer != 0) ? peer : kBroadcastNodeId;
    const chat::MessageId msg_id = next_packet_id_++;
    size_t data_size = data_scratch_.size();
    if (!chat::meshtastic::encodeTextMessage(channel,
                                             text,
                                             node_id_,
                                             msg_id,
                                             dest,
                                             data_scratch_.data(),
                                             &data_size,
                                             &tx_data_scratch_))
    {
        return false;
    }

    if (out_msg_id)
    {
        *out_msg_id = msg_id;
    }
    return sendEncodedPayload(channel, data_scratch_.data(), data_size, peer, false, msg_id, true);
}

bool MeshtasticRadioAdapter::pollIncomingText(chat::MeshIncomingText* out)
{
    return text_queue_.pop(out);
}

bool MeshtasticRadioAdapter::sendAppData(chat::ChannelId channel,
                                         uint32_t portnum,
                                         const uint8_t* payload,
                                         size_t len,
                                         chat::NodeId dest,
                                         bool want_ack,
                                         chat::MessageId packet_id,
                                         bool want_response)
{
    if (!ready_)
    {
        return false;
    }

    size_t data_size = data_scratch_.size();
    if (!chat::meshtastic::encodeAppData(portnum,
                                         payload,
                                         len,
                                         want_response,
                                         data_scratch_.data(),
                                         &data_size,
                                         &tx_data_scratch_))
    {
        return false;
    }

    return sendEncodedPayload(channel, data_scratch_.data(), data_size, dest, want_ack, packet_id, false);
}

bool MeshtasticRadioAdapter::pollIncomingData(chat::MeshIncomingData* out)
{
    return data_queue_.pop(out);
}

bool MeshtasticRadioAdapter::requestNodeInfo(chat::NodeId dest, bool want_response)
{
    chat::ChannelId channel = chat::ChannelId::PRIMARY;
    if (dest != 0)
    {
        auto it = node_last_channel_.find(dest);
        if (it != node_last_channel_.end())
        {
            channel = it->second;
        }
    }
    return sendNodeInfoTo(dest == 0 ? kBroadcastNodeId : dest, want_response, channel);
}

bool MeshtasticRadioAdapter::triggerDiscoveryAction(chat::MeshDiscoveryAction action)
{
    switch (action)
    {
    case chat::MeshDiscoveryAction::SendIdBroadcast:
        return broadcastNodeInfo();
    case chat::MeshDiscoveryAction::SendIdLocal:
    case chat::MeshDiscoveryAction::ScanLocal:
        return requestNodeInfo(0, true);
    default:
        return false;
    }
}

void MeshtasticRadioAdapter::applyConfig(const chat::MeshConfig& config)
{
    config_ = config;
    updateChannelKeys();
    configureRadio();
}

void MeshtasticRadioAdapter::setUserInfo(const char* long_name, const char* short_name)
{
    user_long_name_ = long_name ? long_name : "";
    user_short_name_ = short_name ? short_name : "";
    nodeinfo_broadcast_sent_ = false;
}

bool MeshtasticRadioAdapter::isReady() const
{
    return ready_;
}

bool MeshtasticRadioAdapter::pollIncomingRawPacket(uint8_t* out_data,
                                                   size_t& out_len,
                                                   size_t max_len)
{
    (void)out_data;
    (void)out_len;
    (void)max_len;
    return false;
}

void MeshtasticRadioAdapter::handleRawPacket(const uint8_t* data, size_t size)
{
    processReceivedPacket(data, size);
}

void MeshtasticRadioAdapter::setLastRxStats(float rssi, float snr)
{
    last_rx_rssi_ = rssi;
    last_rx_snr_ = snr;
}

void MeshtasticRadioAdapter::processSendQueue()
{
    pollRadio();
}

chat::NodeId MeshtasticRadioAdapter::getNodeId() const
{
    return node_id_;
}

bool MeshtasticRadioAdapter::broadcastNodeInfo()
{
    return sendNodeInfoTo(kBroadcastNodeId, false, chat::ChannelId::PRIMARY);
}

bool MeshtasticRadioAdapter::sendEncodedPayload(chat::ChannelId channel,
                                                const uint8_t* payload,
                                                size_t len,
                                                chat::NodeId dest,
                                                bool want_ack,
                                                chat::MessageId packet_id,
                                                bool publish_send_result)
{
    if (!ready_ || !payload || len == 0 || !board_.isRadioOnline())
    {
        return false;
    }

    size_t psk_len = 0;
    const uint8_t* psk = channelKeyFor(channel, &psk_len);
    const uint8_t channel_hash = channelHashFor(channel);
    const chat::NodeId dest_node = (dest != 0) ? dest : kBroadcastNodeId;
    const chat::MessageId msg_id = (packet_id != 0) ? packet_id : next_packet_id_++;

    size_t wire_size = wire_scratch_.size();
    if (!chat::meshtastic::buildWirePacket(payload, len, node_id_, msg_id,
                                           dest_node, channel_hash, config_.hop_limit,
                                           want_ack, psk, psk_len,
                                           wire_scratch_.data(), &wire_size))
    {
        return false;
    }

    const int state = board_.transmitRadio(wire_scratch_.data(), wire_size);
    const bool ok = (state == static_cast<int>(kRadioOk));
    if (ok)
    {
        (void)radio_pump_.restartReceive();
        if (publish_send_result)
        {
            sys::EventBus::publish(
                new sys::ChatSendResultEvent(msg_id,
                                             chat::MessageStatus::Sent,
                                             chat::MeshProtocol::Meshtastic),
                0);
        }
    }
    else if (publish_send_result)
    {
        sys::EventBus::publish(
            new sys::ChatSendResultEvent(
                msg_id,
                chat::MessageStatus::Failed,
                chat::MeshProtocol::Meshtastic,
                chat::delivery::SendFailureKind::RadioSendFailed),
            0);
    }

    ESP_LOGI(kTag,
             "tx from=%08lX to=%08lX id=%08lX ch=%u len=%u ok=%d",
             static_cast<unsigned long>(node_id_),
             static_cast<unsigned long>(dest_node),
             static_cast<unsigned long>(msg_id),
             static_cast<unsigned>(channel_hash),
             static_cast<unsigned>(wire_size),
             ok ? 1 : 0);
    return ok;
}

bool MeshtasticRadioAdapter::sendNodeInfoTo(chat::NodeId dest,
                                            bool want_response,
                                            chat::ChannelId channel)
{
    if (!ready_ || !board_.isRadioOnline())
    {
        return false;
    }

    chat::runtime::EffectiveSelfIdentity identity{};
    chat::runtime::SelfIdentityInput identity_input{};
    identity_input.node_id = node_id_;
    identity_input.configured_long_name = user_long_name_.c_str();
    identity_input.configured_short_name = user_short_name_.c_str();
    identity_input.fallback_long_prefix = "esp";
    identity_input.fallback_ble_prefix = "esp";
    identity_input.allow_short_hex_fallback = true;
    (void)chat::runtime::resolveEffectiveSelfIdentity(identity_input, &identity);

    chat::runtime::MeshtasticAnnouncementRequest request{};
    request.identity = identity;
    request.mesh_config = config_;
    request.channel = channel;
    request.packet_id = next_packet_id_++;
    request.dest_node = dest;
    request.hop_limit = config_.hop_limit;
    request.want_response = want_response;
    request.want_ack = want_response && (dest != kBroadcastNodeId);
    request.hw_model = meshtastic_HardwareModel_PRIVATE_HW;
    request.mac_addr = mac_addr_;

    if (!chat::runtime::MeshtasticSelfAnnouncementCore::buildNodeInfoPacket(
            request, &node_info_packet_scratch_))
    {
        return false;
    }

    const int state = board_.transmitRadio(node_info_packet_scratch_.wire,
                                           node_info_packet_scratch_.wire_size);
    const bool ok = (state == static_cast<int>(kRadioOk));
    if (ok)
    {
        (void)radio_pump_.restartReceive();
    }
    ESP_LOGI(kTag,
             "tx nodeinfo from=%08lX to=%08lX id=%08lX ch=%u len=%u ok=%d",
             static_cast<unsigned long>(node_id_),
             static_cast<unsigned long>(dest),
             static_cast<unsigned long>(request.packet_id),
             static_cast<unsigned>(node_info_packet_scratch_.channel_hash),
             static_cast<unsigned>(node_info_packet_scratch_.wire_size),
             ok ? 1 : 0);
    return ok;
}

bool MeshtasticRadioAdapter::sendRoutingAck(chat::NodeId dest,
                                            chat::MessageId request_id,
                                            chat::ChannelId channel)
{
    meshtastic_Routing routing = meshtastic_Routing_init_default;
    routing.which_variant = meshtastic_Routing_error_reason_tag;
    routing.error_reason = meshtastic_Routing_Error_NONE;

    uint8_t routing_buf[64];
    pb_ostream_t routing_stream = pb_ostream_from_buffer(routing_buf, sizeof(routing_buf));
    if (!pb_encode(&routing_stream, meshtastic_Routing_fields, &routing))
    {
        return false;
    }

    tx_data_scratch_ = meshtastic_Data_init_default;
    tx_data_scratch_.portnum = meshtastic_PortNum_ROUTING_APP;
    tx_data_scratch_.dest = dest;
    tx_data_scratch_.source = node_id_;
    tx_data_scratch_.request_id = request_id;
    tx_data_scratch_.has_bitfield = true;
    tx_data_scratch_.bitfield = 0;
    tx_data_scratch_.payload.size = routing_stream.bytes_written;
    std::memcpy(tx_data_scratch_.payload.bytes,
                routing_buf,
                tx_data_scratch_.payload.size);

    uint8_t data_buf[128];
    pb_ostream_t data_stream = pb_ostream_from_buffer(data_buf, sizeof(data_buf));
    if (!pb_encode(&data_stream, meshtastic_Data_fields, &tx_data_scratch_))
    {
        return false;
    }

    return sendEncodedPayload(channel, data_buf, data_stream.bytes_written, dest, false, 0, false);
}

void MeshtasticRadioAdapter::processReceivedPacket(const uint8_t* data, size_t size)
{
    if (!data || size < sizeof(chat::meshtastic::PacketHeaderWire))
    {
        ESP_LOGW(kTag, "rx drop invalid raw len=%u", static_cast<unsigned>(size));
        return;
    }

    chat::meshtastic::PacketHeaderWire header{};
    size_t payload_size = payload_scratch_.size();
    if (!chat::meshtastic::parseWirePacket(data, size, &header, payload_scratch_.data(), &payload_size))
    {
        ESP_LOGW(kTag, "rx drop parse_fail raw_len=%u", static_cast<unsigned>(size));
        return;
    }

    if (header.from == node_id_)
    {
        ESP_LOGI(kTag,
                 "rx drop self from=%08lX id=%08lX",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id));
        return;
    }
    if (dedup_.isDuplicate(header.from, header.id, header.channel))
    {
        ESP_LOGI(kTag,
                 "rx drop duplicate from=%08lX id=%08lX",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id));
        return;
    }
    dedup_.markSeen(header.from, header.id, header.channel);

    const chat::ChannelId channel =
        channel_from_hash(header.channel, primary_channel_hash_, secondary_channel_hash_);
    if (header.channel != channelHashFor(channel))
    {
        ESP_LOGI(kTag,
                 "drop unknown channel from=%08lX id=%08lX hash=0x%02X",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(header.channel));
        return;
    }

    size_t psk_len = 0;
    const uint8_t* psk = channelKeyFor(channel, &psk_len);
    size_t plaintext_len = plaintext_scratch_.size();
    if (psk_len > 0)
    {
        if (!chat::meshtastic::decryptPayload(header,
                                              payload_scratch_.data(),
                                              payload_size,
                                              psk,
                                              psk_len,
                                              plaintext_scratch_.data(),
                                              &plaintext_len))
        {
            ESP_LOGW(kTag,
                     "rx drop decrypt_fail from=%08lX id=%08lX ch=0x%02X payload=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     static_cast<unsigned>(header.channel),
                     static_cast<unsigned>(payload_size));
            return;
        }
    }
    else
    {
        std::memcpy(plaintext_scratch_.data(), payload_scratch_.data(), payload_size);
        plaintext_len = payload_size;
    }

    chat::RxMeta rx_meta{};
    fill_rx_meta(rx_meta, header, last_rx_rssi_, last_rx_snr_,
                 radio_freq_hz_, radio_bw_hz_, radio_sf_, radio_cr_);

    rx_data_scratch_ = meshtastic_Data_init_default;
    pb_istream_t stream = pb_istream_from_buffer(plaintext_scratch_.data(), plaintext_len);
    if (!pb_decode(&stream, meshtastic_Data_fields, &rx_data_scratch_))
    {
        ESP_LOGW(kTag,
                 "rx drop data_decode_fail from=%08lX id=%08lX plain=%u",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(plaintext_len));
        return;
    }

    node_last_channel_[header.from] = channel;

    const bool to_us = (header.to == node_id_);
    const bool is_broadcast = (header.to == kBroadcastNodeId);
    const bool want_ack = (header.flags & chat::meshtastic::PACKET_FLAGS_WANT_ACK_MASK) != 0;
    const bool want_response =
        rx_data_scratch_.want_response ||
        (rx_data_scratch_.has_bitfield &&
         ((rx_data_scratch_.bitfield & kBitfieldWantResponseMask) != 0));

    if (want_ack && to_us)
    {
        (void)sendRoutingAck(header.from, header.id, channel);
    }

    if (chat::meshtastic::isNodeMetadataPayload(rx_data_scratch_.portnum))
    {
        if (rx_data_scratch_.payload.size > 0)
        {
            const bool published = publishNodePayload(rx_data_scratch_,
                                                      rx_meta,
                                                      header.from,
                                                      to_channel_index(channel));
            ESP_LOGI(kTag,
                     "rx node payload from=%08lX id=%08lX port=%u len=%u published=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     static_cast<unsigned>(rx_data_scratch_.portnum),
                     static_cast<unsigned>(rx_data_scratch_.payload.size),
                     published ? 1U : 0U);
        }
        if (rx_data_scratch_.portnum == meshtastic_PortNum_NODEINFO_APP &&
            want_response && (to_us || is_broadcast))
        {
            (void)sendNodeInfoTo(header.from, false, channel);
        }
        return;
    }

    if (rx_data_scratch_.portnum == meshtastic_PortNum_POSITION_APP &&
        rx_data_scratch_.payload.size > 0)
    {
        chat::meshtastic::DecodedPositionPayload position{};
        if (chat::meshtastic::decodePositionPayload(
                rx_data_scratch_,
                header.from,
                rx_meta.rx_timestamp_s,
                &position))
        {
            publishPositionEvent(position.node_id, position.position);
            ESP_LOGI(kTag,
                     "rx position from=%08lX id=%08lX valid=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     position.position.valid ? 1U : 0U);
        }
        else
        {
            ESP_LOGW(kTag,
                     "rx position decode_fail from=%08lX id=%08lX len=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     static_cast<unsigned>(rx_data_scratch_.payload.size));
        }
    }

    if (rx_data_scratch_.portnum == meshtastic_PortNum_ROUTING_APP)
    {
        ESP_LOGI(kTag,
                 "rx routing from=%08lX id=%08lX len=%u",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(rx_data_scratch_.payload.size));
        return;
    }

    chat::MeshIncomingText incoming_text{};
    if (chat::meshtastic::decodeTextMessage(plaintext_scratch_.data(),
                                            plaintext_len,
                                            &incoming_text,
                                            &rx_data_scratch_))
    {
        incoming_text.from = header.from;
        incoming_text.to = header.to;
        incoming_text.msg_id = header.id;
        incoming_text.channel = channel;
        incoming_text.hop_limit = header.flags & chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
        incoming_text.encrypted = (psk_len > 0);
        incoming_text.rx_meta = rx_meta;
        chat::infra::IncomingQueuePushReport report{};
        if (!text_queue_.push(incoming_text,
                              chat::infra::IncomingQueuePriority::P1User,
                              &report))
        {
            ESP_LOGW(kTag,
                     "rx text queue drop from=%08lX id=%08lX len=%u depth=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     static_cast<unsigned>(incoming_text.text.size()),
                     static_cast<unsigned>(text_queue_.size()));
            return;
        }
        if (report.dropped_existing)
        {
            ESP_LOGW(kTag,
                     "rx text queue pressure evicted_prio=%u depth=%u",
                     static_cast<unsigned>(report.dropped_priority),
                     static_cast<unsigned>(text_queue_.size()));
        }
        ESP_LOGI(kTag,
                 "rx text queued from=%08lX to=%08lX id=%08lX ch=%u len=%u",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.to),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(to_channel_index(channel)),
                 static_cast<unsigned>(incoming_text.text.size()));
        return;
    }

    if (rx_data_scratch_.payload.size > 0)
    {
        chat::MeshIncomingData incoming_data{};
        incoming_data.portnum = rx_data_scratch_.portnum;
        incoming_data.from = header.from;
        incoming_data.to = header.to;
        incoming_data.packet_id = header.id;
        incoming_data.request_id = rx_data_scratch_.request_id;
        incoming_data.channel = channel;
        incoming_data.channel_hash = header.channel;
        incoming_data.hop_limit = header.flags & chat::meshtastic::PACKET_FLAGS_HOP_LIMIT_MASK;
        incoming_data.want_response = want_response;
        incoming_data.rx_meta = rx_meta;
        chat::infra::IncomingQueuePushReport report{};
        if (!data_queue_.push(incoming_data,
                              rx_data_scratch_.payload.bytes,
                              rx_data_scratch_.payload.size,
                              chat::infra::IncomingQueuePriority::P1User,
                              &report))
        {
            ESP_LOGW(kTag,
                     "rx appdata queue drop from=%08lX id=%08lX port=%u len=%u depth=%u",
                     static_cast<unsigned long>(header.from),
                     static_cast<unsigned long>(header.id),
                     static_cast<unsigned>(rx_data_scratch_.portnum),
                     static_cast<unsigned>(rx_data_scratch_.payload.size),
                     static_cast<unsigned>(data_queue_.size()));
            return;
        }
        if (report.dropped_existing)
        {
            ESP_LOGW(kTag,
                     "rx appdata queue pressure evicted_prio=%u depth=%u",
                     static_cast<unsigned>(report.dropped_priority),
                     static_cast<unsigned>(data_queue_.size()));
        }
        ESP_LOGI(kTag,
                 "rx appdata queued from=%08lX to=%08lX id=%08lX port=%u len=%u",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.to),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(rx_data_scratch_.portnum),
                 static_cast<unsigned>(rx_data_scratch_.payload.size));
    }
    else
    {
        ESP_LOGI(kTag,
                 "rx no business payload from=%08lX id=%08lX port=%u",
                 static_cast<unsigned long>(header.from),
                 static_cast<unsigned long>(header.id),
                 static_cast<unsigned>(rx_data_scratch_.portnum));
    }
}

void MeshtasticRadioAdapter::pollRadio()
{
    if (!ready_ || !board_.isRadioOnline())
    {
        const uint32_t now = now_millis();
        if (last_radio_diagnostic_ms_ == 0 ||
            now - last_radio_diagnostic_ms_ >= kRadioDiagnosticIntervalMs)
        {
            ESP_LOGW(kTag,
                     "radio rx unavailable ready=%d board_online=%d",
                     ready_ ? 1 : 0,
                     board_.isRadioOnline() ? 1 : 0);
            last_radio_diagnostic_ms_ = now;
        }
        return;
    }

    IdfLoraRadioFrame frame{};
    const IdfLoraPollResult result = radio_pump_.poll(frame);
    const uint32_t now = now_millis();
    if (result == IdfLoraPollResult::None)
    {
        if (last_radio_diagnostic_ms_ == 0 ||
            now - last_radio_diagnostic_ms_ >= kRadioDiagnosticIntervalMs)
        {
            ESP_LOGI(kTag, "radio rx waiting: receiver_started=1 irq=0x0000");
            last_radio_diagnostic_ms_ = now;
        }
        return;
    }
    if (result == IdfLoraPollResult::RadioOffline ||
        result == IdfLoraPollResult::ReceiveStartFailed ||
        result == IdfLoraPollResult::ReceiveRestartFailed)
    {
        if (last_radio_diagnostic_ms_ == 0 ||
            now - last_radio_diagnostic_ms_ >= kRadioDiagnosticIntervalMs)
        {
            ESP_LOGW(kTag,
                     "radio rx state failure result=%u board_online=%d start_rc=%d irq=0x%04lX",
                     static_cast<unsigned>(result),
                     board_.isRadioOnline() ? 1 : 0,
                     radio_pump_.lastReceiveStartResult(),
                     static_cast<unsigned long>(frame.irq));
            last_radio_diagnostic_ms_ = now;
        }
        return;
    }

    ESP_LOGI(kTag, "radio irq=0x%04lX", static_cast<unsigned long>(frame.irq));
    if (result == IdfLoraPollResult::ReceiveRestarted)
    {
        return;
    }
    if (result == IdfLoraPollResult::InvalidPacketLength)
    {
        ESP_LOGW(kTag,
                 "rx drop invalid packet_length=%d irq=0x%04lX",
                 frame.packet_length,
                 static_cast<unsigned long>(frame.irq));
        return;
    }
    if (result == IdfLoraPollResult::Frame)
    {
        setLastRxStats(frame.rssi, frame.snr);
        ESP_LOGI(kTag,
                 "rx raw len=%d rssi=%.1f snr=%.1f",
                 frame.packet_length,
                 last_rx_rssi_,
                 last_rx_snr_);
        processReceivedPacket(frame.data, frame.len);
    }
    else
    {
        ESP_LOGW(kTag,
                 "rx read failed len=%d irq=0x%04lX",
                 frame.packet_length,
                 static_cast<unsigned long>(frame.irq));
    }

    if ((frame.irq & (kIrqHeaderErr | kIrqCrcErr | kIrqTimeout)) != 0)
    {
        ESP_LOGI(kTag, "radio irq=0x%04lX", static_cast<unsigned long>(frame.irq));
    }
}

void MeshtasticRadioAdapter::configureRadio()
{
    if (!board_.isRadioOnline())
    {
        ready_ = false;
        return;
    }

    const chat::meshtastic::RadioConfig radio =
        chat::meshtastic::deriveRadioConfig(config_);

    board_.configureLoraRadio(radio.freq_mhz,
                              radio.bw_khz,
                              radio.sf,
                              radio.cr_denom,
                              radio.tx_power_dbm,
                              radio.preamble_len,
                              radio.sync_word,
                              radio.crc_len);
    radio_freq_hz_ = static_cast<uint32_t>(std::lround(radio.freq_mhz * 1000000.0f));
    radio_bw_hz_ = static_cast<uint32_t>(std::lround(radio.bw_khz * 1000.0f));
    radio_sf_ = radio.sf;
    radio_cr_ = radio.cr_denom;
    const bool receive_started = radio_pump_.restartReceive();
    ready_ = receive_started;
    if (!receive_started)
    {
        ESP_LOGE(kTag,
                 "radio configuration applied but receive start failed: start_rc=%d",
                 radio_pump_.lastReceiveStartResult());
        return;
    }

    ESP_LOGI(kTag,
             "radio ready node=%08lX region=%u preset=%u use_preset=%u freq=%.3f bw=%.1f sf=%u cr=4/%u tx=%d ch=%lu sync=0x%02X preamble=%u hash=(%02X,%02X) rx_started=1",
             static_cast<unsigned long>(node_id_),
             static_cast<unsigned>(radio.region_code),
             static_cast<unsigned>(radio.modem_preset),
             radio.using_preset ? 1U : 0U,
             radio.freq_mhz,
             radio.bw_khz,
             static_cast<unsigned>(radio.sf),
             static_cast<unsigned>(radio.cr_denom),
             static_cast<int>(radio.tx_power_dbm),
             static_cast<unsigned long>(radio.channel_slot),
             static_cast<unsigned>(radio.sync_word),
             static_cast<unsigned>(radio.preamble_len),
             static_cast<unsigned>(primary_channel_hash_),
             static_cast<unsigned>(secondary_channel_hash_));
}

void MeshtasticRadioAdapter::updateChannelKeys()
{
    if (chat::meshtastic::isZeroKey(config_.primary_key, sizeof(config_.primary_key)))
    {
        chat::meshtastic::expandShortPsk(kDefaultPskIndex, primary_psk_, &primary_psk_len_);
    }
    else
    {
        primary_psk_len_ = chat::normalizeMeshtasticChannelKeyLen(config_.primary_key,
                                                                  sizeof(config_.primary_key),
                                                                  config_.primary_key_len);
        std::memcpy(primary_psk_, config_.primary_key, primary_psk_len_);
    }

    if (chat::meshtastic::isZeroKey(config_.secondary_key, sizeof(config_.secondary_key)))
    {
        std::memset(secondary_psk_, 0, sizeof(secondary_psk_));
        secondary_psk_len_ = 0;
    }
    else
    {
        secondary_psk_len_ = chat::normalizeMeshtasticChannelKeyLen(config_.secondary_key,
                                                                    sizeof(config_.secondary_key),
                                                                    config_.secondary_key_len);
        std::memcpy(secondary_psk_, config_.secondary_key, secondary_psk_len_);
    }

    primary_channel_hash_ =
        chat::meshtastic::computeChannelHash(chat::meshtastic::primaryChannelName(config_),
                                             primary_psk_,
                                             primary_psk_len_);
    secondary_channel_hash_ = chat::meshtastic::computeChannelHash(
        chat::meshtastic::secondaryChannelName(config_),
        secondary_psk_len_ > 0 ? secondary_psk_ : nullptr,
        secondary_psk_len_);
}

void MeshtasticRadioAdapter::initNodeIdentity()
{
    std::memset(mac_addr_, 0, sizeof(mac_addr_));
    (void)esp_efuse_mac_get_default(mac_addr_);
    node_id_ = (static_cast<uint32_t>(mac_addr_[2]) << 24) |
               (static_cast<uint32_t>(mac_addr_[3]) << 16) |
               (static_cast<uint32_t>(mac_addr_[4]) << 8) |
               static_cast<uint32_t>(mac_addr_[5]);
}

void MeshtasticRadioAdapter::ensureReceiveStarted()
{
    if (!radio_pump_.ensureReceiveStarted())
    {
        ESP_LOGW(kTag, "radio rx start failed");
    }
}

bool MeshtasticRadioAdapter::publishNodePayload(const meshtastic_Data& data,
                                                const chat::RxMeta& rx_meta,
                                                chat::NodeId from_node,
                                                uint8_t channel_index)
{
    chat::meshtastic::NodePayloadDecodeContext context{};
    context.fallback_node_id = from_node;
    context.snr = static_cast<float>(rx_meta.snr_db_x10) / 10.0f;
    context.rssi = static_cast<float>(rx_meta.rssi_dbm_x10) / 10.0f;
    context.timestamp = rx_meta.rx_timestamp_s != 0
                            ? rx_meta.rx_timestamp_s
                            : chat::now_message_timestamp();
    context.hops_away = rx_meta.hop_count;
    context.channel = channel_index;
    context.via_mqtt =
        (rx_meta.wire_flags &
         chat::meshtastic::PACKET_FLAGS_VIA_MQTT_MASK) != 0;

    chat::meshtastic::DecodedNodePayload node{};
    if (!chat::meshtastic::decodeNodeMetadataPayload(data, context, &node))
    {
        return false;
    }

    sys::EventBus::publish(
        new sys::NodeInfoUpdateEvent(
            node.node_id,
            node.short_name.c_str(),
            node.long_name.c_str(),
            node.snr,
            node.rssi,
            node.timestamp,
            node.protocol,
            node.role,
            node.hops_away,
            node.hw_model,
            node.channel,
            node.has_macaddr,
            node.has_macaddr ? node.macaddr.data() : nullptr,
            node.via_mqtt,
            node.is_ignored,
            node.has_public_key,
            false,
            node.has_device_metrics,
            node.has_device_metrics ? &node.device_metrics : nullptr,
            node.has_public_key_state),
        0);
    if (node.has_position)
    {
        publishPositionEvent(node.node_id, node.position);
    }
    return true;
}

void MeshtasticRadioAdapter::publishPositionEvent(chat::NodeId node_id,
                                                  const chat::contacts::NodePosition& pos)
{
    if (node_id == 0 || !pos.valid)
    {
        return;
    }

    sys::EventBus::publish(
        new sys::NodePositionUpdateEvent(node_id,
                                         pos.latitude_i,
                                         pos.longitude_i,
                                         pos.has_altitude,
                                         pos.altitude,
                                         pos.timestamp,
                                         pos.precision_bits,
                                         pos.pdop,
                                         pos.hdop,
                                         pos.vdop,
                                         pos.gps_accuracy_mm,
                                         ::chat::contacts::NodePositionOrigin::meshtastic()),
        0);
}

uint8_t MeshtasticRadioAdapter::channelHashFor(chat::ChannelId channel) const
{
    return (channel == chat::ChannelId::SECONDARY) ? secondary_channel_hash_ : primary_channel_hash_;
}

const uint8_t* MeshtasticRadioAdapter::channelKeyFor(chat::ChannelId channel, size_t* out_len) const
{
    if (channel == chat::ChannelId::SECONDARY)
    {
        if (out_len)
        {
            *out_len = secondary_psk_len_;
        }
        return secondary_psk_;
    }

    if (out_len)
    {
        *out_len = primary_psk_len_;
    }
    return primary_psk_;
}

} // namespace platform::esp::radio

#endif
