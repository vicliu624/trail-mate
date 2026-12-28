/**
 * @file event_bus.h
 * @brief Event bus for inter-task communication
 */

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "sys/clock.h"
#include <cstring>
#include <vector>

#include "chat/delivery/chat_delivery_types.h"
#include "chat/domain/business_message.h"
#include "chat/domain/chat_types.h"
#include "chat/domain/contact_types.h"
#include "team/domain/team_events.h"

namespace sys
{

inline void copy_bounded_text(char* out, size_t out_len, const char* text)
{
    if (!out || out_len == 0)
    {
        return;
    }
    out[0] = '\0';
    if (!text)
    {
        return;
    }
    const size_t max_copy_len = out_len - 1U;
    const auto* terminator = static_cast<const char*>(std::memchr(text, '\0', max_copy_len));
    const size_t copy_len =
        terminator ? static_cast<size_t>(terminator - text) : max_copy_len;
    std::memcpy(out, text, copy_len);
    out[copy_len] = '\0';
}

/**
 * @brief Event types
 */
enum class EventType
{
    ChatNewMessage,               // New message received
    ChatSendResult,               // Message send result
    ChatUnreadChanged,            // Unread count changed
    ChatChannelSwitched,          // Channel switched
    NodeInfoUpdate,               // Node info updated (from mesh network)
    NodeProtocolUpdate,           // Node protocol update (from message)
    NodePositionUpdate,           // Node position updated (from mesh network)
    KeyVerificationNumberRequest, // PKI key verification number requested
    KeyVerificationNumberInform,  // PKI key verification number provided
    KeyVerificationFinal,         // PKI key verification final confirmation
    AppData,                      // Raw app payload (non-team)
    TeamKick,                     // Team kick received
    TeamTransferLeader,           // Team transfer leader received
    TeamKeyDist,                  // Team key distribution received
    TeamKeyRequest,               // Team key refresh requested
    TeamStatus,                   // Team status received
    TeamPosition,                 // Team position received
    TeamWaypoint,                 // Team waypoint received
    TeamTrack,                    // Team track received
    TeamChat,                     // Team chat received
    TeamPairing,                  // Team pairing state update
    TeamError,                    // Team protocol error
    InputEvent,                   // Input event (keyboard/rotary)
    SystemTick,                   // System tick (for periodic tasks)
    ReticulumPingResult           // Reticulum destination proof or timeout
};

/**
 * @brief Base event structure
 */
struct Event
{
    EventType type;
    uint32_t timestamp;

    Event(EventType t) : type(t), timestamp(sys::millis_now()) {}
    virtual ~Event() = default;
};

using ChatMessageContentKind = ::chat::MessageKind;

/**
 * @brief One incoming chat item, either text or a local attachment.
 *
 * The content kind occupies the padding that already followed `channel`, so
 * normal text notifications retain their event footprint.  Attachment media
 * is deliberately not copied into this transport event.
 */
struct ChatNewMessageEvent : public Event
{
    uint8_t channel;
    ChatMessageContentKind content_kind;
    uint8_t source_protocol = 0; // Zero is an unscoped invalidation, never a message lookup key.
    uint32_t msg_id;
    char text[64]; // Message text (truncated if needed)
    chat::RxMeta rx_meta;

    // A generic invalidation or attachment does not identify a text row.
    virtual bool matchesCommittedText(const chat::ChatMessage&) const { return false; }
    virtual bool committedConversation(chat::ConversationId&) const { return false; }

    ChatNewMessageEvent(uint8_t ch, uint32_t id, const char* msg_text = "",
                        const chat::RxMeta* meta = nullptr, uint8_t source = 0)
        : Event(EventType::ChatNewMessage),
          channel(ch),
          content_kind(ChatMessageContentKind::Text),
          source_protocol(source),
          msg_id(id)
    {
        if (msg_text)
        {
            strncpy(text, msg_text, sizeof(text) - 1);
            text[sizeof(text) - 1] = '\0';
        }
        else
        {
            text[0] = '\0';
        }
        if (meta)
        {
            rx_meta = *meta;
        }
    }
};

// Only a committed text event captures the history owner. The base notice
// and the voice variant keep their existing size and never copy a payload.
struct ChatCommittedTextEvent final : public ChatNewMessageEvent
{
    explicit ChatCommittedTextEvent(const chat::ChatMessage& message, const chat::RxMeta* meta)
        : ChatNewMessageEvent(static_cast<uint8_t>(message.channel), message.msg_id, message.text.c_str(),
                              meta, static_cast<uint8_t>(message.protocol)),
          from(message.from), peer(message.peer), message_timestamp(message.timestamp)
    {
        if (chat::hasReticulumDestinationIdentity(message.reticulum_identity))
            chat::copyReticulumDestinationHash(destination, message.reticulum_identity);
    }

    bool committedConversation(chat::ConversationId& id) const override
    {
        id = chat::ConversationId(static_cast<chat::ChannelId>(channel), peer,
                                  static_cast<chat::MeshProtocol>(source_protocol));
        if (id.protocol == chat::MeshProtocol::Reticulum && !chat::isAllZeroKeyBytes(destination, sizeof(destination)))
            id.reticulum_identity = chat::makeReticulumDestinationIdentity(destination);
        return true;
    }

    bool matchesCommittedText(const chat::ChatMessage& row) const override
    {
        if (!msg_id || !source_protocol || row.status != chat::MessageStatus::Incoming ||
            static_cast<uint8_t>(row.protocol) != source_protocol || static_cast<uint8_t>(row.channel) != channel ||
            row.msg_id != msg_id || row.from != from || row.peer != peer || row.timestamp != message_timestamp ||
            std::strncmp(text, row.text.c_str(), sizeof(text) - 1) != 0) return false;
        // A MeshCore hint alone cannot prove the full key of a direct
        // recipient. Reticulum uses all 16 destination bytes, including
        // when the low numeric projection is zero.
        if (row.protocol == chat::MeshProtocol::MeshCore && peer) return false;
        if (row.protocol == chat::MeshProtocol::Reticulum)
            return !chat::isAllZeroKeyBytes(destination, sizeof(destination)) &&
                   chat::hasReticulumDestinationIdentity(row.reticulum_identity) &&
                   chat::sameReticulumDestinationHash(row.reticulum_identity, destination);
        return from && from != UINT32_MAX;
    }

    uint32_t from;
    uint32_t peer;
    uint32_t message_timestamp;
    uint8_t destination[chat::kReticulumPeerHashSize]{};
};
static_assert(sizeof(ChatCommittedTextEvent) <= sizeof(ChatNewMessageEvent) + 32);

/**
 * @brief Incoming voice variant of the standard new-chat-item event.
 *
 * The VMP inbox retains the media and metadata; this short-lived event carries
 * only the attachment identifier used for diagnostics and future routing.
 * It deliberately shares EventType::ChatNewMessage so notifications and chat
 * refresh are a single incoming-message flow rather than a voice side path.
 */
struct ChatVoiceMessageEvent final : public ChatNewMessageEvent
{
    uint64_t local_id;

    ChatVoiceMessageEvent(uint8_t channel, uint64_t id, uint8_t source = 0)
        : ChatNewMessageEvent(channel, 0U, "Voice message", nullptr, source), local_id(id)
    {
        content_kind = ChatMessageContentKind::Voice;
    }
};

/**
 * @brief Chat send result event
 */
struct ChatSendResultEvent : public Event
{
    uint32_t msg_id;
    bool success;
    chat::MessageStatus status;
    chat::delivery::SendFailureKind failure =
        chat::delivery::SendFailureKind::None;
    bool has_protocol = false;
    chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;

    ChatSendResultEvent(uint32_t id,
                        chat::MessageStatus result_status,
                        chat::MeshProtocol source_protocol)
        : Event(EventType::ChatSendResult), msg_id(id),
          success(result_status != chat::MessageStatus::Failed),
          status(result_status),
          failure(result_status == chat::MessageStatus::Failed
                      ? chat::delivery::SendFailureKind::Unknown
                      : chat::delivery::SendFailureKind::None),
          has_protocol(true),
          protocol(source_protocol) {}

    ChatSendResultEvent(uint32_t id,
                        chat::MessageStatus result_status,
                        chat::MeshProtocol source_protocol,
                        chat::delivery::SendFailureKind failure_kind)
        : Event(EventType::ChatSendResult), msg_id(id),
          success(result_status != chat::MessageStatus::Failed),
          status(result_status),
          failure(result_status == chat::MessageStatus::Failed
                      ? failure_kind
                      : chat::delivery::SendFailureKind::None),
          has_protocol(true),
          protocol(source_protocol) {}
};

enum class ReticulumPingResult : uint8_t
{
    Delivered = 0,
    Timeout,
};

struct ReticulumPingResultEvent : public Event
{
    uint8_t destination_hash[chat::kReticulumPeerHashSize] = {};
    ReticulumPingResult result = ReticulumPingResult::Timeout;
    uint32_t elapsed_ms = 0;
    uint8_t hops = 0;

    ReticulumPingResultEvent(
        const uint8_t hash[chat::kReticulumPeerHashSize],
        ReticulumPingResult result_value,
        uint32_t elapsed_ms_value,
        uint8_t hops_value = 0)
        : Event(EventType::ReticulumPingResult),
          result(result_value),
          elapsed_ms(elapsed_ms_value),
          hops(hops_value)
    {
        if (hash)
        {
            std::memcpy(destination_hash,
                        hash,
                        sizeof(destination_hash));
        }
    }
};

/**
 * @brief Chat unread changed event
 */
struct ChatUnreadChangedEvent : public Event
{
    uint8_t channel;
    int unread_count;

    ChatUnreadChangedEvent(uint8_t ch, int count)
        : Event(EventType::ChatUnreadChanged), channel(ch), unread_count(count) {}
};

/**
 * @brief Node info update event
 */
struct NodeInfoUpdateEvent : public Event
{
    uint32_t node_id;
    char short_name[10];
    char long_name[32];
    float snr;
    float rssi;
    uint32_t timestamp; // Unix timestamp (seconds)
    uint8_t protocol;
    uint8_t role;
    uint8_t hops_away;
    uint8_t hw_model;
    uint8_t channel;
    bool has_macaddr;
    uint8_t macaddr[6];
    bool via_mqtt;
    bool is_ignored;
    bool has_public_key_state;
    bool has_public_key;
    bool has_key_manually_verified_state;
    bool key_manually_verified;
    chat::contacts::ReticulumPeerIdentity reticulum_identity;
    bool has_device_metrics;
    chat::contacts::NodeDeviceMetrics device_metrics;

    NodeInfoUpdateEvent(uint32_t id, const char* sname, const char* lname, float s, float rssi_val,
                        uint32_t ts, uint8_t proto, uint8_t r, uint8_t hops = 0xFF, uint8_t hw = 0,
                        uint8_t ch = 0xFF, bool has_mac = false, const uint8_t* mac = nullptr,
                        bool via_mqtt_value = false, bool is_ignored_value = false,
                        bool has_pubkey = false, bool key_verified = false,
                        bool has_metrics = false,
                        const chat::contacts::NodeDeviceMetrics* metrics = nullptr,
                        bool has_pubkey_state = false,
                        bool has_key_verified_state = false)
        : Event(EventType::NodeInfoUpdate), node_id(id), snr(s), rssi(rssi_val), timestamp(ts), protocol(proto),
          role(r), hops_away(hops), hw_model(hw), channel(ch), has_macaddr(has_mac), macaddr{},
          via_mqtt(via_mqtt_value), is_ignored(is_ignored_value), has_public_key_state(has_pubkey_state),
          has_public_key(has_pubkey), has_key_manually_verified_state(has_key_verified_state),
          key_manually_verified(key_verified), reticulum_identity{}, has_device_metrics(has_metrics), device_metrics{}
    {
        if (sname)
        {
            copy_bounded_text(short_name, sizeof(short_name), sname);
        }
        else
        {
            short_name[0] = '\0';
        }
        if (lname)
        {
            copy_bounded_text(long_name, sizeof(long_name), lname);
        }
        else
        {
            long_name[0] = '\0';
        }
        if (has_macaddr && mac)
        {
            memcpy(macaddr, mac, sizeof(macaddr));
        }
        if (has_device_metrics && metrics)
        {
            device_metrics = *metrics;
        }
    }
};

/**
 * @brief Node protocol update event
 */
struct NodeProtocolUpdateEvent : public Event
{
    uint32_t node_id;
    uint32_t timestamp; // Unix timestamp (seconds)
    uint8_t protocol;

    NodeProtocolUpdateEvent(uint32_t id, uint32_t ts, uint8_t proto)
        : Event(EventType::NodeProtocolUpdate), node_id(id), timestamp(ts), protocol(proto) {}
};

/**
 * @brief Node position update event
 */
struct NodePositionUpdateEvent : public Event
{
    uint32_t node_id;
    int32_t latitude_i;
    int32_t longitude_i;
    bool has_altitude;
    int32_t altitude;
    uint32_t timestamp; // Unix timestamp (seconds)
    uint32_t precision_bits;
    uint32_t pdop;
    uint32_t hdop;
    uint32_t vdop;
    uint32_t gps_accuracy_mm;
    chat::contacts::NodePositionOrigin origin;

    NodePositionUpdateEvent(uint32_t id,
                            int32_t lat_i,
                            int32_t lon_i,
                            bool has_alt,
                            int32_t alt_m,
                            uint32_t ts,
                            uint32_t prec_bits,
                            uint32_t p,
                            uint32_t h,
                            uint32_t v,
                            uint32_t gps_mm,
                            const chat::contacts::NodePositionOrigin& source)
        : Event(EventType::NodePositionUpdate),
          node_id(id),
          latitude_i(lat_i),
          longitude_i(lon_i),
          has_altitude(has_alt),
          altitude(alt_m),
          timestamp(ts),
          precision_bits(prec_bits),
          pdop(p),
          hdop(h),
          vdop(v),
          gps_accuracy_mm(gps_mm),
          origin(source)
    {
    }
};

/**
 * @brief Raw app payload event
 */
struct AppDataEvent : public Event
{
    uint32_t portnum;
    uint32_t from;
    uint32_t to;
    uint32_t packet_id;
    uint8_t channel;
    uint8_t channel_hash;
    bool want_response;
    std::vector<uint8_t> payload;
    chat::RxMeta rx_meta;

    AppDataEvent(uint32_t port,
                 uint32_t src,
                 uint32_t dst,
                 uint32_t pkt,
                 uint8_t ch,
                 uint8_t hash,
                 bool want,
                 const std::vector<uint8_t>& data,
                 const chat::RxMeta* meta = nullptr)
        : Event(EventType::AppData),
          portnum(port),
          from(src),
          to(dst),
          packet_id(pkt),
          channel(ch),
          channel_hash(hash),
          want_response(want),
          payload(data)
    {
        if (meta)
        {
            rx_meta = *meta;
        }
    }
};

/**
 * @brief Key verification number request event
 */
struct KeyVerificationNumberRequestEvent : public Event
{
    uint32_t node_id;
    uint64_t nonce;
    bool has_protocol = false;
    chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;

    KeyVerificationNumberRequestEvent(uint32_t id, uint64_t n)
        : Event(EventType::KeyVerificationNumberRequest), node_id(id), nonce(n) {}
};

/**
 * @brief Key verification number inform event
 */
struct KeyVerificationNumberInformEvent : public Event
{
    uint32_t node_id;
    uint64_t nonce;
    uint32_t security_number;
    bool has_protocol = false;
    chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;

    KeyVerificationNumberInformEvent(uint32_t id, uint64_t n, uint32_t number)
        : Event(EventType::KeyVerificationNumberInform), node_id(id), nonce(n), security_number(number) {}
};

/**
 * @brief Key verification final confirmation event
 */
struct KeyVerificationFinalEvent : public Event
{
    uint32_t node_id;
    uint64_t nonce;
    bool is_sender;
    char verification_code[12];
    bool runtime_failure = false;
    bool has_protocol = false;
    chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;

    KeyVerificationFinalEvent(uint32_t id, uint64_t n, bool sender, const char* code)
        : Event(EventType::KeyVerificationFinal), node_id(id), nonce(n), is_sender(sender)
    {
        if (code)
        {
            copy_bounded_text(verification_code, sizeof(verification_code), code);
        }
        else
        {
            verification_code[0] = '\0';
        }
    }
};

/**
 * @brief Team kick event
 */
struct TeamKickEvent : public Event
{
    team::TeamKickEvent data;

    explicit TeamKickEvent(const team::TeamKickEvent& evt)
        : Event(EventType::TeamKick), data(evt) {}
};

/**
 * @brief Team transfer leader event
 */
struct TeamTransferLeaderEvent : public Event
{
    team::TeamTransferLeaderEvent data;

    explicit TeamTransferLeaderEvent(const team::TeamTransferLeaderEvent& evt)
        : Event(EventType::TeamTransferLeader), data(evt) {}
};

/**
 * @brief Team key distribution event
 */
struct TeamKeyDistEvent : public Event
{
    team::TeamKeyDistEvent data;

    explicit TeamKeyDistEvent(const team::TeamKeyDistEvent& evt)
        : Event(EventType::TeamKeyDist), data(evt) {}
};

/**
 * @brief Team key request event
 */
struct TeamKeyRequestEvent : public Event
{
    team::TeamKeyRequestEvent data;

    explicit TeamKeyRequestEvent(const team::TeamKeyRequestEvent& evt)
        : Event(EventType::TeamKeyRequest), data(evt) {}
};

/**
 * @brief Team status event
 */
struct TeamStatusEvent : public Event
{
    team::TeamStatusEvent data;

    explicit TeamStatusEvent(const team::TeamStatusEvent& evt)
        : Event(EventType::TeamStatus), data(evt) {}
};

/**
 * @brief Team position event
 */
struct TeamPositionEvent : public Event
{
    team::TeamPositionEvent data;

    explicit TeamPositionEvent(const team::TeamPositionEvent& evt)
        : Event(EventType::TeamPosition), data(evt) {}
};

/**
 * @brief Team waypoint event
 */
struct TeamWaypointEvent : public Event
{
    team::TeamWaypointEvent data;

    explicit TeamWaypointEvent(const team::TeamWaypointEvent& evt)
        : Event(EventType::TeamWaypoint), data(evt) {}
};

/**
 * @brief Team track event
 */
struct TeamTrackEvent : public Event
{
    team::TeamTrackEvent data;

    explicit TeamTrackEvent(const team::TeamTrackEvent& evt)
        : Event(EventType::TeamTrack), data(evt) {}
};

/**
 * @brief Team chat event
 */
struct TeamChatEvent : public Event
{
    team::TeamChatEvent data;

    explicit TeamChatEvent(const team::TeamChatEvent& evt)
        : Event(EventType::TeamChat), data(evt) {}
};

/**
 * @brief Team pairing event
 */
struct TeamPairingEvent : public Event
{
    team::TeamPairingEvent data;

    explicit TeamPairingEvent(const team::TeamPairingEvent& evt)
        : Event(EventType::TeamPairing), data(evt) {}
};

/**
 * @brief Team error event
 */
struct TeamErrorEvent : public Event
{
    team::TeamErrorEvent data;

    explicit TeamErrorEvent(const team::TeamErrorEvent& evt)
        : Event(EventType::TeamError), data(evt) {}
};

/**
 * @brief Input event
 */
struct InputEvent
{
    enum InputType
    {
        KeyPress,
        KeyRelease,
        RotaryTurn,
        RotaryPress,
        RotaryLongPress
    };

    InputType input_type;
    uint32_t value; // Key code or rotary delta
    uint32_t timestamp;

    InputEvent(InputType it, uint32_t v)
        : input_type(it), value(v), timestamp(sys::millis_now()) {}
};

/**
 * @brief Event bus for inter-task communication
 */
class EventBus
{
  public:
    /**
     * @brief Initialize event bus
     * @param queue_size Maximum queue size
     * @return true if successful
     */
    static bool init(size_t queue_size = 32)
    {
        if (instance_.queue_ != nullptr)
        {
            return true; // Already initialized
        }
        instance_.queue_ = xQueueCreate(queue_size, sizeof(Event*));
        return instance_.queue_ != nullptr;
    }

    /**
     * @brief Publish an event
     * @param event Event to publish (will be copied)
     * @param timeout_ms Timeout in milliseconds
     * @return true if successful
     */
    static bool publish(Event* event, uint32_t timeout_ms = portMAX_DELAY)
    {
        if (instance_.queue_ == nullptr)
        {
            delete event;
            return false;
        }

        BaseType_t result = xQueueSend(instance_.queue_, &event,
                                       pdMS_TO_TICKS(timeout_ms));
        if (result != pdPASS)
        {
            delete event;
            return false;
        }
        return true;
    }

    /**
     * @brief Subscribe to events (receive next event)
     * @param event_out Pointer to receive event pointer
     * @param timeout_ms Timeout in milliseconds
     * @return true if event received
     */
    static bool subscribe(Event** event_out, uint32_t timeout_ms = portMAX_DELAY)
    {
        if (instance_.queue_ == nullptr)
        {
            return false;
        }
        return xQueueReceive(instance_.queue_, event_out,
                             pdMS_TO_TICKS(timeout_ms)) == pdPASS;
    }

    /**
     * @brief Get number of pending events
     */
    static size_t pendingCount()
    {
        if (instance_.queue_ == nullptr)
        {
            return 0;
        }
        return uxQueueMessagesWaiting(instance_.queue_);
    }

    /**
     * @brief Clear all pending events
     */
    static void clear()
    {
        if (instance_.queue_ == nullptr)
        {
            return;
        }
        Event* event;
        while (xQueueReceive(instance_.queue_, &event, 0) == pdPASS)
        {
            delete event;
        }
    }

  private:
    QueueHandle_t queue_;
    static EventBus instance_; // Declaration only

    EventBus() : queue_(nullptr) {}
    ~EventBus()
    {
        if (queue_ != nullptr)
        {
            clear();
            vQueueDelete(queue_);
        }
    }
};

} // namespace sys
