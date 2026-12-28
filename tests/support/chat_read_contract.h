#pragma once

#include "chat/ports/i_chat_store.h"
#include <cassert>

// Identical clocks and text, a different sender and an intervening outgoing
// row defeat implementations based on timestamps, message count or body.
inline void checkReadContract(chat::IChatStore& store)
{
    using namespace chat;
    ChatMessage row;
    row.protocol = MeshProtocol::Meshtastic;
    row.from = 201;
    row.msg_id = 501;
    row.timestamp = 1800;
    row.text = "same";
    const auto thread = conversationIdForMessage(row);
    assert(store.appendIncomingDurably(row));
    auto page = store.loadRecent(thread, 1);
    assert(page.size() == 1 && page.front().store_sequence);
    const auto first = page.front().store_sequence;
    row.msg_id = 502;
    row.status = MessageStatus::Sent;
    row.from = 0;
    assert(store.appendDurably(row));
    row.status = MessageStatus::Incoming;
    row.from = 202;
    row.msg_id = 503;
    assert(store.appendIncomingDurably(row));
    const auto other = ConversationId(ChannelId::SECONDARY, 0, row.protocol);
    row.channel = ChannelId::SECONDARY;
    row.msg_id = 504;
    assert(store.appendIncomingDurably(row));
    assert(store.getUnread(thread) == 2 && store.getUnread(other) == 1);
    int remaining = -1;
    page = store.loadRecent(thread, 8);
    assert(page.size() == 3 && first == page.front().store_sequence);
    assert(!store.markReadThrough(thread, 0, remaining));
    assert(!store.markReadThrough(other, first, remaining));
    assert(!store.markReadThrough(thread, page[1].store_sequence, remaining));
    assert(store.getUnread(thread) == 2 && store.getUnread(other) == 1);
    assert(store.markReadThrough(thread, first, remaining) && remaining == 1);
    assert(store.markReadThrough(thread, first, remaining) && remaining == 1);
    assert(store.getUnread(thread) == 1);
    assert(store.markReadThrough(thread, page.back().store_sequence, remaining) && remaining == 0);
    // Even after a later receipt succeeded an outgoing row cannot serve
    // as an inbound boundary, including an idempotent late request.
    assert(!store.markReadThrough(thread, page[1].store_sequence, remaining));
    assert(store.markReadThrough(thread, first, remaining) && remaining == 0);
    assert(store.getUnread(thread) == 0 && store.getUnread(other) == 1);
    assert(store.tryClearConversation(thread));
    row.channel = ChannelId::PRIMARY;
    row.msg_id = 505;
    assert(store.appendIncomingDurably(row));
    assert(!store.markReadThrough(thread, first, remaining));
    assert(store.getUnread(thread) == 1);
}
