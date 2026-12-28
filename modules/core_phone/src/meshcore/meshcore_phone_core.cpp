#include "phone/meshcore/meshcore_phone_core.h"

#include "chat/infra/meshcore/meshcore_identity_crypto.h"
#include "sys/clock.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include <new>
#endif

namespace phone::meshcore
{
namespace
{

constexpr uint8_t CMD_APP_START = 1;
constexpr uint8_t CMD_SEND_TXT_MSG = 2;
constexpr uint8_t CMD_SEND_CHANNEL_TXT_MSG = 3;
constexpr uint8_t CMD_GET_CONTACTS = 4;
constexpr uint8_t CMD_GET_DEVICE_TIME = 5;
constexpr uint8_t CMD_SET_DEVICE_TIME = 6;
constexpr uint8_t CMD_SEND_SELF_ADVERT = 7;
constexpr uint8_t CMD_SET_ADVERT_NAME = 8;
constexpr uint8_t CMD_ADD_UPDATE_CONTACT = 9;
constexpr uint8_t CMD_SYNC_NEXT_MESSAGE = 10;
constexpr uint8_t CMD_SET_RADIO_PARAMS = 11;
constexpr uint8_t CMD_SET_RADIO_TX_POWER = 12;
constexpr uint8_t CMD_RESET_PATH = 13;
constexpr uint8_t CMD_SET_ADVERT_LATLON = 14;
constexpr uint8_t CMD_REMOVE_CONTACT = 15;
constexpr uint8_t CMD_SHARE_CONTACT = 16;
constexpr uint8_t CMD_EXPORT_CONTACT = 17;
constexpr uint8_t CMD_IMPORT_CONTACT = 18;
constexpr uint8_t CMD_GET_BATT_AND_STORAGE = 20;
constexpr uint8_t CMD_SET_TUNING_PARAMS = 21;
constexpr uint8_t CMD_SEND_RAW_DATA = 25;
constexpr uint8_t CMD_SEND_LOGIN = 26;
constexpr uint8_t CMD_SEND_STATUS_REQ = 27;
constexpr uint8_t CMD_HAS_CONNECTION = 28;
constexpr uint8_t CMD_LOGOUT = 29;
constexpr uint8_t CMD_GET_CONTACT_BY_KEY = 30;
constexpr uint8_t CMD_GET_CHANNEL = 31;
constexpr uint8_t CMD_SET_CHANNEL = 32;
constexpr uint8_t CMD_SIGN_START = 33;
constexpr uint8_t CMD_SIGN_DATA = 34;
constexpr uint8_t CMD_SIGN_FINISH = 35;
constexpr uint8_t CMD_SEND_TRACE_PATH = 36;
constexpr uint8_t CMD_SET_DEVICE_PIN = 37;
constexpr uint8_t CMD_SET_OTHER_PARAMS = 38;
constexpr uint8_t CMD_SEND_BINARY_REQ = 50;
constexpr uint8_t CMD_GET_CUSTOM_VARS = 40;
constexpr uint8_t CMD_SET_CUSTOM_VAR = 41;
constexpr uint8_t CMD_EXPORT_PRIVATE_KEY = 23;
constexpr uint8_t CMD_IMPORT_PRIVATE_KEY = 24;
constexpr uint8_t CMD_REBOOT = 19;
constexpr uint8_t CMD_FACTORY_RESET = 51;
constexpr uint8_t CMD_SEND_PATH_DISCOVERY_REQ = 52;
constexpr uint8_t CMD_SET_FLOOD_SCOPE = 54;
constexpr uint8_t CMD_SEND_CONTROL_DATA = 55;
constexpr uint8_t CMD_GET_STATS = 56;
constexpr uint8_t CMD_SEND_TELEMETRY_REQ = 39;
constexpr uint8_t CMD_GET_ADVERT_PATH = 42;
constexpr uint8_t CMD_GET_TUNING_PARAMS = 43;
constexpr uint8_t CMD_DEVICE_QEURY = 22;

constexpr uint8_t RESP_CODE_OK = 0;
constexpr uint8_t RESP_CODE_ERR = 1;
constexpr uint8_t RESP_CODE_CONTACTS_START = 2;
constexpr uint8_t RESP_CODE_CONTACT = 3;
constexpr uint8_t RESP_CODE_END_OF_CONTACTS = 4;
constexpr uint8_t RESP_CODE_SELF_INFO = 5;
constexpr uint8_t RESP_CODE_SENT = 6;
constexpr uint8_t RESP_CODE_CONTACT_MSG_RECV = 7;
constexpr uint8_t RESP_CODE_CHANNEL_MSG_RECV = 8;
constexpr uint8_t RESP_CODE_CURR_TIME = 9;
constexpr uint8_t RESP_CODE_NO_MORE_MESSAGES = 10;
constexpr uint8_t RESP_CODE_EXPORT_CONTACT = 11;
constexpr uint8_t RESP_CODE_DEVICE_INFO = 13;
constexpr uint8_t RESP_CODE_PRIVATE_KEY = 14;
constexpr uint8_t RESP_CODE_CHANNEL_INFO = 18;
constexpr uint8_t RESP_CODE_SIGN_START = 19;
constexpr uint8_t RESP_CODE_SIGNATURE = 20;
constexpr uint8_t RESP_CODE_CUSTOM_VARS = 21;
constexpr uint8_t RESP_CODE_ADVERT_PATH = 22;
constexpr uint8_t RESP_CODE_TUNING_PARAMS = 23;
constexpr uint8_t RESP_CODE_STATS = 24;
constexpr uint8_t RESP_CODE_BATT_AND_STORAGE = 25;

constexpr uint8_t PUSH_CODE_RAW_DATA = 0x84;
constexpr uint8_t PUSH_CODE_TELEMETRY_RESPONSE = 0x8B;

constexpr uint8_t ERR_CODE_UNSUPPORTED_CMD = 1;
constexpr uint8_t ERR_CODE_NOT_FOUND = 2;
constexpr uint8_t ERR_CODE_TABLE_FULL = 3;
constexpr uint8_t ERR_CODE_BAD_STATE = 4;
constexpr uint8_t ERR_CODE_ILLEGAL_ARG = 6;

constexpr uint8_t ADV_TYPE_CHAT = 1;
constexpr uint8_t TXT_TYPE_PLAIN = 0;
constexpr uint8_t TXT_TYPE_CLI_DATA = 1;
constexpr uint8_t kCompatFirmwareVerCode = 8;
constexpr uint8_t kCompatMaxContactsDiv2 = 50;
constexpr uint8_t kCompatMaxGroupChannels =
    static_cast<uint8_t>(chat::kMeshCoreChannelMaxCount);
constexpr const char* kCompatFirmwareVersion = "v1.11.0";
constexpr size_t kPrefixSize = 6;
constexpr size_t kMaxFrameSize = 172;
constexpr size_t kPubKeySize = chat::meshcore::kMeshCorePubKeySize;
constexpr size_t kMaxPathSize = 64;
constexpr uint8_t kPathMetadataExtMarker = 0xE2;
constexpr uint8_t kPathMetadataExtLen = 3;
constexpr uint8_t STATS_TYPE_CORE = 0;
constexpr uint8_t STATS_TYPE_RADIO = 1;
constexpr uint8_t STATS_TYPE_PACKETS = 2;

bool appendPathMetadataExt(uint8_t* out, size_t out_cap, size_t& index,
                           const MeshCorePhonePathMetadata& meta)
{
    if (!out || index + 2 + kPathMetadataExtLen > out_cap)
    {
        return false;
    }
    out[index++] = kPathMetadataExtMarker;
    out[index++] = kPathMetadataExtLen;
    out[index++] = meta.profile;
    out[index++] = meta.hash_bytes == 0 ? 1 : meta.hash_bytes;
    out[index++] = meta.hop_count;
    return true;
}

void copyBounded(char* dst, size_t dst_len, const char* src)
{
    if (!dst || dst_len == 0)
    {
        return;
    }
    if (!src)
    {
        dst[0] = '\0';
        return;
    }
    std::size_t copy_len = std::strlen(src);
    if (copy_len >= dst_len)
    {
        copy_len = dst_len - 1;
    }
    std::memmove(dst, src, copy_len);
    dst[copy_len] = '\0';
}

void copyFixedField(uint8_t* dst, size_t dst_len, const char* src)
{
    if (!dst || dst_len == 0)
    {
        return;
    }
    std::memset(dst, 0, dst_len);
    if (!src)
    {
        return;
    }
    const size_t copy_len = std::min(dst_len, std::strlen(src));
    if (copy_len > 0)
    {
        std::memcpy(dst, src, copy_len);
    }
}

uint32_t nowSeconds()
{
    return sys::epoch_seconds_now();
}

} // namespace

#if defined(ESP_PLATFORM)
void* MeshCorePhoneCore::operator new(std::size_t size)
{
    void* ptr = heap_caps_malloc_prefer(size,
                                        2,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return ptr != nullptr ? ptr : ::operator new(size);
}

void MeshCorePhoneCore::operator delete(void* ptr) noexcept
{
    heap_caps_free(ptr);
}

void MeshCorePhoneCore::operator delete(void* ptr, std::size_t) noexcept
{
    operator delete(ptr);
}
#endif

MeshCorePhoneCore::MeshCorePhoneCore(IPhoneAppFacade& app, const std::string& device_name, MeshCorePhoneHooks* hooks)
    : app_(app), device_name_(device_name), hooks_(hooks)
{
}

void MeshCorePhoneCore::reset()
{
    tx_queue_.clear();
    sign_data_len_ = 0;
    sign_active_ = false;
    stats_rx_packets_ = 0;
    stats_tx_packets_ = 0;
    stats_tx_flood_ = 0;
    stats_tx_direct_ = 0;
    stats_rx_flood_ = 0;
    stats_rx_direct_ = 0;
}

void MeshCorePhoneCore::onIncomingText(const chat::MeshIncomingText& msg)
{
    ++stats_rx_packets_;
    if (msg.rx_meta.direct)
    {
        ++stats_rx_direct_;
    }
    else
    {
        ++stats_rx_flood_;
    }

    MeshCoreBleFrame frame{};
    size_t index = 0;
    if (msg.to == 0xFFFFFFFFUL || msg.to == 0)
    {
        frame.buf[index++] = RESP_CODE_CHANNEL_MSG_RECV;
        frame.buf[index++] = static_cast<uint8_t>(msg.channel);
        frame.buf[index++] = msg.rx_meta.direct ? 0xFFU : msg.rx_meta.hop_count;
    }
    else
    {
        frame.buf[index++] = RESP_CODE_CONTACT_MSG_RECV;
        std::memcpy(&frame.buf[index], &msg.from, std::min(sizeof(msg.from), kPrefixSize));
        index += kPrefixSize;
        frame.buf[index++] = msg.rx_meta.direct ? 0xFFU : msg.rx_meta.hop_count;
    }

    frame.buf[index++] = TXT_TYPE_PLAIN;
    std::memcpy(&frame.buf[index], &msg.timestamp, sizeof(msg.timestamp));
    index += sizeof(msg.timestamp);

    const size_t text_len = std::min(msg.text.size(), frame.buf.size() - index);
    if (text_len > 0)
    {
        std::memcpy(&frame.buf[index], msg.text.data(), text_len);
        index += text_len;
    }
    frame.len = index;
    tx_queue_.pushDropOldest(frame.buf.data(), frame.len);
}

bool MeshCorePhoneCore::handleRxFrame(const uint8_t* data, size_t len)
{
    if (!data || len == 0 || len > kMaxFrameSize)
    {
        return false;
    }
    handleCmdFrame(data, len);
    return true;
}

bool MeshCorePhoneCore::popTxFrame(uint8_t* out, size_t* out_len)
{
    if (!out || !out_len || tx_queue_.empty())
    {
        return false;
    }
    const MeshCoreBleFrame* frame = tx_queue_.front();
    if (!frame)
    {
        return false;
    }
    std::memcpy(out, frame->buf.data(), frame->len);
    *out_len = frame->len;
    tx_queue_.pop_front();
    return true;
}

bool MeshCorePhoneCore::canHandleCommand(uint8_t cmd) const
{
    switch (cmd)
    {
    case CMD_APP_START:
    case CMD_SEND_TXT_MSG:
    case CMD_SEND_CHANNEL_TXT_MSG:
    case CMD_GET_CONTACTS:
    case CMD_GET_DEVICE_TIME:
    case CMD_SET_DEVICE_TIME:
    case CMD_SEND_SELF_ADVERT:
    case CMD_SET_ADVERT_NAME:
    case CMD_ADD_UPDATE_CONTACT:
    case CMD_SYNC_NEXT_MESSAGE:
    case CMD_SET_RADIO_PARAMS:
    case CMD_SET_RADIO_TX_POWER:
    case CMD_RESET_PATH:
    case CMD_SET_ADVERT_LATLON:
    case CMD_REMOVE_CONTACT:
    case CMD_SHARE_CONTACT:
    case CMD_EXPORT_CONTACT:
    case CMD_IMPORT_CONTACT:
    case CMD_GET_BATT_AND_STORAGE:
    case CMD_SET_TUNING_PARAMS:
    case CMD_SEND_RAW_DATA:
    case CMD_SEND_LOGIN:
    case CMD_SEND_STATUS_REQ:
    case CMD_HAS_CONNECTION:
    case CMD_LOGOUT:
    case CMD_GET_CONTACT_BY_KEY:
    case CMD_GET_CHANNEL:
    case CMD_SET_CHANNEL:
    case CMD_SIGN_START:
    case CMD_SIGN_DATA:
    case CMD_SIGN_FINISH:
    case CMD_SEND_TRACE_PATH:
    case CMD_SET_DEVICE_PIN:
    case CMD_SET_OTHER_PARAMS:
    case CMD_SEND_BINARY_REQ:
    case CMD_GET_CUSTOM_VARS:
    case CMD_SET_CUSTOM_VAR:
    case CMD_EXPORT_PRIVATE_KEY:
    case CMD_IMPORT_PRIVATE_KEY:
    case CMD_REBOOT:
    case CMD_FACTORY_RESET:
    case CMD_SEND_PATH_DISCOVERY_REQ:
    case CMD_SET_FLOOD_SCOPE:
    case CMD_SEND_CONTROL_DATA:
    case CMD_GET_STATS:
    case CMD_SEND_TELEMETRY_REQ:
    case CMD_GET_ADVERT_PATH:
    case CMD_GET_TUNING_PARAMS:
    case CMD_DEVICE_QEURY:
        return true;
    default:
        return false;
    }
}

void MeshCorePhoneCore::pumpIncomingAppData()
{
    for (uint8_t count = 0; count < 4; ++count)
    {
        chat::MeshIncomingData msg{};
        if (!app_.pollIncomingPhoneData(msg))
        {
            break;
        }
        enqueueRawDataPush(msg);
    }
}

void MeshCorePhoneCore::handleCmdFrame(const uint8_t* data, size_t len)
{
    const uint8_t cmd = data[0];
    auto cfg = app_.getMeshCorePhoneConfig();

    if (cmd == CMD_DEVICE_QEURY && len >= 2)
    {
        uint8_t out[kMaxFrameSize] = {};
        size_t index = 0;
        out[index++] = RESP_CODE_DEVICE_INFO;
        out[index++] = kCompatFirmwareVerCode;
        out[index++] = kCompatMaxContactsDiv2;
        out[index++] = kCompatMaxGroupChannels;
        const uint32_t ble_pin = hooks_ ? hooks_->getReportedBlePin() : 0;
        std::memcpy(&out[index], &ble_pin, sizeof(ble_pin));
        index += sizeof(ble_pin);
        copyFixedField(&out[index], 12, __DATE__);
        index += 12;
        copyFixedField(&out[index], 40, device_name_.c_str());
        index += 40;
        copyFixedField(&out[index], 20, kCompatFirmwareVersion);
        index += 20;
        enqueueFrame(out, index);
        return;
    }

    if (cmd == CMD_APP_START && len >= 8)
    {
        uint8_t out[kMaxFrameSize] = {};
        size_t index = 0;
        out[index++] = RESP_CODE_SELF_INFO;
        out[index++] = ADV_TYPE_CHAT;
        out[index++] = static_cast<uint8_t>(cfg.mesh.tx_power);
        out[index++] = static_cast<uint8_t>(cfg.tx_power_max_dbm);

        uint8_t pubkey[chat::meshcore::kMeshCorePubKeySize] = {};
        app_.meshCoreExportIdentityPublicKey(pubkey, sizeof(pubkey));
        std::memcpy(&out[index], pubkey, sizeof(pubkey));
        index += sizeof(pubkey);

        const MeshCorePhoneLocation location = hooks_ ? hooks_->getAdvertLocation() : MeshCorePhoneLocation{};
        const int32_t lat = location.lat_i6;
        const int32_t lon = location.lon_i6;
        std::memcpy(&out[index], &lat, sizeof(lat));
        index += sizeof(lat);
        std::memcpy(&out[index], &lon, sizeof(lon));
        index += sizeof(lon);

        out[index++] = cfg.mesh.meshcore_multi_acks ? 1U : 0U;
        out[index++] = hooks_ ? hooks_->getAdvertLocationPolicy() : 0U;
        out[index++] = hooks_ ? hooks_->getTelemetryModeBits() : 0U;
        out[index++] = (hooks_ && hooks_->getManualAddContacts()) ? 1U : 0U;

        const uint32_t freq = static_cast<uint32_t>(cfg.mesh.meshcore_freq_mhz * 1000.0f);
        const uint32_t bw = static_cast<uint32_t>(cfg.mesh.meshcore_bw_khz * 1000.0f);
        std::memcpy(&out[index], &freq, sizeof(freq));
        index += sizeof(freq);
        std::memcpy(&out[index], &bw, sizeof(bw));
        index += sizeof(bw);
        out[index++] = cfg.mesh.meshcore_sf;
        out[index++] = cfg.mesh.meshcore_cr;

        char long_name[32] = {};
        char short_name[16] = {};
        app_.getEffectiveUserInfo(long_name, sizeof(long_name), short_name, sizeof(short_name));

        const char* display_name = long_name[0] != '\0' ? long_name : short_name;
        const size_t name_len = strnlen(display_name, long_name[0] != '\0' ? sizeof(long_name)
                                                                           : sizeof(short_name));
        const size_t copy_len = std::min(name_len, static_cast<size_t>(kMaxFrameSize - index));
        if (copy_len > 0)
        {
            std::memcpy(&out[index], display_name, copy_len);
            index += copy_len;
        }
        enqueueFrame(out, index);
        return;
    }

    if (cmd == CMD_GET_CONTACTS)
    {
        uint32_t filter_since = 0;
        if (len >= 5)
        {
            std::memcpy(&filter_since, &data[1], sizeof(filter_since));
        }

        const size_t meshcore_contact_count = hooks_ ? hooks_->meshCoreContactCount() : 0;
        uint32_t total = 0;
        if (meshcore_contact_count > 0)
        {
            for (size_t contact_index = 0; contact_index < meshcore_contact_count; ++contact_index)
            {
                contact_scratch_ = {};
                if (!hooks_->getMeshCoreContactByIndex(contact_index, &contact_scratch_))
                {
                    continue;
                }
                if (contact_scratch_.lastmod == 0)
                {
                    contact_scratch_.lastmod = contact_scratch_.last_advert;
                }
                if (filter_since != 0 && contact_scratch_.lastmod <= filter_since)
                {
                    continue;
                }
                ++total;
            }
        }
        else
        {
            PhoneNodeView entry{};
            for (size_t node_index = 0; node_index < app_.phoneNodeCount(); ++node_index)
            {
                if (!app_.getPhoneNodeByIndex(node_index, entry))
                {
                    continue;
                }
                if (entry.node_id == 0)
                {
                    continue;
                }
                if (filter_since != 0 && entry.last_seen <= filter_since)
                {
                    continue;
                }
                ++total;
            }
        }

        uint8_t start_buf[5] = {RESP_CODE_CONTACTS_START, 0, 0, 0, 0};
        std::memcpy(&start_buf[1], &total, sizeof(total));
        enqueueFrame(start_buf, sizeof(start_buf));

        uint32_t most_recent = 0;
        if (meshcore_contact_count > 0)
        {
            for (size_t contact_index = 0; contact_index < meshcore_contact_count; ++contact_index)
            {
                contact_scratch_ = {};
                if (!hooks_->getMeshCoreContactByIndex(contact_index, &contact_scratch_))
                {
                    continue;
                }
                if (contact_scratch_.lastmod == 0)
                {
                    contact_scratch_.lastmod = contact_scratch_.last_advert;
                }
                if (filter_since != 0 && contact_scratch_.lastmod <= filter_since)
                {
                    continue;
                }
                frame_scratch_ = {};
                if (buildContactFrame(contact_scratch_, RESP_CODE_CONTACT, frame_scratch_))
                {
                    enqueueFrame(frame_scratch_.buf.data(), frame_scratch_.len);
                    most_recent = std::max(most_recent, contact_scratch_.lastmod);
                }
            }
        }
        else
        {
            PhoneNodeView entry{};
            for (size_t node_index = 0; node_index < app_.phoneNodeCount(); ++node_index)
            {
                if (!app_.getPhoneNodeByIndex(node_index, entry))
                {
                    continue;
                }
                if (entry.node_id == 0)
                {
                    continue;
                }
                if (filter_since != 0 && entry.last_seen <= filter_since)
                {
                    continue;
                }
                frame_scratch_ = {};
                if (buildContactFromNode(entry, RESP_CODE_CONTACT, frame_scratch_))
                {
                    enqueueFrame(frame_scratch_.buf.data(), frame_scratch_.len);
                    most_recent = std::max(most_recent, entry.last_seen);
                }
            }
        }

        uint8_t end_buf[5] = {RESP_CODE_END_OF_CONTACTS, 0, 0, 0, 0};
        std::memcpy(&end_buf[1], &most_recent, sizeof(most_recent));
        enqueueFrame(end_buf, sizeof(end_buf));
        return;
    }

    if (cmd == CMD_SEND_TXT_MSG && len >= 14)
    {
        size_t index = 1;
        const uint8_t txt_type = data[index++];
        index++;
        index += 4;
        const uint8_t* prefix = &data[index];
        index += kPrefixSize;
        if (txt_type != TXT_TYPE_PLAIN && txt_type != TXT_TYPE_CLI_DATA)
        {
            enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
            return;
        }

        const uint32_t dest = resolveNodeIdFromPrefix(prefix, kPrefixSize);
        if (dest == 0)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }

        const std::string text(reinterpret_cast<const char*>(&data[index]), len - index);
        chat::MessageId msg_id = 0;
        const PhoneTextTarget target{chat::MeshProtocol::MeshCore, chat::ChannelId::PRIMARY, dest, prefix, kPrefixSize};
        if (!app_.sendPhoneText(target, text, 0, msg_id))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }

        ++stats_tx_packets_;
        ++stats_tx_direct_;
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = 0;
        const uint32_t ack = msg_id;
        const uint32_t timeout = 0;
        std::memcpy(&out[2], &ack, sizeof(ack));
        std::memcpy(&out[6], &timeout, sizeof(timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SEND_CHANNEL_TXT_MSG && len >= 7)
    {
        size_t index = 1;
        const uint8_t txt_type = data[index++];
        const uint8_t channel_idx = data[index++];
        index += 4;
        if (txt_type != TXT_TYPE_PLAIN)
        {
            enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
            return;
        }
        if (channel_idx >= chat::kMeshCoreChannelMaxCount)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        const auto& channel_cfg = cfg.mesh.meshCoreChannel(channel_idx);
        if (!channel_cfg.enabled)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        const std::string text(reinterpret_cast<const char*>(&data[index]), len - index);
        chat::MessageId msg_id = 0;
        const chat::ChannelId channel = chat::meshCoreChannelIdFromSlot(channel_idx);
        if (!app_.sendPhoneText({chat::MeshProtocol::MeshCore, channel, 0}, text, 0, msg_id))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        ++stats_tx_packets_;
        ++stats_tx_flood_;
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SEND_LOGIN && len >= 1 + kPubKeySize)
    {
        const uint8_t* pubkey = &data[1];
        const size_t pass_len = (len > (1 + kPubKeySize)) ? (len - (1 + kPubKeySize)) : 0;
        uint8_t payload[24] = {};
        size_t payload_len = 0;
        const uint32_t now_ts = nowSeconds();
        std::memcpy(&payload[payload_len], &now_ts, sizeof(now_ts));
        payload_len += sizeof(now_ts);
        if (pass_len > 0)
        {
            const size_t copy_len = std::min(pass_len, sizeof(payload) - payload_len);
            std::memcpy(&payload[payload_len], &data[1 + kPubKeySize], copy_len);
            payload_len += copy_len;
        }

        uint32_t est_timeout = 0;
        bool sent_flood = false;
        if (!app_.meshCoreSendAnonRequestPayload(pubkey,
                                                 kPubKeySize,
                                                 payload,
                                                 payload_len,
                                                 &est_timeout,
                                                 &sent_flood))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }

        ++stats_tx_packets_;
        ++stats_tx_flood_;
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = sent_flood ? 1U : 0U;
        std::memcpy(&out[2], pubkey, sizeof(uint32_t));
        std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SEND_STATUS_REQ && len >= 1 + kPubKeySize)
    {
        const uint8_t* pubkey = &data[1];
        uint32_t tag = 0;
        uint32_t est_timeout = 0;
        bool sent_flood = false;
        if (!app_.meshCoreSendPeerRequestType(pubkey,
                                              kPubKeySize,
                                              0x01,
                                              &tag,
                                              &est_timeout,
                                              &sent_flood))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }

        ++stats_tx_packets_;
        ++stats_tx_flood_;
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = sent_flood ? 1U : 0U;
        std::memcpy(&out[2], &tag, sizeof(tag));
        std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SET_ADVERT_NAME && len >= 2)
    {
        const size_t nlen = std::min(len - 1, sizeof(cfg.node_name) - 1);
        std::memcpy(cfg.node_name, &data[1], nlen);
        cfg.node_name[nlen] = '\0';
        app_.setMeshCorePhoneConfig(cfg);
        app_.saveConfig();
        app_.applyUserInfo();
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SET_ADVERT_LATLON && len >= 9)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        int32_t lat = 0;
        int32_t lon = 0;
        std::memcpy(&lat, &data[1], sizeof(lat));
        std::memcpy(&lon, &data[5], sizeof(lon));
        if (!hooks_->setAdvertLocation(lat, lon))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_ADD_UPDATE_CONTACT)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        if (!hooks_->upsertContactFromFrame(data, len))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_REMOVE_CONTACT && len >= 1 + kPubKeySize)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        if (!hooks_->removeContact(&data[1], kPubKeySize))
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_EXPORT_CONTACT)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint8_t out[kMaxFrameSize] = {};
        size_t out_len = kMaxFrameSize - 1;
        const uint8_t* pubkey = (len >= 1 + kPubKeySize) ? &data[1] : nullptr;
        const size_t pubkey_len = pubkey ? kPubKeySize : 0;
        if (!hooks_->exportContact(pubkey, pubkey_len, &out[1], &out_len))
        {
            enqueueErr(pubkey ? ERR_CODE_NOT_FOUND : ERR_CODE_TABLE_FULL);
            return;
        }
        if (out_len == 0 || out_len > (kMaxFrameSize - 1))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }
        out[0] = RESP_CODE_EXPORT_CONTACT;
        enqueueFrame(out, out_len + 1);
        return;
    }

    if (cmd == CMD_IMPORT_CONTACT && len >= 2)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        if (!hooks_->importContact(&data[1], len - 1))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SHARE_CONTACT && len >= 1 + kPubKeySize)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        if (!hooks_->shareContact(&data[1], kPubKeySize))
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SYNC_NEXT_MESSAGE)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint8_t out[kMaxFrameSize] = {};
        size_t out_len = 0;
        if (hooks_->popOfflineMessage(out, &out_len))
        {
            enqueueFrame(out, out_len);
        }
        else
        {
            const uint8_t code = RESP_CODE_NO_MORE_MESSAGES;
            enqueueFrame(&code, 1);
        }
        return;
    }

    if (cmd == CMD_SEND_SELF_ADVERT)
    {
        const bool broadcast = (len >= 2 && data[1] == 1);
        if (app_.meshCoreSendSelfAdvert(broadcast))
        {
            ++stats_tx_packets_;
            if (broadcast)
            {
                ++stats_tx_flood_;
            }
            else
            {
                ++stats_tx_direct_;
            }
            enqueueSentOk();
        }
        else
        {
            enqueueErr(ERR_CODE_BAD_STATE);
        }
        return;
    }

    if (cmd == CMD_GET_DEVICE_TIME)
    {
        uint8_t out[5] = {};
        out[0] = RESP_CODE_CURR_TIME;
        const uint32_t now = nowSeconds();
        std::memcpy(&out[1], &now, sizeof(now));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SET_DEVICE_TIME && len >= 5)
    {
        uint32_t epoch = 0;
        std::memcpy(&epoch, &data[1], sizeof(epoch));
        if (app_.syncCurrentEpochSeconds(epoch))
        {
            enqueueSentOk();
        }
        else
        {
            enqueueErr(ERR_CODE_BAD_STATE);
        }
        return;
    }

    if (cmd == CMD_GET_BATT_AND_STORAGE)
    {
        uint8_t out[11] = {};
        out[0] = RESP_CODE_BATT_AND_STORAGE;
        const auto battery = hooks_ ? hooks_->getBatteryInfo() : MeshCorePhoneBatteryInfo{};
        const uint16_t mv = battery.millivolts;
        const uint32_t used = 0;
        const uint32_t total = 0;
        std::memcpy(&out[1], &mv, sizeof(mv));
        std::memcpy(&out[3], &used, sizeof(used));
        std::memcpy(&out[7], &total, sizeof(total));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SET_RADIO_PARAMS && len >= 11)
    {
        uint32_t freq = 0;
        uint32_t bw = 0;
        std::memcpy(&freq, &data[1], sizeof(freq));
        std::memcpy(&bw, &data[5], sizeof(bw));
        const uint8_t sf = data[9];
        const uint8_t cr = data[10];
        if (freq < 300000U || freq > 2500000U || bw < 7000U || bw > 500000U || sf < 5U || sf > 12U || cr < 5U ||
            cr > 8U)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        cfg.mesh.meshcore_freq_mhz = static_cast<float>(freq) / 1000.0f;
        cfg.mesh.meshcore_bw_khz = static_cast<float>(bw) / 1000.0f;
        cfg.mesh.meshcore_sf = sf;
        cfg.mesh.meshcore_cr = cr;
        app_.setMeshCorePhoneConfig(cfg);
        app_.saveConfig();
        app_.applyMeshConfig();
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SET_RADIO_TX_POWER && len >= 2)
    {
        const int8_t tx = static_cast<int8_t>(data[1]);
        if (tx < cfg.tx_power_min_dbm || tx > cfg.tx_power_max_dbm)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        cfg.mesh.tx_power = tx;
        app_.setMeshCorePhoneConfig(cfg);
        app_.saveConfig();
        app_.applyMeshConfig();
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SET_TUNING_PARAMS && len >= 9)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        MeshCorePhoneTuningParams params{};
        std::memcpy(&params.rx_delay_base_ms, &data[1], sizeof(params.rx_delay_base_ms));
        std::memcpy(&params.airtime_factor_milli, &data[5], sizeof(params.airtime_factor_milli));
        if (!hooks_->setTuningParams(params))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_GET_TUNING_PARAMS)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        MeshCorePhoneTuningParams params{};
        if (!hooks_->getTuningParams(&params))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint8_t out[9] = {};
        out[0] = RESP_CODE_TUNING_PARAMS;
        std::memcpy(&out[1], &params.rx_delay_base_ms, sizeof(params.rx_delay_base_ms));
        std::memcpy(&out[5], &params.airtime_factor_milli, sizeof(params.airtime_factor_milli));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SET_OTHER_PARAMS && len >= 2)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        const uint8_t manual_add_contacts = data[1];
        const uint8_t telemetry_bits = (len >= 3) ? data[2] : 0;
        const bool has_multi_acks = (len >= 5);
        const uint8_t advert_loc_policy = (len >= 4) ? data[3] : 0;
        const uint8_t multi_acks = has_multi_acks ? data[4] : 0;
        if (!hooks_->setOtherParams(manual_add_contacts, telemetry_bits, has_multi_acks, advert_loc_policy, multi_acks))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_GET_CHANNEL && len >= 2)
    {
        const uint8_t channel_idx = data[1];
        if (channel_idx >= chat::kMeshCoreChannelMaxCount)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        uint8_t out[kMaxFrameSize] = {};
        size_t index = 0;
        out[index++] = RESP_CODE_CHANNEL_INFO;
        out[index++] = channel_idx;
        const auto& channel = cfg.mesh.meshCoreChannel(channel_idx);
        copyBounded(reinterpret_cast<char*>(&out[index]), 32, channel.name);
        index += 32;
        std::memcpy(&out[index], channel.key, chat::kMeshCoreChannelKeyLen);
        index += chat::kMeshCoreChannelKeyLen;
        enqueueFrame(out, index);
        return;
    }

    if (cmd == CMD_EXPORT_PRIVATE_KEY)
    {
        uint8_t priv[chat::meshcore::kMeshCorePrivKeySize] = {};
        if (!app_.meshCoreExportIdentityPrivateKey(priv, sizeof(priv)))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint8_t out[1 + chat::meshcore::kMeshCorePrivKeySize] = {};
        out[0] = RESP_CODE_PRIVATE_KEY;
        std::memcpy(&out[1], priv, sizeof(priv));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_IMPORT_PRIVATE_KEY && len >= 1 + chat::meshcore::kMeshCorePrivKeySize)
    {
        if (!app_.meshCoreImportIdentityPrivateKey(&data[1], chat::meshcore::kMeshCorePrivKeySize))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SEND_PATH_DISCOVERY_REQ)
    {
        if (len < 2 + kPubKeySize || data[1] != 0)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        const uint8_t* pubkey = &data[2];
        uint8_t req_data[9] = {};
        req_data[0] = 0x03;
        req_data[1] = static_cast<uint8_t>(~0x01U);
        const uint32_t nonce = sys::millis_now();
        std::memcpy(&req_data[5], &nonce, sizeof(nonce));

        uint32_t tag = 0;
        uint32_t est_timeout = 0;
        bool sent_flood = false;
        if (!app_.meshCoreSendPeerRequestPayload(pubkey,
                                                 kPubKeySize,
                                                 req_data,
                                                 sizeof(req_data),
                                                 true,
                                                 &tag,
                                                 &est_timeout,
                                                 &sent_flood))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }

        ++stats_tx_packets_;
        ++stats_tx_flood_;
        if (hooks_)
        {
            hooks_->onPendingPathDiscoveryRequest(tag);
            hooks_->onSentRoute(sent_flood);
        }
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = sent_flood ? 1U : 0U;
        std::memcpy(&out[2], &tag, sizeof(tag));
        std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SEND_RAW_DATA && len >= 6)
    {
        size_t index = 1;
        uint8_t profile = 0;
        uint8_t path_len = 0;
        if (data[index] == 0x80)
        {
            if (len < 1 + 1 + 1 + 1 + 4)
            {
                enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
                return;
            }
            ++index;
            profile = data[index++];
            path_len = data[index++];
        }
        else
        {
            const int8_t legacy_path_len = static_cast<int8_t>(data[index++]);
            if (legacy_path_len < 0)
            {
                enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
                return;
            }
            path_len = static_cast<uint8_t>(legacy_path_len);
        }
        const uint8_t hash_bytes = profile == 1 ? 2 : 1;
        if ((path_len % hash_bytes) != 0 || (index + static_cast<size_t>(path_len) + 4U) > len)
        {
            enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
            return;
        }
        const uint8_t* path = &data[index];
        index += static_cast<size_t>(path_len);
        const uint8_t* payload = &data[index];
        const size_t payload_len = len - index;
        uint32_t est_timeout = 0;
        if (!app_.meshCoreSendRawDataEx(profile, path, static_cast<size_t>(path_len),
                                        payload, payload_len, &est_timeout))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }
        ++stats_tx_packets_;
        ++stats_tx_direct_;
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SEND_BINARY_REQ && len >= 1 + kPubKeySize + 1)
    {
        uint8_t resolved_pubkey[kPubKeySize] = {};
        const uint8_t* pubkey = &data[1];
        if (hooks_ && !hooks_->resolvePeerPublicKey(&data[1], kPubKeySize, resolved_pubkey, sizeof(resolved_pubkey)))
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        if (hooks_)
        {
            pubkey = resolved_pubkey;
        }
        const uint8_t* payload = &data[1 + kPubKeySize];
        const size_t payload_len = len - (1 + kPubKeySize);
        if (payload_len == 0)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        uint32_t tag = 0;
        uint32_t est_timeout = 0;
        bool sent_flood = false;
        if (!app_.meshCoreSendPeerRequestPayload(pubkey,
                                                 kPubKeySize,
                                                 payload,
                                                 payload_len,
                                                 false,
                                                 &tag,
                                                 &est_timeout,
                                                 &sent_flood))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }

        ++stats_tx_packets_;
        ++stats_tx_flood_;
        if (hooks_)
        {
            hooks_->onPendingBinaryRequest(tag);
            hooks_->onSentRoute(sent_flood);
        }
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = sent_flood ? 1U : 0U;
        std::memcpy(&out[2], &tag, sizeof(tag));
        std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SEND_TELEMETRY_REQ)
    {
        if (len == 4)
        {
            uint8_t out[kMaxFrameSize] = {};
            size_t index = 0;
            out[index++] = PUSH_CODE_TELEMETRY_RESPONSE;
            out[index++] = 0;
            uint8_t prefix[kPrefixSize] = {};
            uint8_t pubkey[kPubKeySize] = {};
            if (app_.meshCoreExportIdentityPublicKey(pubkey, sizeof(pubkey)))
            {
                std::memcpy(prefix, pubkey, kPrefixSize);
            }
            if (prefix[0] == 0)
            {
                const uint32_t self_id = app_.getSelfNodeId();
                std::memcpy(prefix, &self_id, std::min(sizeof(self_id), sizeof(prefix)));
            }
            std::memcpy(&out[index], prefix, sizeof(prefix));
            index += sizeof(prefix);
            const auto battery = hooks_ ? hooks_->getBatteryInfo() : MeshCorePhoneBatteryInfo{};
            const uint16_t mv = battery.millivolts;
            const uint16_t lpp_val = static_cast<uint16_t>(mv / 10U);
            out[index++] = 1;
            out[index++] = 116;
            std::memcpy(&out[index], &lpp_val, sizeof(lpp_val));
            index += sizeof(lpp_val);
            enqueueFrame(out, index);
            return;
        }
        if (len >= 4 + kPubKeySize)
        {
            uint8_t resolved_pubkey[kPubKeySize] = {};
            const uint8_t* pubkey = &data[4];
            if (hooks_ && !hooks_->resolvePeerPublicKey(&data[4], kPubKeySize, resolved_pubkey, sizeof(resolved_pubkey)))
            {
                enqueueErr(ERR_CODE_NOT_FOUND);
                return;
            }
            if (hooks_)
            {
                pubkey = resolved_pubkey;
            }
            uint32_t tag = 0;
            uint32_t est_timeout = 0;
            bool sent_flood = false;
            if (!app_.meshCoreSendPeerRequestType(pubkey, kPubKeySize, 0x03, &tag, &est_timeout, &sent_flood))
            {
                enqueueErr(ERR_CODE_TABLE_FULL);
                return;
            }
            ++stats_tx_packets_;
            ++stats_tx_flood_;
            if (hooks_)
            {
                hooks_->onPendingTelemetryRequest(tag);
                hooks_->onSentRoute(sent_flood);
            }
            uint8_t out[10] = {};
            out[0] = RESP_CODE_SENT;
            out[1] = sent_flood ? 1U : 0U;
            std::memcpy(&out[2], &tag, sizeof(tag));
            std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
            enqueueFrame(out, sizeof(out));
            return;
        }
        enqueueErr(ERR_CODE_ILLEGAL_ARG);
        return;
    }

    if (cmd == CMD_SEND_TRACE_PATH && len > 10)
    {
        uint32_t tag = 0;
        uint32_t auth = 0;
        std::memcpy(&tag, &data[1], sizeof(tag));
        std::memcpy(&auth, &data[5], sizeof(auth));
        const uint8_t flags = data[9];
        const size_t path_len = len - 10;
        const uint8_t path_sz_bits = flags & 0x03U;
        const size_t path_stride = static_cast<size_t>(1U << path_sz_bits);
        if (path_stride == 0 || (path_len >> path_sz_bits) > kMaxPathSize || (path_len % path_stride) != 0)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        uint32_t est_timeout = 0;
        if (!app_.meshCoreSendTracePath(&data[10], path_len, tag, auth, flags, &est_timeout))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }
        ++stats_tx_packets_;
        ++stats_tx_direct_;
        uint8_t out[10] = {};
        out[0] = RESP_CODE_SENT;
        out[1] = 0;
        std::memcpy(&out[2], &tag, sizeof(tag));
        std::memcpy(&out[6], &est_timeout, sizeof(est_timeout));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_GET_ADVERT_PATH && len >= 2 + kPubKeySize)
    {
        const uint8_t* pubkey = &data[2];
        uint32_t ts = 0;
        uint8_t path_len = 0;
        uint8_t path[kMaxPathSize] = {};
        MeshCorePhonePathMetadata path_meta{};
        path_meta.profile = 0;
        path_meta.hash_bytes = 1;
        bool found = false;
        if (hooks_)
        {
            MeshCorePhoneAdvertPath advert_path{};
            found = hooks_->lookupAdvertPathEx(pubkey, kPubKeySize, &advert_path);
            if (found)
            {
                ts = advert_path.timestamp;
                path_len = advert_path.path_len;
                std::memcpy(path, advert_path.path, std::min<size_t>(path_len, kMaxPathSize));
                path_meta = advert_path.meta;
            }
            else
            {
                size_t lookup_len = kMaxPathSize;
                found = hooks_->lookupAdvertPath(pubkey, kPubKeySize, &ts, path, &lookup_len);
                if (found)
                {
                    path_len = static_cast<uint8_t>(std::min(lookup_len, static_cast<size_t>(kMaxPathSize)));
                }
            }
        }
        PhoneNodeView entry{};
        for (size_t node_index = 0; node_index < app_.phoneNodeCount(); ++node_index)
        {
            if (!app_.getPhoneNodeByIndex(node_index, entry))
            {
                continue;
            }
            if (found)
            {
                break;
            }
            if (entry.node_id == 0)
            {
                continue;
            }
            uint32_t entry_id = 0;
            std::memcpy(&entry_id, pubkey, std::min(sizeof(entry_id), kPubKeySize));
            if (entry.node_id == entry_id)
            {
                ts = entry.last_seen;
                found = true;
                break;
            }
        }
        if (!found)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        uint8_t out[kMaxFrameSize] = {};
        size_t index = 0;
        out[index++] = RESP_CODE_ADVERT_PATH;
        std::memcpy(&out[index], &ts, sizeof(ts));
        index += sizeof(ts);
        out[index++] = path_len;
        if (path_len > 0)
        {
            std::memcpy(&out[index], path, path_len);
            index += path_len;
        }
        if (path_meta.hash_bytes == 0)
        {
            path_meta.hash_bytes = 1;
        }
        if (path_meta.hop_count == 0 && path_len > 0)
        {
            path_meta.hop_count = static_cast<uint8_t>(
                path_len / std::max<uint8_t>(path_meta.hash_bytes, 1));
        }
        appendPathMetadataExt(out, sizeof(out), index, path_meta);
        enqueueFrame(out, index);
        return;
    }

    if (cmd == CMD_REBOOT && len >= 7)
    {
        if (std::memcmp(&data[1], "reboot", 6) != 0)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        sys::sleep_ms(100);
        app_.restartDevice();
        return;
    }

    if (cmd == CMD_GET_CONTACT_BY_KEY && len >= 2)
    {
        const uint8_t* key = &data[1];
        const size_t key_len = len - 1;
        const size_t meshcore_contact_count = hooks_ ? hooks_->meshCoreContactCount() : 0;
        if (meshcore_contact_count > 0)
        {
            for (size_t contact_index = 0; contact_index < meshcore_contact_count; ++contact_index)
            {
                contact_scratch_ = {};
                if (!hooks_->getMeshCoreContactByIndex(contact_index, &contact_scratch_))
                {
                    continue;
                }
                if (std::memcmp(contact_scratch_.pubkey,
                                key,
                                std::min(key_len, sizeof(contact_scratch_.pubkey))) != 0)
                {
                    continue;
                }
                frame_scratch_ = {};
                if (buildContactFrame(contact_scratch_, RESP_CODE_CONTACT, frame_scratch_))
                {
                    enqueueFrame(frame_scratch_.buf.data(), frame_scratch_.len);
                    return;
                }
            }
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }

        PhoneNodeView entry{};
        for (size_t node_index = 0; node_index < app_.phoneNodeCount(); ++node_index)
        {
            if (!app_.getPhoneNodeByIndex(node_index, entry))
            {
                continue;
            }
            if (entry.node_id == 0)
            {
                continue;
            }
            if (std::memcmp(&entry.node_id, key, std::min(key_len, sizeof(entry.node_id))) == 0)
            {
                frame_scratch_ = {};
                if (buildContactFromNode(entry, RESP_CODE_CONTACT, frame_scratch_))
                {
                    enqueueFrame(frame_scratch_.buf.data(), frame_scratch_.len);
                    return;
                }
            }
        }
        enqueueErr(ERR_CODE_NOT_FOUND);
        return;
    }

    if (cmd == CMD_RESET_PATH && len >= 1 + kPubKeySize)
    {
        app_.meshCoreSetFloodScopeKey(nullptr, 0);
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SIGN_START)
    {
        sign_active_ = true;
        sign_data_len_ = 0;
        uint8_t out[6] = {};
        out[0] = RESP_CODE_SIGN_START;
        out[1] = 0;
        const uint32_t max_len = static_cast<uint32_t>(kSignDataMaxLen);
        std::memcpy(&out[2], &max_len, sizeof(max_len));
        enqueueFrame(out, sizeof(out));
        return;
    }

    if (cmd == CMD_SIGN_DATA && len > 1)
    {
        if (!sign_active_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        const size_t data_len = len - 1;
        if (data_len > (kSignDataMaxLen - sign_data_len_))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        std::memcpy(sign_data_.data() + sign_data_len_, &data[1], data_len);
        sign_data_len_ += data_len;
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SIGN_FINISH)
    {
        if (!sign_active_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        sign_active_ = false;
        uint8_t sig[chat::meshcore::kMeshCoreSignatureSize] = {};
        if (!app_.meshCoreSignPayload(sign_data_.data(), sign_data_len_, sig, sizeof(sig)))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            sign_data_len_ = 0;
            return;
        }
        uint8_t out[1 + chat::meshcore::kMeshCoreSignatureSize] = {};
        out[0] = RESP_CODE_SIGNATURE;
        std::memcpy(&out[1], sig, sizeof(sig));
        enqueueFrame(out, sizeof(out));
        sign_data_len_ = 0;
        return;
    }

    if (cmd == CMD_SET_CHANNEL && len >= 2 + 32 + 32)
    {
        enqueueErr(ERR_CODE_UNSUPPORTED_CMD);
        return;
    }

    if (cmd == CMD_SET_CHANNEL && len >= 2 + 32 + 16)
    {
        const uint8_t channel_idx = data[1];
        if (channel_idx >= chat::kMeshCoreChannelMaxCount)
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
            return;
        }
        auto& channel = cfg.mesh.meshCoreChannel(channel_idx);
        copyBounded(channel.name,
                    sizeof(channel.name),
                    reinterpret_cast<const char*>(&data[2]));
        std::memcpy(channel.key, &data[34], chat::kMeshCoreChannelKeyLen);
        if (channel_idx == 0U)
        {
            channel.enabled = true;
            if (channel.name[0] == '\0')
            {
                copyBounded(channel.name, sizeof(channel.name), "Public");
            }
        }
        else
        {
            channel.enabled = (channel.name[0] != '\0') ||
                              !chat::isAllZeroKeyBytes(channel.key, chat::kMeshCoreChannelKeyLen);
        }
        cfg.mesh.meshcore_channel_slot = channel_idx;
        cfg.mesh.syncMeshCoreLegacyChannelMirror();
        app_.setMeshCorePhoneConfig(cfg);
        app_.saveConfig();
        app_.applyMeshConfig();
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SEND_CONTROL_DATA && len >= 2 && (data[1] & 0x80U) != 0)
    {
        if (!app_.meshCoreSendControlData(&data[1], len - 1))
        {
            enqueueErr(ERR_CODE_TABLE_FULL);
            return;
        }
        ++stats_tx_packets_;
        ++stats_tx_direct_;
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SET_DEVICE_PIN && len >= 5)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint32_t pin = 0;
        std::memcpy(&pin, &data[1], sizeof(pin));
        if (!hooks_->setDevicePin(pin))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_GET_CUSTOM_VARS)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        std::string vars;
        if (!hooks_->getCustomVars(&vars))
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        uint8_t out[kMaxFrameSize] = {};
        out[0] = RESP_CODE_CUSTOM_VARS;
        const size_t copy_len = std::min(vars.size(), static_cast<size_t>(kMaxFrameSize - 1));
        if (copy_len > 0)
        {
            std::memcpy(&out[1], vars.data(), copy_len);
        }
        enqueueFrame(out, copy_len + 1);
        return;
    }

    if (cmd == CMD_SET_CUSTOM_VAR && len >= 4)
    {
        if (!hooks_)
        {
            enqueueErr(ERR_CODE_BAD_STATE);
            return;
        }
        std::vector<uint8_t> buf(data + 1, data + len);
        buf.push_back(0);
        char* key = reinterpret_cast<char*>(buf.data());
        char* value = std::strchr(key, ':');
        if (!value)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        *value++ = 0;
        if (!hooks_->setCustomVar(key, value))
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_SET_FLOOD_SCOPE && len >= 2 && data[1] == 0)
    {
        if (len >= 18)
        {
            app_.meshCoreSetFloodScopeKey(&data[2], 16);
        }
        else
        {
            app_.meshCoreSetFloodScopeKey(nullptr, 0);
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_HAS_CONNECTION && len >= 1 + kPubKeySize)
    {
        const bool connected = hooks_ ? hooks_->hasActiveConnection(&data[1], kPubKeySize)
                                      : (resolveNodeIdFromPrefix(&data[1], sizeof(uint32_t)) != 0);
        if (connected)
        {
            enqueueSentOk();
        }
        else
        {
            enqueueErr(ERR_CODE_NOT_FOUND);
        }
        return;
    }

    if (cmd == CMD_LOGOUT && len >= 1 + kPubKeySize)
    {
        if (hooks_)
        {
            hooks_->logoutActiveConnection(&data[1], kPubKeySize);
        }
        enqueueSentOk();
        return;
    }

    if (cmd == CMD_GET_STATS && len >= 2)
    {
        const uint8_t stats_type = data[1];
        if (stats_type == STATS_TYPE_CORE)
        {
            uint8_t out[16] = {};
            size_t index = 0;
            out[index++] = RESP_CODE_STATS;
            out[index++] = STATS_TYPE_CORE;
            const auto battery = hooks_ ? hooks_->getBatteryInfo() : MeshCorePhoneBatteryInfo{};
            const uint16_t mv = battery.millivolts;
            const uint32_t uptime = sys::uptime_seconds_now();
            const uint16_t err_flags = 0;
            const uint8_t queue_len = static_cast<uint8_t>(tx_queue_.size());
            std::memcpy(&out[index], &mv, sizeof(mv));
            index += sizeof(mv);
            std::memcpy(&out[index], &uptime, sizeof(uptime));
            index += sizeof(uptime);
            std::memcpy(&out[index], &err_flags, sizeof(err_flags));
            index += sizeof(err_flags);
            out[index++] = queue_len;
            enqueueFrame(out, index);
            return;
        }

        if (stats_type == STATS_TYPE_RADIO)
        {
            uint8_t out[16] = {};
            size_t index = 0;
            out[index++] = RESP_CODE_STATS;
            out[index++] = STATS_TYPE_RADIO;
            MeshCorePhoneRadioStats stats{};
            if (hooks_)
            {
                hooks_->getRadioStats(&stats);
            }
            const int16_t noise_floor = stats.noise_floor_dbm;
            const int8_t last_rssi = stats.last_rssi_dbm;
            const int8_t last_snr = stats.last_snr_qdb;
            const uint32_t tx_air = stats.tx_air_seconds;
            const uint32_t rx_air = stats.rx_air_seconds;
            std::memcpy(&out[index], &noise_floor, sizeof(noise_floor));
            index += sizeof(noise_floor);
            out[index++] = static_cast<uint8_t>(last_rssi);
            out[index++] = static_cast<uint8_t>(last_snr);
            std::memcpy(&out[index], &tx_air, sizeof(tx_air));
            index += sizeof(tx_air);
            std::memcpy(&out[index], &rx_air, sizeof(rx_air));
            index += sizeof(rx_air);
            enqueueFrame(out, index);
            return;
        }

        if (stats_type == STATS_TYPE_PACKETS)
        {
            uint8_t out[32] = {};
            size_t index = 0;
            out[index++] = RESP_CODE_STATS;
            out[index++] = STATS_TYPE_PACKETS;
            MeshCorePhonePacketStats stats{};
            stats.rx_packets = stats_rx_packets_;
            stats.tx_packets = stats_tx_packets_;
            stats.tx_flood = stats_tx_flood_;
            stats.tx_direct = stats_tx_direct_;
            stats.rx_flood = stats_rx_flood_;
            stats.rx_direct = stats_rx_direct_;
            if (hooks_)
            {
                hooks_->getPacketStats(&stats);
            }
            uint32_t counts[6] = {
                stats.rx_packets,
                stats.tx_packets,
                stats.tx_flood,
                stats.tx_direct,
                stats.rx_flood,
                stats.rx_direct,
            };
            std::memcpy(&out[index], counts, sizeof(counts));
            index += sizeof(counts);
            enqueueFrame(out, index);
            return;
        }

        enqueueErr(ERR_CODE_ILLEGAL_ARG);
        return;
    }

    if (cmd == CMD_FACTORY_RESET && len >= 6)
    {
        if (std::memcmp(&data[1], "reset", 5) != 0)
        {
            enqueueErr(ERR_CODE_ILLEGAL_ARG);
            return;
        }
        app_.resetMeshConfig();
        app_.clearNodeDb();
        app_.clearMessageDb();
        app_.setBleEnabled(true);
        if (hooks_)
        {
            hooks_->onFactoryReset();
        }
        tx_queue_.clear();
        sign_data_len_ = 0;
        sign_active_ = false;
        enqueueSentOk();
        sys::sleep_ms(100);
        app_.restartDevice();
        return;
    }

    enqueueErr(ERR_CODE_ILLEGAL_ARG);
}

void MeshCorePhoneCore::enqueueFrame(const uint8_t* data, size_t len)
{
    if (!data || len == 0)
    {
        return;
    }
    tx_queue_.pushDropOldest(data, std::min(len, MeshCoreBleFrame::kMaxLen));
}

void MeshCorePhoneCore::enqueueSentOk()
{
    const uint8_t code = RESP_CODE_OK;
    enqueueFrame(&code, 1);
}

void MeshCorePhoneCore::enqueueErr(uint8_t err)
{
    const uint8_t buf[2] = {RESP_CODE_ERR, err};
    enqueueFrame(buf, sizeof(buf));
}

void MeshCorePhoneCore::enqueueRawDataPush(const chat::MeshIncomingData& msg)
{
    ++stats_rx_packets_;
    if (msg.rx_meta.direct)
    {
        ++stats_rx_direct_;
    }
    else
    {
        ++stats_rx_flood_;
    }

    MeshCoreBleFrame frame{};
    size_t index = 0;
    frame.buf[index++] = PUSH_CODE_RAW_DATA;
    const size_t payload_len = std::min(msg.payload.size(), frame.buf.size() - index);
    if (payload_len > 0)
    {
        std::memcpy(&frame.buf[index], msg.payload.data(), payload_len);
        index += payload_len;
    }
    frame.len = index;
    tx_queue_.pushDropOldest(frame.buf.data(), frame.len);
}

uint32_t MeshCorePhoneCore::resolveNodeIdFromPrefix(const uint8_t* prefix, size_t len) const
{
    if (!prefix || len == 0)
    {
        return 0;
    }

    uint32_t contact_node_id = 0;
    if (hooks_ && hooks_->resolveMeshCoreContactNodeId(prefix, len, &contact_node_id) &&
        contact_node_id != 0)
    {
        return contact_node_id;
    }

    if (len >= sizeof(uint32_t))
    {
        uint32_t node_id = 0;
        std::memcpy(&node_id, prefix, sizeof(node_id));
        if (node_id != 0)
        {
            return node_id;
        }
    }

    PhoneNodeView entry{};
    for (size_t node_index = 0; node_index < app_.phoneNodeCount(); ++node_index)
    {
        if (!app_.getPhoneNodeByIndex(node_index, entry))
        {
            continue;
        }
        if (entry.node_id == 0)
        {
            continue;
        }
        if (std::memcmp(&entry.node_id, prefix, std::min(len, sizeof(entry.node_id))) == 0)
        {
            return entry.node_id;
        }
    }
    return 0;
}

bool MeshCorePhoneCore::buildContactFrame(const MeshCorePhoneContactView& contact,
                                          uint8_t code,
                                          MeshCoreBleFrame& out) const
{
    size_t index = 0;
    out.buf[index++] = code;
    std::memcpy(&out.buf[index], contact.pubkey, kPubKeySize);
    index += kPubKeySize;
    out.buf[index++] = contact.type;
    out.buf[index++] = contact.flags;
    out.buf[index++] = contact.out_path_len;
    std::memset(&out.buf[index], 0, kMaxPathSize);
    if (contact.out_path_len > 0)
    {
        const size_t copy_len = std::min<size_t>(contact.out_path_len, kMaxPathSize);
        std::memcpy(&out.buf[index], contact.out_path, copy_len);
    }
    index += kMaxPathSize;

    char name[32] = {};
    copyBounded(name, sizeof(name), contact.name);
    if (name[0] == '\0')
    {
        std::snprintf(name, sizeof(name), "%02X%02X", contact.pubkey[0], contact.pubkey[1]);
    }
    copyBounded(reinterpret_cast<char*>(&out.buf[index]), 32, name);
    index += 32;

    const uint32_t last_adv = contact.last_advert;
    std::memcpy(&out.buf[index], &last_adv, sizeof(last_adv));
    index += sizeof(last_adv);
    std::memcpy(&out.buf[index], &contact.lat_i6, sizeof(contact.lat_i6));
    index += sizeof(contact.lat_i6);
    std::memcpy(&out.buf[index], &contact.lon_i6, sizeof(contact.lon_i6));
    index += sizeof(contact.lon_i6);
    const uint32_t lastmod = contact.lastmod != 0 ? contact.lastmod : last_adv;
    std::memcpy(&out.buf[index], &lastmod, sizeof(lastmod));
    index += sizeof(lastmod);

    MeshCorePhonePathMetadata meta = contact.path_meta;
    if (meta.hash_bytes == 0)
    {
        meta.hash_bytes = 1;
    }
    if (meta.hop_count == 0 && contact.out_path_len > 0)
    {
        meta.hop_count = static_cast<uint8_t>(contact.out_path_len / meta.hash_bytes);
    }
    appendPathMetadataExt(out.buf.data(), out.buf.size(), index, meta);

    out.len = index;
    return true;
}

bool MeshCorePhoneCore::buildContactFromNode(const PhoneNodeView& entry, uint8_t code, MeshCoreBleFrame& out) const
{
    size_t index = 0;
    out.buf[index++] = code;
    uint8_t pubkey[kPubKeySize] = {};
    std::memcpy(pubkey, &entry.node_id, std::min(sizeof(entry.node_id), sizeof(pubkey)));
    std::memcpy(&out.buf[index], pubkey, sizeof(pubkey));
    index += sizeof(pubkey);
    out.buf[index++] = ADV_TYPE_CHAT;
    out.buf[index++] = 0;
    out.buf[index++] = 0;
    std::memset(&out.buf[index], 0, kMaxPathSize);
    index += kMaxPathSize;

    char name[32] = {};
    copyBounded(name, sizeof(name), entry.long_name[0] != '\0' ? entry.long_name : entry.short_name);
    if (name[0] == '\0')
    {
        std::snprintf(name, sizeof(name), "%08lX", static_cast<unsigned long>(entry.node_id));
    }
    copyBounded(reinterpret_cast<char*>(&out.buf[index]), 32, name);
    index += 32;

    const uint32_t last_adv = entry.last_seen;
    std::memcpy(&out.buf[index], &last_adv, sizeof(last_adv));
    index += sizeof(last_adv);
    const MeshCorePhoneLocation location = hooks_ ? hooks_->getAdvertLocation() : MeshCorePhoneLocation{};
    const int32_t lat = location.lat_i6;
    const int32_t lon = location.lon_i6;
    std::memcpy(&out.buf[index], &lat, sizeof(lat));
    index += sizeof(lat);
    std::memcpy(&out.buf[index], &lon, sizeof(lon));
    index += sizeof(lon);
    std::memcpy(&out.buf[index], &last_adv, sizeof(last_adv));
    index += sizeof(last_adv);

    MeshCorePhonePathMetadata meta{};
    meta.profile = 0;
    meta.hash_bytes = 1;
    meta.hop_count = 0;
    appendPathMetadataExt(out.buf.data(), out.buf.size(), index, meta);

    out.len = index;
    return true;
}

} // namespace phone::meshcore
