#pragma once

#include "chat/domain/chat_types.h"

namespace chat::read
{
// A presentation owns this small value, never an iterator into a store.
// Observe rows in rendering order from oldest to newest. Pending outbound
// rows do not advance the incoming boundary.
struct VisibleIncoming
{
    ConversationId conversation{};
    uint64_t sequence = 0;

    void observe(const ChatMessage& row)
    {
        if (row.status != MessageStatus::Incoming) return;
        conversation = conversationIdForMessage(row);
        sequence = row.store_sequence;
    }
};

template <typename Service>
bool acknowledgeVisible(Service& service, const ConversationId& active,
                        const VisibleIncoming& visible, bool latest_page)
{
    if (!latest_page || !visible.sequence) return true;
    return active == visible.conversation && service.markConversationReadThrough(active, visible.sequence);
}

template <typename Service>
bool acknowledgeVisible(Service& service, const ConversationId& active,
                        const ChatMessage* newest_incoming, bool latest_page)
{
    if (!latest_page || !newest_incoming) return true;
    VisibleIncoming visible;
    visible.observe(*newest_incoming);
    return visible.sequence && acknowledgeVisible(service, active, visible, true);
}
} // namespace chat::read
