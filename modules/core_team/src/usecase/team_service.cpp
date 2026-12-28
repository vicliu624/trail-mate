#include "team/usecase/team_service.h"

#include "team/domain/team_events.h"
#include "team/protocol/team_mgmt.h"
#include "team/protocol/team_portnum.h"
#include "team/protocol/team_wire.h"
#include <algorithm>
#include <cstdio>
#include <string>

namespace team
{
namespace
{

#define TEAM_LOG_ENABLE 0
#if TEAM_LOG_ENABLE
#define TEAM_LOG(...) std::printf(__VA_ARGS__)
#else
#define TEAM_LOG(...)
#endif

std::string toHex(const uint8_t* data, size_t len, size_t max_len = 64)
{
    if (!data || len == 0)
    {
        return {};
    }
    size_t capped = (len > max_len) ? max_len : len;
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(capped * 2);
    for (size_t i = 0; i < capped; ++i)
    {
        uint8_t b = data[i];
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 0x0F]);
    }
    if (capped < len)
    {
        out.append("..");
    }
    return out;
}

template <size_t N>
std::string hexFromArray(const std::array<uint8_t, N>& data)
{
    return toHex(data.data(), data.size(), data.size());
}

const char* mgmtTypeName(team::proto::TeamMgmtType type)
{
    switch (type)
    {
    case team::proto::TeamMgmtType::Status:
        return "Status";
    case team::proto::TeamMgmtType::Rotate:
        return "Rotate";
    case team::proto::TeamMgmtType::Leave:
        return "Leave";
    case team::proto::TeamMgmtType::Disband:
        return "Disband";
    case team::proto::TeamMgmtType::Kick:
        return "Kick";
    case team::proto::TeamMgmtType::TransferLeader:
        return "TransferLeader";
    case team::proto::TeamMgmtType::KeyDist:
        return "KeyDist";
    case team::proto::TeamMgmtType::KeyRequest:
        return "KeyRequest";
    default:
        return "Unknown";
    }
}

const char* teamPortName(uint32_t portnum)
{
    switch (portnum)
    {
    case team::proto::TEAM_MGMT_APP:
        return "TEAM_MGMT";
    case team::proto::TEAM_POSITION_APP:
        return "TEAM_POS";
    case team::proto::TEAM_WAYPOINT_APP:
        return "TEAM_WP";
    case team::proto::TEAM_TRACK_APP:
        return "TEAM_TRACK";
    case team::proto::TEAM_CHAT_APP:
        return "TEAM_CHAT";
    default:
        return "TEAM_OTHER";
    }
}

const char* teamErrorName(team::TeamProtocolError err)
{
    switch (err)
    {
    case team::TeamProtocolError::DecryptFail:
        return "DecryptFail";
    case team::TeamProtocolError::DecodeFail:
        return "DecodeFail";
    case team::TeamProtocolError::KeyMismatch:
        return "KeyMismatch";
    case team::TeamProtocolError::UnknownVersion:
        return "UnknownVersion";
    default:
        return "UnknownError";
    }
}

void logTeamEncrypted(const char* dir,
                      const chat::MeshIncomingData& data,
                      const team::proto::TeamEncrypted& envelope,
                      const std::vector<uint8_t>* plain,
                      const std::vector<uint8_t>* wire,
                      const char* result)
{
    std::string team_id_hex = hexFromArray(envelope.team_id);
    std::string nonce_hex = hexFromArray(envelope.nonce);
    std::string cipher_hex = toHex(envelope.ciphertext.data(),
                                   envelope.ciphertext.size(),
                                   envelope.ciphertext.size());
    TEAM_LOG("[TEAM] %s %s %s ver=%u flags=0x%02X key_id=%lu sender=%08lX team_id=%s nonce=%s cipher_len=%u cipher_hex=%s\n",
             dir,
             teamPortName(data.portnum),
             result ? result : "result",
             envelope.version,
             envelope.aad_flags,
             static_cast<unsigned long>(envelope.key_id),
             static_cast<unsigned long>(envelope.sender_id),
             team_id_hex.c_str(),
             nonce_hex.c_str(),
             static_cast<unsigned>(envelope.ciphertext.size()),
             cipher_hex.c_str());
    if (plain)
    {
        std::string plain_hex = toHex(plain->data(), plain->size(), plain->size());
        TEAM_LOG("[TEAM] %s %s plain_len=%u plain_hex=%s\n",
                 dir,
                 teamPortName(data.portnum),
                 static_cast<unsigned>(plain->size()),
                 plain_hex.c_str());
    }
    if (wire)
    {
        std::string wire_hex = toHex(wire->data(), wire->size(), wire->size());
        TEAM_LOG("[TEAM] %s %s wire_len=%u wire_hex=%s\n",
                 dir,
                 teamPortName(data.portnum),
                 static_cast<unsigned>(wire->size()),
                 wire_hex.c_str());
    }
}

void logTeamKick(const team::proto::TeamKick& msg, const char* dir)
{
    TEAM_LOG("[TEAM] %s Kick target=%08lX\n", dir, static_cast<unsigned long>(msg.target));
}

void logTeamTransferLeader(const team::proto::TeamTransferLeader& msg, const char* dir)
{
    TEAM_LOG("[TEAM] %s TransferLeader target=%08lX\n", dir, static_cast<unsigned long>(msg.target));
}

void logTeamKeyDist(const team::proto::TeamKeyDist& msg, const char* dir)
{
    TEAM_LOG("[TEAM] %s KeyDist team_id=%s key_id=%lu psk_len=%u psk=<redacted>\n",
             dir,
             hexFromArray(msg.team_id).c_str(),
             static_cast<unsigned long>(msg.key_id),
             static_cast<unsigned>(msg.channel_psk_len));
}

void logTeamKeyRequest(const team::proto::TeamKeyRequest& msg, const char* dir)
{
    TEAM_LOG("[TEAM] %s KeyRequest team_id=%s current_key_id=%lu requester=%08lX\n",
             dir,
             hexFromArray(msg.team_id).c_str(),
             static_cast<unsigned long>(msg.current_key_id),
             static_cast<unsigned long>(msg.requester_id));
}

void logTeamStatus(const team::proto::TeamStatus& msg, const char* dir)
{
    TEAM_LOG("[TEAM] %s Status key_id=%lu member_hash=%s params_has=%u pos_ms=%lu precision=%u flags=0x%08lX members=%u leader=%08lX\n",
             dir,
             static_cast<unsigned long>(msg.key_id),
             hexFromArray(msg.member_list_hash).c_str(),
             msg.params.has_params ? 1 : 0,
             static_cast<unsigned long>(msg.params.position_interval_ms),
             static_cast<unsigned>(msg.params.precision_level),
             static_cast<unsigned long>(msg.params.flags),
             msg.has_members ? static_cast<unsigned>(msg.members.size()) : 0u,
             static_cast<unsigned long>(msg.leader_id));
}

std::vector<uint8_t> buildAad(const team::proto::TeamEncrypted& envelope)
{
    std::vector<uint8_t> aad;
    aad.reserve(1 + 1 + 4 + 4 + envelope.team_id.size());
    aad.push_back(envelope.version);
    aad.push_back(envelope.aad_flags);

    uint32_t key_id = envelope.key_id;
    for (int i = 0; i < 4; ++i)
    {
        aad.push_back(static_cast<uint8_t>((key_id >> (8 * i)) & 0xFF));
    }

    const uint32_t sender_id = envelope.sender_id;
    for (int i = 0; i < 4; ++i)
    {
        aad.push_back(static_cast<uint8_t>((sender_id >> (8 * i)) & 0xFF));
    }

    aad.insert(aad.end(), envelope.team_id.begin(), envelope.team_id.end());
    return aad;
}

team::TeamEventContext makeContext(const chat::MeshIncomingData& data,
                                   const team::proto::TeamEncrypted* envelope,
                                   team::ITeamRuntime& runtime)
{
    team::TeamEventContext ctx;
    if (envelope)
    {
        ctx.team_id = envelope->team_id;
        ctx.key_id = envelope->key_id;
        if (envelope->sender_id != 0)
        {
            ctx.from = envelope->sender_id;
        }
    }
    if (ctx.from == 0)
    {
        ctx.from = data.from;
    }
    ctx.rx_meta = data.rx_meta;
    ctx.timestamp = runtime.nowUnixSeconds();
    return ctx;
}

} // namespace

TeamService::TeamService(team::ITeamCrypto& crypto,
                         chat::IMeshAdapter& mesh,
                         team::ITeamEventSink& sink,
                         team::ITeamRuntime& runtime)
    : crypto_(crypto), mesh_(mesh), sink_(sink), runtime_(runtime)
{
}

void TeamService::setKeys(const TeamKeys& keys)
{
    const bool changed = !keys_.valid || keys_.team_id != keys.team_id || keys_.key_id != keys.key_id;
    if (changed) team_member_ids_.clear();
    keys_ = keys;
    keys_.valid = true;
    if (changed) advancePositionGeneration();
}

void TeamService::clearKeys()
{
    const bool changed = keys_.valid;
    keys_ = TeamKeys{};
    team_member_ids_.clear();
    if (changed) advancePositionGeneration();
}

bool TeamService::setKeysFromPsk(const TeamId& team_id, uint32_t key_id,
                                 const uint8_t* psk, size_t psk_len)
{
    if (!psk || psk_len == 0)
    {
        return false;
    }

    TeamKeys keys{};
    keys.team_id = team_id;
    keys.key_id = key_id;

    if (!crypto_.deriveKey(psk, psk_len, "team_mgmt",
                           keys.mgmt_key.data(), keys.mgmt_key.size()))
    {
        return false;
    }
    if (!crypto_.deriveKey(psk, psk_len, "team_pos",
                           keys.pos_key.data(), keys.pos_key.size()))
    {
        return false;
    }
    if (!crypto_.deriveKey(psk, psk_len, "team_wp",
                           keys.wp_key.data(), keys.wp_key.size()))
    {
        return false;
    }
    if (!crypto_.deriveKey(psk, psk_len, "team_chat",
                           keys.chat_key.data(), keys.chat_key.size()))
    {
        return false;
    }
    setKeys(keys);
    return true;
}

void TeamService::processIncoming()
{
    chat::MeshIncomingData data;
    while (mesh_.pollIncomingData(&data))
    {
        for (auto* observer : incoming_data_observers_)
        {
            if (observer)
            {
                observer->onIncomingData(data);
            }
        }

        if (data.portnum == team::proto::TEAM_MGMT_APP)
        {
            std::string rx_raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX TEAM_MGMT raw from=%08lX len=%u hex=%s\n",
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     rx_raw_hex.c_str());

            team::proto::TeamEncrypted envelope;
            std::vector<uint8_t> plain;
            bool decoded_encrypted =
                decodeEncryptedPayload(data, keys_.mgmt_key.data(), keys_.mgmt_key.size(),
                                       &envelope, plain, false);

            uint8_t version = 0;
            team::proto::TeamMgmtType type = team::proto::TeamMgmtType::Status;
            std::vector<uint8_t> payload;

            if (decoded_encrypted)
            {
                logTeamEncrypted("RX", data, envelope, &plain, nullptr, "decrypt-ok");
                if (!team::proto::decodeTeamMgmtMessage(
                        plain.data(), plain.size(),
                        &version, &type, payload))
                {
                    std::string plain_hex = toHex(plain.data(), plain.size(), plain.size());
                    TEAM_LOG("[TEAM] RX TEAM_MGMT decode fail (encrypted) len=%u hex=%s\n",
                             static_cast<unsigned>(plain.size()),
                             plain_hex.c_str());
                    emitError(data, TeamProtocolError::DecodeFail, &envelope);
                    continue;
                }
                if (version != team::proto::kTeamMgmtVersion)
                {
                    std::string plain_hex = toHex(plain.data(), plain.size(), plain.size());
                    TEAM_LOG("[TEAM] RX TEAM_MGMT bad version (encrypted) ver=%u len=%u hex=%s\n",
                             static_cast<unsigned>(version),
                             static_cast<unsigned>(plain.size()),
                             plain_hex.c_str());
                    emitError(data, TeamProtocolError::UnknownVersion, &envelope);
                    continue;
                }
                std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
                TEAM_LOG("[TEAM] RX TEAM_MGMT encrypted ver=%u type=%s payload_len=%u payload_hex=%s\n",
                         static_cast<unsigned>(version),
                         mgmtTypeName(type),
                         static_cast<unsigned>(payload.size()),
                         payload_hex.c_str());
            }
            else
            {
                if (!team::proto::decodeTeamMgmtMessage(
                        data.payload.data(), data.payload.size(),
                        &version, &type, payload))
                {
                    TEAM_LOG("[TEAM] RX TEAM_MGMT plain decode fail len=%u hex=%s\n",
                             static_cast<unsigned>(data.payload.size()),
                             rx_raw_hex.c_str());
                    continue;
                }
                if (version != team::proto::kTeamMgmtVersion)
                {
                    TEAM_LOG("[TEAM] RX TEAM_MGMT plain bad version ver=%u len=%u hex=%s\n",
                             static_cast<unsigned>(version),
                             static_cast<unsigned>(data.payload.size()),
                             rx_raw_hex.c_str());
                    continue;
                }
                std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
                TEAM_LOG("[TEAM] RX TEAM_MGMT plain ver=%u type=%s payload_len=%u payload_hex=%s\n",
                         static_cast<unsigned>(version),
                         mgmtTypeName(type),
                         static_cast<unsigned>(payload.size()),
                         payload_hex.c_str());
            }

            switch (type)
            {
            case team::proto::TeamMgmtType::Kick:
            {
                if (!decoded_encrypted)
                {
                    break;
                }
                team::proto::TeamKick msg;
                if (!team::proto::decodeTeamKick(payload.data(), payload.size(), &msg))
                {
                    emitError(data, TeamProtocolError::DecodeFail,
                              decoded_encrypted ? &envelope : nullptr);
                    break;
                }
                logTeamKick(msg, "RX");
                TeamKickEvent event{makeContext(data, decoded_encrypted ? &envelope : nullptr, runtime_), msg};
                sink_.onTeamKick(event);
                rememberTeamMember(event.ctx.from);
                break;
            }
            case team::proto::TeamMgmtType::TransferLeader:
            {
                if (!decoded_encrypted)
                {
                    break;
                }
                team::proto::TeamTransferLeader msg;
                if (!team::proto::decodeTeamTransferLeader(payload.data(), payload.size(), &msg))
                {
                    emitError(data, TeamProtocolError::DecodeFail,
                              decoded_encrypted ? &envelope : nullptr);
                    break;
                }
                logTeamTransferLeader(msg, "RX");
                TeamTransferLeaderEvent event{makeContext(data, decoded_encrypted ? &envelope : nullptr, runtime_), msg};
                sink_.onTeamTransferLeader(event);
                rememberTeamMember(event.ctx.from);
                break;
            }
            case team::proto::TeamMgmtType::KeyDist:
            {
                team::proto::TeamKeyDist msg;
                if (!team::proto::decodeTeamKeyDist(payload.data(), payload.size(), &msg))
                {
                    emitError(data, TeamProtocolError::DecodeFail,
                              decoded_encrypted ? &envelope : nullptr);
                    break;
                }
                logTeamKeyDist(msg, "RX");
                TeamKeyDistEvent event{makeContext(data, decoded_encrypted ? &envelope : nullptr, runtime_), msg};
                sink_.onTeamKeyDist(event);
                rememberTeamMember(event.ctx.from);

                if (msg.channel_psk_len > 0 && msg.key_id != 0)
                {
                    setKeysFromPsk(msg.team_id, msg.key_id,
                                   msg.channel_psk.data(), msg.channel_psk_len);
                }
                break;
            }
            case team::proto::TeamMgmtType::KeyRequest:
            {
                if (!decoded_encrypted)
                {
                    break;
                }
                team::proto::TeamKeyRequest msg;
                if (!team::proto::decodeTeamKeyRequest(payload.data(), payload.size(), &msg))
                {
                    emitError(data, TeamProtocolError::DecodeFail,
                              decoded_encrypted ? &envelope : nullptr);
                    break;
                }
                auto ctx = makeContext(data, &envelope, runtime_);
                if (msg.requester_id == 0)
                {
                    msg.requester_id = ctx.from;
                }
                logTeamKeyRequest(msg, "RX");
                TeamKeyRequestEvent event{ctx, msg};
                sink_.onTeamKeyRequest(event);
                rememberTeamMember(event.ctx.from);
                break;
            }
            case team::proto::TeamMgmtType::Status:
            {
                team::proto::TeamStatus msg;
                if (!team::proto::decodeTeamStatus(payload.data(), payload.size(), &msg))
                {
                    emitError(data, TeamProtocolError::DecodeFail,
                              decoded_encrypted ? &envelope : nullptr);
                    break;
                }
                logTeamStatus(msg, "RX");
                TeamStatusEvent event{makeContext(data, decoded_encrypted ? &envelope : nullptr, runtime_), msg};
                sink_.onTeamStatus(event);
                updateTeamMemberRoster(msg, event.ctx.from);
                break;
            }
            default:
                break;
            }
        }
        else if (data.portnum == team::proto::TEAM_POSITION_APP)
        {
            std::string rx_raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX TEAM_POS raw from=%08lX len=%u hex=%s\n",
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     rx_raw_hex.c_str());
            team::proto::TeamEncrypted envelope;
            std::vector<uint8_t> plain;
            if (!decodeEncryptedPayload(data, keys_.pos_key.data(), keys_.pos_key.size(),
                                        &envelope, plain, true))
            {
                continue;
            }

            logTeamEncrypted("RX", data, envelope, &plain, nullptr, "decrypt-ok");
            TeamPositionEvent event{makeContext(data, &envelope, runtime_), plain};
            sink_.onTeamPosition(event);
            rememberTeamMember(event.ctx.from);
        }
        else if (data.portnum == team::proto::TEAM_WAYPOINT_APP)
        {
            std::string rx_raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX TEAM_WP raw from=%08lX len=%u hex=%s\n",
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     rx_raw_hex.c_str());
            team::proto::TeamEncrypted envelope;
            std::vector<uint8_t> plain;
            if (!decodeEncryptedPayload(data, keys_.wp_key.data(), keys_.wp_key.size(),
                                        &envelope, plain, true))
            {
                continue;
            }

            logTeamEncrypted("RX", data, envelope, &plain, nullptr, "decrypt-ok");
            team::proto::TeamWaypointMessage msg;
            if (!team::proto::decodeTeamWaypointMessage(plain.data(), plain.size(), &msg))
            {
                emitError(data, TeamProtocolError::DecodeFail, &envelope);
                continue;
            }
            TeamWaypointEvent event{makeContext(data, &envelope, runtime_), msg};
            sink_.onTeamWaypoint(event);
            rememberTeamMember(event.ctx.from);
        }
        else if (data.portnum == team::proto::TEAM_TRACK_APP)
        {
            std::string rx_raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX TEAM_TRACK raw from=%08lX len=%u hex=%s\n",
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     rx_raw_hex.c_str());
            team::proto::TeamEncrypted envelope;
            std::vector<uint8_t> plain;
            if (!decodeEncryptedPayload(data, keys_.pos_key.data(), keys_.pos_key.size(),
                                        &envelope, plain, true))
            {
                continue;
            }

            logTeamEncrypted("RX", data, envelope, &plain, nullptr, "decrypt-ok");
            TeamTrackEvent event{makeContext(data, &envelope, runtime_), plain};
            sink_.onTeamTrack(event);
            rememberTeamMember(event.ctx.from);
        }
        else if (data.portnum == team::proto::TEAM_CHAT_APP)
        {
            std::string rx_raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX TEAM_CHAT raw from=%08lX len=%u hex=%s\n",
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     rx_raw_hex.c_str());
            team::proto::TeamEncrypted envelope;
            std::vector<uint8_t> plain;
            if (!decodeEncryptedPayload(data, keys_.chat_key.data(), keys_.chat_key.size(),
                                        &envelope, plain, true))
            {
                continue;
            }

            logTeamEncrypted("RX", data, envelope, &plain, nullptr, "decrypt-ok");
            team::proto::TeamChatMessage msg;
            if (!team::proto::decodeTeamChatMessage(plain.data(), plain.size(), &msg))
            {
                emitError(data, TeamProtocolError::DecodeFail, &envelope);
                continue;
            }
            if (msg.header.version != team::proto::kTeamChatVersion)
            {
                emitError(data, TeamProtocolError::UnknownVersion, &envelope);
                continue;
            }
            TeamChatEvent event{makeContext(data, &envelope, runtime_), msg};
            sink_.onTeamChat(event);
            rememberTeamMember(event.ctx.from);
        }
        else if (unhandled_app_data_observer_)
        {
            unhandled_app_data_observer_->onUnhandledAppData(data);
        }
    }
}

void TeamService::addIncomingDataObserver(IncomingDataObserver* observer)
{
    if (!observer)
    {
        return;
    }
    for (auto* existing : incoming_data_observers_)
    {
        if (existing == observer)
        {
            return;
        }
    }
    incoming_data_observers_.push_back(observer);
}

void TeamService::removeIncomingDataObserver(IncomingDataObserver* observer)
{
    if (!observer)
    {
        return;
    }
    for (auto it = incoming_data_observers_.begin(); it != incoming_data_observers_.end(); ++it)
    {
        if (*it == observer)
        {
            incoming_data_observers_.erase(it);
            return;
        }
    }
}

bool TeamService::sendKick(const team::proto::TeamKick& msg,
                           chat::ChannelId channel, chat::NodeId dest,
                           bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamKick(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamKick(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT Kick payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    return sendMgmtEncrypted(team::proto::TeamMgmtType::Kick, payload, channel, dest,
                             want_ack, want_response);
}

bool TeamService::sendTransferLeader(const team::proto::TeamTransferLeader& msg,
                                     chat::ChannelId channel, chat::NodeId dest,
                                     bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamTransferLeader(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamTransferLeader(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT TransferLeader payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    return sendMgmtEncrypted(team::proto::TeamMgmtType::TransferLeader, payload, channel, dest,
                             want_ack, want_response);
}

bool TeamService::sendKeyDist(const team::proto::TeamKeyDist& msg,
                              chat::ChannelId channel, chat::NodeId dest,
                              bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamKeyDist(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamKeyDist(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT KeyDist payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    return sendMgmtEncrypted(team::proto::TeamMgmtType::KeyDist, payload, channel, dest,
                             want_ack, want_response);
}

bool TeamService::sendKeyDistPlain(const team::proto::TeamKeyDist& msg,
                                   chat::ChannelId channel, chat::NodeId dest,
                                   bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamKeyDist(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamKeyDist(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT KeyDist (plain) payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    return sendMgmtPlain(team::proto::TeamMgmtType::KeyDist, payload, channel, dest,
                         want_ack, want_response);
}

bool TeamService::sendKeyRequest(const team::proto::TeamKeyRequest& msg,
                                 chat::ChannelId channel, chat::NodeId dest,
                                 bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamKeyRequest(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamKeyRequest(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT KeyRequest payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    return sendMgmtEncrypted(team::proto::TeamMgmtType::KeyRequest,
                             payload,
                             channel,
                             dest,
                             want_ack,
                             want_response);
}

bool TeamService::sendStatus(const team::proto::TeamStatus& msg,
                             chat::ChannelId channel, chat::NodeId dest,
                             bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamStatus(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamStatus(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT Status payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    updateTeamMemberRoster(msg, mesh_.getNodeId());
    return sendMgmtEncrypted(team::proto::TeamMgmtType::Status, payload, channel, dest,
                             want_ack, want_response);
}

bool TeamService::sendStatusPlain(const team::proto::TeamStatus& msg,
                                  chat::ChannelId channel, chat::NodeId dest,
                                  bool want_ack, bool want_response)
{
    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamStatus(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        return false;
    }
    logTeamStatus(msg, "TX");
    std::string payload_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT Status (plain) payload_len=%u payload_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             payload_hex.c_str());
    updateTeamMemberRoster(msg, mesh_.getNodeId());
    return sendMgmtPlain(team::proto::TeamMgmtType::Status, payload, channel, dest,
                         want_ack, want_response);
}

bool TeamService::sendPosition(const std::vector<uint8_t>& payload,
                               chat::ChannelId channel, chat::NodeId dest,
                               bool want_ack, bool want_response)
{
    if (!keys_.valid)
    {
        last_send_error_ = SendError::KeysNotReady;
        TEAM_LOG("[TEAM] TX TEAM_POS keys not ready\n");
        return false;
    }

    team::proto::TeamEncrypted envelope;
    std::vector<uint8_t> wire;
    if (!encodeEncryptedPayload(payload, keys_.pos_key.data(), keys_.pos_key.size(),
                                &envelope, wire))
    {
        last_send_error_ = SendError::EncryptFail;
        TEAM_LOG("[TEAM] TX TEAM_POS encrypt fail plain_len=%u\n",
                 static_cast<unsigned>(payload.size()));
        return false;
    }
    std::string plain_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_POS plain_len=%u plain_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             plain_hex.c_str());
    std::string wire_hex = toHex(wire.data(), wire.size(), wire.size());
    TEAM_LOG("[TEAM] TX TEAM_POS wire_len=%u wire_hex=%s\n",
             static_cast<unsigned>(wire.size()),
             wire_hex.c_str());
    chat::MeshIncomingData dummy;
    dummy.portnum = team::proto::TEAM_POSITION_APP;
    dummy.want_response = want_response;
    logTeamEncrypted("TX", dummy, envelope, nullptr, nullptr, "encrypt-ok");
    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_POSITION_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_POS send fail wire_len=%u\n",
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

bool TeamService::sendWaypoint(const team::proto::TeamWaypointMessage& msg,
                               chat::ChannelId channel, chat::NodeId dest,
                               bool want_ack, bool want_response)
{
    if (!keys_.valid)
    {
        last_send_error_ = SendError::KeysNotReady;
        TEAM_LOG("[TEAM] TX TEAM_WP keys not ready\n");
        return false;
    }

    std::vector<uint8_t> payload;
    if (!team::proto::encodeTeamWaypointMessage(msg, payload))
    {
        last_send_error_ = SendError::EncodeFail;
        TEAM_LOG("[TEAM] TX TEAM_WP encode fail\n");
        return false;
    }

    team::proto::TeamEncrypted envelope;
    std::vector<uint8_t> wire;
    if (!encodeEncryptedPayload(payload, keys_.wp_key.data(), keys_.wp_key.size(),
                                &envelope, wire))
    {
        last_send_error_ = SendError::EncryptFail;
        TEAM_LOG("[TEAM] TX TEAM_WP encrypt fail plain_len=%u\n",
                 static_cast<unsigned>(payload.size()));
        return false;
    }
    std::string plain_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_WP plain_len=%u plain_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             plain_hex.c_str());
    std::string wire_hex = toHex(wire.data(), wire.size(), wire.size());
    TEAM_LOG("[TEAM] TX TEAM_WP wire_len=%u wire_hex=%s\n",
             static_cast<unsigned>(wire.size()),
             wire_hex.c_str());
    chat::MeshIncomingData dummy;
    dummy.portnum = team::proto::TEAM_WAYPOINT_APP;
    dummy.want_response = want_response;
    logTeamEncrypted("TX", dummy, envelope, nullptr, nullptr, "encrypt-ok");
    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_WAYPOINT_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_WP send fail wire_len=%u\n",
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

bool TeamService::sendTrack(const std::vector<uint8_t>& payload,
                            chat::ChannelId channel, chat::NodeId dest,
                            bool want_ack, bool want_response)
{
    if (!keys_.valid)
    {
        last_send_error_ = SendError::KeysNotReady;
        TEAM_LOG("[TEAM] TX TEAM_TRACK keys not ready\n");
        return false;
    }

    team::proto::TeamEncrypted envelope;
    std::vector<uint8_t> wire;
    if (!encodeEncryptedPayload(payload, keys_.pos_key.data(), keys_.pos_key.size(),
                                &envelope, wire))
    {
        last_send_error_ = SendError::EncryptFail;
        TEAM_LOG("[TEAM] TX TEAM_TRACK encrypt fail plain_len=%u\n",
                 static_cast<unsigned>(payload.size()));
        return false;
    }
    std::string plain_hex = toHex(payload.data(), payload.size(), payload.size());
    TEAM_LOG("[TEAM] TX TEAM_TRACK plain_len=%u plain_hex=%s\n",
             static_cast<unsigned>(payload.size()),
             plain_hex.c_str());
    std::string wire_hex = toHex(wire.data(), wire.size(), wire.size());
    TEAM_LOG("[TEAM] TX TEAM_TRACK wire_len=%u wire_hex=%s\n",
             static_cast<unsigned>(wire.size()),
             wire_hex.c_str());
    chat::MeshIncomingData dummy;
    dummy.portnum = team::proto::TEAM_TRACK_APP;
    dummy.want_response = want_response;
    logTeamEncrypted("TX", dummy, envelope, nullptr, nullptr, "encrypt-ok");
    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_TRACK_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_TRACK send fail wire_len=%u\n",
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

bool TeamService::sendChat(const team::proto::TeamChatMessage& msg,
                           chat::ChannelId channel, chat::NodeId dest,
                           bool want_ack, bool want_response)
{
    if (!keys_.valid)
    {
        last_send_error_ = SendError::KeysNotReady;
        TEAM_LOG("[TEAM] TX TEAM_CHAT keys not ready\n");
        return false;
    }

    team::proto::TeamChatMessage out_msg = msg;
    if (out_msg.header.from == 0)
    {
        out_msg.header.from = mesh_.getNodeId();
    }

    std::vector<uint8_t> plain;
    if (!team::proto::encodeTeamChatMessage(out_msg, plain))
    {
        last_send_error_ = SendError::EncodeFail;
        TEAM_LOG("[TEAM] TX TEAM_CHAT encode fail\n");
        return false;
    }

    team::proto::TeamEncrypted envelope;
    std::vector<uint8_t> wire;
    if (!encodeEncryptedPayload(plain, keys_.chat_key.data(), keys_.chat_key.size(),
                                &envelope, wire))
    {
        last_send_error_ = SendError::EncryptFail;
        TEAM_LOG("[TEAM] TX TEAM_CHAT encrypt fail plain_len=%u\n",
                 static_cast<unsigned>(plain.size()));
        return false;
    }

    std::string plain_hex = toHex(plain.data(), plain.size(), plain.size());
    TEAM_LOG("[TEAM] TX TEAM_CHAT plain_len=%u plain_hex=%s\n",
             static_cast<unsigned>(plain.size()),
             plain_hex.c_str());
    std::string wire_hex = toHex(wire.data(), wire.size(), wire.size());
    TEAM_LOG("[TEAM] TX TEAM_CHAT wire_len=%u wire_hex=%s\n",
             static_cast<unsigned>(wire.size()),
             wire_hex.c_str());
    chat::MeshIncomingData dummy;
    dummy.portnum = team::proto::TEAM_CHAT_APP;
    dummy.want_response = want_response;
    logTeamEncrypted("TX", dummy, envelope, nullptr, nullptr, "encrypt-ok");
    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_CHAT_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_CHAT send fail wire_len=%u\n",
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

bool TeamService::requestNodeInfo(chat::NodeId dest, bool want_response)
{
    return mesh_.requestNodeInfo(dest, want_response);
}

bool TeamService::startPkiVerification(chat::NodeId dest)
{
    return mesh_.startKeyVerification(dest);
}

bool TeamService::submitPkiNumber(chat::NodeId dest, uint64_t nonce, uint32_t number)
{
    return mesh_.submitKeyVerificationNumber(dest, nonce, number);
}

bool TeamService::decodeEncryptedPayload(const chat::MeshIncomingData& data,
                                         const uint8_t* key, size_t key_len,
                                         team::proto::TeamEncrypted* envelope,
                                         std::vector<uint8_t>& out_plain,
                                         bool emit_errors)
{
    if (!envelope)
    {
        return false;
    }
    if (!team::proto::decodeTeamEncrypted(data.payload.data(),
                                          data.payload.size(),
                                          envelope))
    {
        if (emit_errors)
        {
            std::string raw_hex = toHex(data.payload.data(), data.payload.size(), data.payload.size());
            TEAM_LOG("[TEAM] RX %s decode fail from=%08lX len=%u hex=%s\n",
                     teamPortName(data.portnum),
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned>(data.payload.size()),
                     raw_hex.c_str());
            emitError(data, TeamProtocolError::DecodeFail, nullptr);
        }
        return false;
    }
    if (envelope->version != team::proto::kTeamEnvelopeVersion)
    {
        if (emit_errors)
        {
            TEAM_LOG("[TEAM] RX %s bad version=%u from=%08lX\n",
                     teamPortName(data.portnum),
                     static_cast<unsigned>(envelope->version),
                     static_cast<unsigned long>(data.from));
            emitError(data, TeamProtocolError::UnknownVersion, envelope);
        }
        return false;
    }
    if (!keys_.valid ||
        envelope->team_id != keys_.team_id ||
        envelope->key_id != keys_.key_id)
    {
        if (emit_errors)
        {
            TEAM_LOG("[TEAM] RX %s key mismatch from=%08lX env_key_id=%lu\n",
                     teamPortName(data.portnum),
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned long>(envelope->key_id));
            emitError(data, TeamProtocolError::KeyMismatch, envelope);
        }
        return false;
    }

    std::vector<uint8_t> aad = buildAad(*envelope);
    if (!crypto_.aeadDecrypt(key, key_len,
                             envelope->nonce.data(), envelope->nonce.size(),
                             aad.data(), aad.size(),
                             envelope->ciphertext.data(), envelope->ciphertext.size(),
                             out_plain))
    {
        if (emit_errors)
        {
            TEAM_LOG("[TEAM] RX %s decrypt fail from=%08lX key_id=%lu\n",
                     teamPortName(data.portnum),
                     static_cast<unsigned long>(data.from),
                     static_cast<unsigned long>(envelope->key_id));
            emitError(data, TeamProtocolError::DecryptFail, envelope);
        }
        return false;
    }
    return true;
}

bool TeamService::encodeEncryptedPayload(const std::vector<uint8_t>& plain,
                                         const uint8_t* key, size_t key_len,
                                         team::proto::TeamEncrypted* envelope,
                                         std::vector<uint8_t>& out_wire)
{
    if (!envelope || !keys_.valid)
    {
        return false;
    }

    envelope->version = team::proto::kTeamEnvelopeVersion;
    envelope->aad_flags = 0;
    envelope->team_id = keys_.team_id;
    envelope->key_id = keys_.key_id;
    envelope->sender_id = mesh_.getNodeId();
    runtime_.fillRandomBytes(envelope->nonce.data(), envelope->nonce.size());

    std::vector<uint8_t> aad = buildAad(*envelope);
    if (!crypto_.aeadEncrypt(key, key_len,
                             envelope->nonce.data(), envelope->nonce.size(),
                             aad.data(), aad.size(),
                             plain.data(), plain.size(),
                             envelope->ciphertext))
    {
        return false;
    }

    return team::proto::encodeTeamEncrypted(*envelope, out_wire);
}

bool TeamService::validateSendCapabilities(chat::NodeId dest, bool want_ack)
{
    const chat::MeshCapabilities caps = mesh_.getCapabilities();
    if (dest != 0 && !caps.supports_unicast_appdata)
    {
        last_send_error_ = SendError::UnsupportedByProtocol;
        TEAM_LOG("[TEAM] TX unsupported: unicast app-data unavailable dest=%08lX\n",
                 static_cast<unsigned long>(dest));
        return false;
    }
    if (dest != 0 && want_ack && !caps.supports_appdata_ack)
    {
        last_send_error_ = SendError::UnsupportedByProtocol;
        TEAM_LOG("[TEAM] TX unsupported: app-data ack unavailable dest=%08lX\n",
                 static_cast<unsigned long>(dest));
        return false;
    }
    return true;
}

void TeamService::rememberTeamMember(chat::NodeId node_id)
{
    if (node_id == 0)
    {
        return;
    }

    if (std::find(team_member_ids_.begin(), team_member_ids_.end(), node_id) == team_member_ids_.end())
    {
        team_member_ids_.push_back(node_id);
    }
}

void TeamService::updateTeamMemberRoster(const team::proto::TeamStatus& status,
                                         chat::NodeId sender_id)
{
    if (!status.has_members)
    {
        rememberTeamMember(sender_id);
        return;
    }

    std::vector<chat::NodeId> updated;
    updated.reserve(status.members.size() + 2);

    if (status.leader_id != 0)
    {
        updated.push_back(status.leader_id);
    }

    for (uint32_t member_id : status.members)
    {
        if (member_id == 0)
        {
            continue;
        }
        if (std::find(updated.begin(), updated.end(), member_id) == updated.end())
        {
            updated.push_back(member_id);
        }
    }

    if (sender_id != 0 &&
        std::find(updated.begin(), updated.end(), sender_id) == updated.end())
    {
        updated.push_back(sender_id);
    }

    team_member_ids_ = std::move(updated);
}

bool TeamService::sendMeshAppData(uint32_t portnum,
                                  const uint8_t* payload,
                                  size_t len,
                                  chat::ChannelId channel,
                                  chat::NodeId dest,
                                  bool want_ack,
                                  bool want_response)
{
    if (!payload || len == 0)
    {
        last_send_error_ = SendError::MeshSendFail;
        return false;
    }

    auto send_one = [&](chat::NodeId target) -> bool
    {
        if (!validateSendCapabilities(target, want_ack))
        {
            return false;
        }
        if (!mesh_.sendAppData(channel, portnum, payload, len, target, want_ack, 0, want_response))
        {
            last_send_error_ = SendError::MeshSendFail;
            return false;
        }
        return true;
    };

    const chat::MeshCapabilities caps = mesh_.getCapabilities();
    // Team uses zero for a group. A wire broadcast sentinel must never
    // pass the direct-recipient check on a unicast-only backend.
    if (dest == UINT32_MAX)
    {
        last_send_error_ = SendError::UnsupportedByProtocol;
        return false;
    }
    if (dest != 0 || caps.supports_broadcast_appdata)
    {
        const bool ok = send_one(dest);
        if (ok)
        {
            last_send_error_ = SendError::None;
        }
        return ok;
    }

    const chat::NodeId self_id = mesh_.getNodeId();
    bool sent_any = false;
    for (chat::NodeId member_id : team_member_ids_)
    {
        if (member_id == 0 || member_id == UINT32_MAX || member_id == self_id)
        {
            continue;
        }
        if (!send_one(member_id))
        {
            return false;
        }
        sent_any = true;
    }

    if (sent_any)
    {
        last_send_error_ = SendError::None;
        return true;
    }

    last_send_error_ = SendError::UnsupportedByProtocol;
    return false;
}

bool TeamService::sendMgmtPlain(const team::proto::TeamMgmtType type,
                                const std::vector<uint8_t>& payload,
                                chat::ChannelId channel, chat::NodeId dest,
                                bool want_ack, bool want_response)
{
    std::vector<uint8_t> wire;
    if (!team::proto::encodeTeamMgmtMessage(type, payload, wire))
    {
        last_send_error_ = SendError::EncodeFail;
        TEAM_LOG("[TEAM] TX TEAM_MGMT encode fail type=%s payload_len=%u\n",
                 mgmtTypeName(type),
                 static_cast<unsigned>(payload.size()));
        return false;
    }
    std::string wire_hex = toHex(wire.data(), wire.size(), wire.size());
    TEAM_LOG("[TEAM] TX TEAM_MGMT plain type=%s ch=%u dest=%08lX wire_len=%u wire_hex=%s\n",
             mgmtTypeName(type),
             static_cast<unsigned>(channel),
             static_cast<unsigned long>(dest),
             static_cast<unsigned>(wire.size()),
             wire_hex.c_str());
    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_MGMT_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_MGMT send fail type=%s ch=%u dest=%08lX wire_len=%u\n",
                 mgmtTypeName(type),
                 static_cast<unsigned>(channel),
                 static_cast<unsigned long>(dest),
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

bool TeamService::sendMgmtEncrypted(const team::proto::TeamMgmtType type,
                                    const std::vector<uint8_t>& payload,
                                    chat::ChannelId channel, chat::NodeId dest,
                                    bool want_ack, bool want_response)
{
    if (!keys_.valid)
    {
        last_send_error_ = SendError::KeysNotReady;
        TEAM_LOG("[TEAM] TX TEAM_MGMT encrypt fail type=%s keys_not_ready\n",
                 mgmtTypeName(type));
        return false;
    }

    std::vector<uint8_t> mgmt_wire;
    if (!team::proto::encodeTeamMgmtMessage(type, payload, mgmt_wire))
    {
        last_send_error_ = SendError::EncodeFail;
        TEAM_LOG("[TEAM] TX TEAM_MGMT encode fail type=%s payload_len=%u\n",
                 mgmtTypeName(type),
                 static_cast<unsigned>(payload.size()));
        return false;
    }

    team::proto::TeamEncrypted envelope;
    std::vector<uint8_t> wire;
    if (!encodeEncryptedPayload(mgmt_wire, keys_.mgmt_key.data(), keys_.mgmt_key.size(),
                                &envelope, wire))
    {
        last_send_error_ = SendError::EncryptFail;
        TEAM_LOG("[TEAM] TX TEAM_MGMT encrypt fail type=%s payload_len=%u\n",
                 mgmtTypeName(type),
                 static_cast<unsigned>(payload.size()));
        return false;
    }

    chat::MeshIncomingData dummy;
    dummy.portnum = team::proto::TEAM_MGMT_APP;
    dummy.want_response = want_response;
    logTeamEncrypted("TX", dummy, envelope, &mgmt_wire, &wire, "encrypt-ok");

    if (!validateSendCapabilities(dest, want_ack))
    {
        return false;
    }
    if (!sendMeshAppData(team::proto::TEAM_MGMT_APP,
                         wire.data(), wire.size(), channel, dest, want_ack, want_response))
    {
        TEAM_LOG("[TEAM] TX TEAM_MGMT send fail type=%s ch=%u dest=%08lX wire_len=%u\n",
                 mgmtTypeName(type),
                 static_cast<unsigned>(channel),
                 static_cast<unsigned long>(dest),
                 static_cast<unsigned>(wire.size()));
        return false;
    }
    return true;
}

void TeamService::emitError(const chat::MeshIncomingData& data,
                            team::TeamProtocolError error,
                            const team::proto::TeamEncrypted* envelope)
{
    TeamErrorEvent event;
    event.ctx = makeContext(data, envelope, runtime_);
    event.error = error;
    event.portnum = data.portnum;
    TEAM_LOG("[TEAM] RX error port=%s from=%08lX err=%s team_id=%s key_id=%lu\n",
             teamPortName(data.portnum),
             static_cast<unsigned long>(data.from),
             teamErrorName(error),
             hexFromArray(event.ctx.team_id).c_str(),
             static_cast<unsigned long>(event.ctx.key_id));
    sink_.onTeamError(event);
}

} // namespace team
