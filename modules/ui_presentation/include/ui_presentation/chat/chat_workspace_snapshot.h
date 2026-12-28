#pragma once

#include "ui_presentation/chat/chat_identity.h"
#include "ui_presentation/chat/chat_message_ref.h"
#include "ui_presentation/common/fixed_text.h"
#include "ui_presentation/common/snapshot_header.h"

#include <stddef.h>
#include <stdint.h>

namespace ui::chat
{

struct ConversationRow
{
    ConversationId id;

    ui::FixedText<32> title;
    ui::FixedText<64> subtitle;

    uint16_t unread_count = 0;
    uint32_t last_timestamp = 0;
    bool selected = false;
    bool muted = false;

    ConversationKind kind = ConversationKind::None;
    ChatProtocolKind protocol = ChatProtocolKind::None;

    MessageDeliveryState last_delivery = MessageDeliveryState::Unknown;
};

struct MessageRow : ::communication::business::Message
{
    MessageDeliveryState delivery = MessageDeliveryState::Unknown;
    MessageFailureKind failure = MessageFailureKind::None;
    MessageIngressTransport ingress_transport = MessageIngressTransport::Unknown;
    bool local_storage_volatile = false;
    bool sender_explicit = false;
    bool receiver_acknowledgment = false;
    bool retry_allowed = false;

    ui::FixedText<160> text;
    ui::FixedText<24> time_label;
    ui::FixedText<32> sender_label;

    // Optional decorations for a structured bubble. The body is always
    // text and ref.kind is the only semantic content discriminator.
    ui::FixedText<32> content_title;
    ui::FixedText<32> content_badge;
};

struct ConversationLocationParticipant
{
    uint32_t node_id = 0;
#if defined(TRAIL_MATE_LINUX_APRS)
    AprsIdentity::Station aprs_station{};
#endif
    ui::FixedText<32> label;
    double lat = 0.0;
    double lon = 0.0;
    uint32_t timestamp = 0;
    bool valid = false;
    bool self = false;
    bool symbol_only = false;
};

struct ChatWorkspaceSnapshot
{
    ui::SnapshotHeader header;

    static constexpr size_t kMaxLocationParticipants = 16;
    static constexpr size_t kMaxMessages = 10;

    ConversationRow conversations[16]{};
    size_t conversation_count = 0;

    MessageRow messages[kMaxMessages]{};
    size_t message_count = 0;
    uint16_t message_offset = 0;
    uint16_t message_total_count = 0;
    bool has_older_messages = false;
    bool has_newer_messages = false;

    ConversationLocationParticipant location_participants[kMaxLocationParticipants]{};
    size_t location_participant_count = 0;
    bool location_participants_truncated = false;

    ConversationId selected_conversation;

    bool can_send = false;
    bool composer_enabled = false;

    ui::FixedText<64> composer_placeholder;
    ui::FixedText<64> workspace_title;
};

struct SendMessageView
{
    ConversationId conversation;
    const char* text = nullptr;
    size_t text_len = 0;
};

inline void resetConversationRow(ConversationRow& row)
{
    row.id = ConversationId{};
    row.title.clear();
    row.subtitle.clear();
    row.unread_count = 0;
    row.last_timestamp = 0;
    row.selected = false;
    row.muted = false;
    row.kind = ConversationKind::None;
    row.protocol = ChatProtocolKind::None;
    row.last_delivery = MessageDeliveryState::Unknown;
}

inline void resetMessageRow(MessageRow& row)
{
    row.ref = MessageRef{};
    row.conversation = ConversationId{};
    row.outgoing = false;
    row.source_unverified = false;
    row.delivery = MessageDeliveryState::Unknown;
    row.failure = MessageFailureKind::None;
    row.ingress_transport = MessageIngressTransport::Unknown;
    row.sender_node_id = 0;
    row.local_storage_volatile = false;
    row.sender_explicit = false;
    row.receiver_acknowledgment = false;
    row.retry_allowed = false;
    row.text.clear();
    row.time_label.clear();
    row.sender_label.clear();
    row.content_title.clear();
    row.content_badge.clear();
}

inline void resetConversationLocationParticipant(
    ConversationLocationParticipant& participant)
{
    participant.node_id = 0;
#if defined(TRAIL_MATE_LINUX_APRS)
    participant.aprs_station = {};
#endif
    participant.label.clear();
    participant.lat = 0.0;
    participant.lon = 0.0;
    participant.timestamp = 0;
    participant.valid = false;
    participant.self = false;
    participant.symbol_only = false;
}

inline void resetChatWorkspaceSnapshot(ChatWorkspaceSnapshot& out)
{
    out.header = ui::SnapshotHeader{};

    for (size_t i = 0; i < 16; ++i)
    {
        resetConversationRow(out.conversations[i]);
    }
    out.conversation_count = 0;

    for (size_t i = 0; i < ChatWorkspaceSnapshot::kMaxMessages; ++i)
    {
        resetMessageRow(out.messages[i]);
    }
    out.message_count = 0;
    out.message_offset = 0;
    out.message_total_count = 0;
    out.has_older_messages = false;
    out.has_newer_messages = false;

    for (size_t i = 0; i < ChatWorkspaceSnapshot::kMaxLocationParticipants; ++i)
    {
        resetConversationLocationParticipant(out.location_participants[i]);
    }
    out.location_participant_count = 0;
    out.location_participants_truncated = false;

    out.selected_conversation = ConversationId{};
    out.can_send = false;
    out.composer_enabled = false;
    out.composer_placeholder.clear();
    out.workspace_title.clear();
}

} // namespace ui::chat
