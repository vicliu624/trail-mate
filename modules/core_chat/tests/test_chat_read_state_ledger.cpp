#include "../../../tests/support/chat_read_contract.h"
#include "chat/infra/store/ram_store.h"
#include "chat/read/chat_read_state_ledger.h"

#include <cassert>

namespace
{

chat::ConversationId conversation(chat::MeshProtocol protocol,
                                  chat::ChannelId channel,
                                  chat::NodeId peer)
{
    return chat::ConversationId(channel, peer, protocol);
}

chat::ChatMessage incoming(chat::MessageId id,
                           const chat::ConversationId& conv)
{
    chat::ChatMessage message;
    message.protocol = conv.protocol;
    message.channel = conv.channel;
    message.from = conv.peer == 0 ? 0x11223344 : conv.peer;
    message.peer = conv.peer;
    message.msg_id = id;
    message.timestamp = 1000 + id;
    message.text = "read";
    message.status = chat::MessageStatus::Incoming;
    return message;
}

class FailingUnreadStore final : public chat::RamStore
{
  public:
    bool markReadThrough(const chat::ConversationId&, uint64_t, int&) override { return false; }
};

} // namespace

int main()
{
    const chat::ConversationId mt_direct =
        conversation(chat::MeshProtocol::Meshtastic,
                     chat::ChannelId::PRIMARY,
                     0xAABBCCDD);

    chat::ChatModel model;
    chat::RamStore store;
    model.onIncoming(incoming(1, mt_direct));
    store.append(incoming(1, mt_direct));
    assert(model.getUnread(mt_direct) == 1);
    assert(store.getUnread(mt_direct) == 1);

    chat::read::ChatReadStateLedger ledger(model, store);
    assert(ledger.markReadThrough(mt_direct, store.loadRecent(mt_direct, 1).back().store_sequence, true));
    assert(model.getUnread(mt_direct) == 0);
    assert(store.getUnread(mt_direct) == 0);
    auto a = incoming(2, mt_direct);
    model.onIncoming(a);
    store.append(a);
    auto visible = store.loadRecent(mt_direct, 1).back();
    auto b = incoming(3, mt_direct);
    model.onIncoming(b);
    store.append(b);
    assert(ledger.markReadThrough(mt_direct, visible.store_sequence, true));
    assert(model.getUnread(mt_direct) == 1 && store.getUnread(mt_direct) == 1);

    chat::ChatModel failing_model;
    FailingUnreadStore failing_store;
    failing_model.onIncoming(incoming(2, mt_direct));
    failing_store.append(incoming(2, mt_direct));
    chat::read::ChatReadStateLedger failing_ledger(failing_model,
                                                   failing_store);
    assert(!failing_ledger.markReadThrough(mt_direct, 0, true));
    assert(!failing_ledger.markReadThrough(mt_direct, failing_store.loadRecent(mt_direct, 1).back().store_sequence, true));
    assert(failing_model.getUnread(mt_direct) == 1);
    assert(failing_store.getUnread(mt_direct) == 1);

    const chat::ConversationId reticulum_broadcast =
        conversation(chat::MeshProtocol::Reticulum,
                     chat::ChannelId::PRIMARY,
                     0);
    chat::RamStore protocol_store;
    chat::ChatModel protocol_model;
    protocol_store.append(incoming(7, reticulum_broadcast));
    protocol_model.onIncoming(incoming(7, reticulum_broadcast));
    chat::read::ChatReadStateLedger protocol_ledger(protocol_model,
                                                    protocol_store);
    assert(protocol_ledger.unread(reticulum_broadcast) == 1);
    const auto cutoff = protocol_store.loadRecent(reticulum_broadcast, 1).back().store_sequence;
    assert(protocol_ledger.markReadThrough(reticulum_broadcast, cutoff, true));
    assert(protocol_ledger.unread(reticulum_broadcast) == 0);

    chat::RamStore fresh;
    checkReadContract(fresh);
    fresh.clearAll();
    for (size_t i = 0; i < chat::RamStore::MAX_MESSAGES_TOTAL; ++i)
        fresh.append(incoming(40 + i, mt_direct));
    const auto tail = fresh.loadRecent(mt_direct, 2);
    int remaining = 0;
    assert(fresh.markReadThrough(mt_direct, tail.front().store_sequence, remaining) && remaining == 1);
    fresh.append(incoming(96, mt_direct));
    assert(fresh.getUnread(mt_direct) == 2);

    // The stored-only catalog selects one rank without cloning all message
    // previews. Equal timestamps have stable order, including both extremes.
    chat::RamStore catalog;
    constexpr uint32_t stamps[] = {4, 4, 0, UINT32_MAX, 1, UINT32_MAX, 3, 2};
    constexpr unsigned order[] = {3, 5, 0, 1, 6, 7, 4, 2};
    for (unsigned i = 0; i < 8; ++i)
    {
        auto row = incoming(i + 1, mt_direct);
        row.from = row.peer = 100 + i;
        row.timestamp = stamps[i];
        catalog.append(row);
    }
    auto other = incoming(1, mt_direct);
    other.protocol = chat::MeshProtocol::MeshCore;
    other.from = other.peer = 103;
    catalog.append(other);
    chat::read::StoredConversation summary;
    size_t count = 0;
    for (size_t i = 0; i < 8; ++i)
    {
        assert(catalog.readStoredConversation(mt_direct.protocol, i, summary, count));
        assert(count == 8 && summary.id.peer == 100 + order[i] && summary.last_timestamp == stamps[order[i]]);
        const auto row = catalog.loadPageFromLatest(summary.id, 0, 1, nullptr);
        assert(row.size() == 1 && summary.message_count == 1 && summary.unread == 1);
        assert(summary.latest_sequence == row.front().store_sequence && catalog.getUnread(summary.id) == 1);
    }
    assert(catalog.readStoredConversation(mt_direct.protocol, SIZE_MAX, summary, count));
    assert(count == 8 && !summary.latest_sequence);
    assert(catalog.readStoredConversation(other.protocol, 0, summary, count));
    assert(count == 1 && summary.id == chat::conversationIdForMessage(other));
    const auto original = summary.latest_sequence;
    ++other.msg_id;
    catalog.append(other);
    assert(catalog.readStoredConversation(other.protocol, 0, summary, count));
    assert(summary.message_count == 2 && summary.latest_sequence != original && summary.unread == 2);
    assert(catalog.loadPageFromLatest(summary.id, 1, 1, nullptr).front().store_sequence == original);
    assert(catalog.getUnread(summary.id) == 2);
    return 0;
}
