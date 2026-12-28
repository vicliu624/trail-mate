#include "../support/chat_read_contract.h"
#include "platform/nrf52/arduino_common/chat/infra/store/internal_fs_store.h"
#include "platform/nrf52/arduino_common/internal_fs_utils.h"
#include <cassert>

namespace platform::nrf52::arduino_common::internal_fs
{
void removeIfExists(const char* path)
{
    InternalFS.remove(path);
}
bool openTempForReplace(const char* path, File* out, bool, const char*)
{
    removeIfExists(path);
    *out = File(InternalFS.files[path]);
    return true;
}
} // namespace platform::nrf52::arduino_common::internal_fs

int main()
{
    using Store = platform::nrf52::arduino_common::chat::infra::store::InternalFsStore;
    constexpr const char* path = "/chat_messages.bin";
    chat::ChatMessage message;
    message.from = message.peer = 999;
    message.text = "durable";
    message.msg_id = 42;
    message.protocol = chat::MeshProtocol::MeshCore;
    message.channel = static_cast<chat::ChannelId>(7);
    const auto key = chat::conversationIdForMessage(message);
    Store writer;
    assert(writer.isReady() && writer.appendIncomingDurably(message));
    const auto valid = InternalFS.files.at(path);
    Store reader;
    assert(reader.isReady() && reader.getUnread(key) == 1);
    assert(reader.loadRecent(key, 2).front().text == message.text);
    InternalFS.fail_replace = true;
    assert(!reader.tryClearConversation(key));
    const auto original = reader.loadRecent(key, 1).back().store_sequence;
    int remaining = -1;
    assert(original && !reader.markReadThrough(key, original, remaining));
    assert(remaining == -1 && reader.getUnread(key) == 1);
    ++message.msg_id;
    assert(!reader.appendIncomingDurably(message));
    assert(reader.getUnread(key) == 1 && reader.loadRecent(key, 3).size() == 1);
    assert(InternalFS.files.at(path) == valid);
    InternalFS.fail_replace = false;

    // v4 header is 12 bytes, followed by a 48-byte conversation record.
    // Unknown version, protocol, slot, and mismatched message owner all fail
    // closed without deleting the only copy of a future firmware's history.
    for (const size_t offset : {4U, 12U, 13U, 60U, 61U, 62U})
    {
        auto future = valid;
        if (offset == 62) future.pop_back();
        else future.at(offset) = 0xFF;
        InternalFS.files[path] = future;
        Store guarded;
        assert(!guarded.isReady());
        assert(!guarded.appendIncomingDurably(message));
        assert(!guarded.tryClearConversation(key));
        assert(!guarded.markReadThrough(key, original, remaining));
        guarded.clearAll();
        guarded.flush();
        assert(InternalFS.files.at(path) == future);
    }
    InternalFS.files[path] = valid;
    Store recovered;
    assert(recovered.isReady() && recovered.getUnread(key) == 1);
    const auto restored = recovered.loadRecent(key, 1);
    assert(restored.size() == 1 && recovered.markReadThrough(key, restored.front().store_sequence, remaining));
    assert(remaining == 0);
    Store after_read;
    assert(after_read.isReady() && after_read.getUnread(key) == 0);
    for (size_t i = 0; i < Store::kMaxMessagesTotal; ++i)
    {
        ++message.msg_id;
        assert(recovered.appendIncomingDurably(message));
    }
    assert(recovered.getUnread(key) == static_cast<int>(Store::kMaxMessagesTotal));
    assert(recovered.tryClearConversation(key));
    Store empty;
    assert(empty.isReady() && empty.loadRecent(key, 10).empty());
    checkReadContract(empty);
    Store reopened;
    const chat::ConversationId thread(chat::ChannelId::PRIMARY, 0, chat::MeshProtocol::Meshtastic);
    assert(reopened.getUnread(thread) == 1);
    const auto seen = reopened.loadRecent(thread, 1).front();
    auto later = seen;
    ++later.msg_id;
    assert(reopened.appendIncomingDurably(later));
    InternalFS.fail_replace = true;
    assert(!reopened.markReadThrough(thread, seen.store_sequence, remaining));
    InternalFS.fail_replace = false;
    Store retry;
    assert(retry.getUnread(thread) == 2);
    const auto page = retry.loadRecent(thread, 2);
    assert(page.size() == 2 && page.front().store_sequence != page.back().store_sequence);
    assert(retry.markReadThrough(thread, page.front().store_sequence, remaining) && remaining == 1);
    Store partial;
    assert(partial.getUnread(thread) == 1);
    assert(partial.markReadThrough(thread, partial.loadRecent(thread, 1).back().store_sequence, remaining) && !remaining);
    Store verified;
    assert(verified.getUnread(thread) == 0);
}
