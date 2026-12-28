#pragma once

#include "identity.h"

namespace communication::business
{
// One semantic expression per message. A transfer may express several
// correlated messages; it does not supply their read or storage policy.
enum class MessageKind : uint8_t
{
    Text,
    Voice,
    SharedLocation,
    Waypoint,
    Command,
    PositionReport,
    IdentityAnnouncement,
    Telemetry,
    Acknowledgement,
    PositionRequest,
    Weather,
    Unsupported
};

enum class Disposition : uint8_t
{
    Conversation,
    Observation,
    Request,
    Evidence,
    Unsupported
};

constexpr Disposition disposition(MessageKind kind)
{
    switch (kind)
    {
    case MessageKind::Text:
    case MessageKind::Voice:
    case MessageKind::SharedLocation:
    case MessageKind::Waypoint:
    case MessageKind::Command:
        return Disposition::Conversation;
    case MessageKind::PositionReport:
    case MessageKind::IdentityAnnouncement:
    case MessageKind::Telemetry:
    case MessageKind::Weather:
        return Disposition::Observation;
    case MessageKind::Acknowledgement:
        return Disposition::Evidence;
    case MessageKind::PositionRequest:
        return Disposition::Request;
    default:
        return Disposition::Unsupported;
    }
}

enum class MessageDeliveryState : uint8_t
{
    Draft,
    Queued,
    Sending,
    Sent,
    Delivered,
    Failed,
    Received,
    Unknown,
    RadioAccepted,
    WaitingAprsAck,
    AprsAcked,
    Paused,
    Canceled,
    OutcomeUnknown,
};

enum class MessageIngressTransport : uint8_t
{
    Unknown,
    LoRa,
    Mqtt,
    WiFi,
    AprsRf,
};

enum class MessageFailureKind : uint8_t
{
    None,
    PeerKeyMissing,
    ChannelKeyMissing,
    LocalIdentityMissing,
    RadioSendFailed,
    AckTimeout,
    UnsupportedProtocol,
    Rejected,
    Unknown,
};

// A conversation, an observation and a delivery receipt have independent
// lifetimes. Only conversation content can advance its unread ledger.
constexpr bool isConversationContent(MessageKind kind)
{
    return disposition(kind) == Disposition::Conversation;
}

// Binding supplied by providers implementing the existing voice port.
// Only a provider may translate a channel into an explicit broadcast.
struct VoiceTarget
{
    uint32_t target_id = 0;
    uint8_t presentation_protocol = 0;
    uint8_t presentation_channel = 0;
};

enum class MessageOrigin : uint8_t
{
    LocalDraft,
    LocalPending,
    LocalStored,
    RemoteStored,
    SystemGenerated,
};

struct MessageRef
{
    MessageOrigin origin = MessageOrigin::SystemGenerated;

    uint64_t local_id = 0;
    uint32_t protocol_id = 0;
    uint32_t nonce_or_seq = 0;
    uint8_t protocol = 0;
    MessageKind kind = MessageKind::Text;

    bool isValid() const
    {
        return local_id != 0 || protocol_id != 0 || nonce_or_seq != 0;
    }
};

// This is the common record key across timeline content. The payload stays
// with its owner. Scope, direction and originator qualify native identifiers.
// Never correlate an attachment or a receipt by a bare packet number.
struct Message
{
    MessageRef ref{};
    ConversationId conversation{};
    bool outgoing = false;
    bool source_unverified = false;
    uint32_t sender_node_id = 0;

    bool sameRecord(const Message& other) const
    {
        if (conversation != other.conversation || !conversation.isValid() ||
            outgoing != other.outgoing || sender_node_id != other.sender_node_id ||
            ref.kind != other.ref.kind || ref.protocol != other.ref.protocol)
            return false;
        if (ref.local_id || other.ref.local_id) return ref.local_id && ref.local_id == other.ref.local_id;
        return ref.isValid() && ref.protocol_id == other.ref.protocol_id && ref.nonce_or_seq == other.ref.nonce_or_seq;
    }
};
} // namespace communication::business
