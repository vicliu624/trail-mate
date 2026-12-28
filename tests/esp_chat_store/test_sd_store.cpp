#include "../support/chat_read_contract.h"
#include "platform/esp/arduino_common/chat/infra/store/sd_store.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>

namespace fs = std::filesystem;
namespace team_store_test
{
extern bool fail_update_open;
extern bool fail_flush;
} // namespace team_store_test
namespace platform::esp::arduino_common::storage
{
// Extend the shared file double with directory traversal on the test volume.
static fs::path mounted(const char* path)
{
    return fs::path(std::getenv("TRAIL_MATE_TEST_SD_ROOT")) / fs::path(path).relative_path();
}
bool sd_is_directory(const char* path) { return fs::is_directory(mounted(path)); }
bool sd_rmdir(const char* path) { return fs::remove(mounted(path)); }
class SdRuntimeDir::Impl
{
  public:
    fs::directory_iterator cursor;
};
SdRuntimeDir::SdRuntimeDir() : impl_(new Impl) {}
SdRuntimeDir::~SdRuntimeDir() { delete impl_; }
bool SdRuntimeDir::open(const char* path)
{
    if (!sd_is_directory(path)) return false;
    impl_->cursor = fs::directory_iterator(mounted(path));
    return true;
}
void SdRuntimeDir::close() { impl_->cursor = {}; }
bool SdRuntimeDir::read_next(char* name, std::size_t length, bool* directory)
{
    if (impl_->cursor == fs::directory_iterator{}) return false;
    const auto& item = *impl_->cursor;
    *directory = item.is_directory();
    std::snprintf(name, length, "%s", item.path().filename().c_str());
    ++impl_->cursor;
    return true;
}
} // namespace platform::esp::arduino_common::storage

void hydrate(chat::SdStore& store)
{
    namespace storage = platform::esp::common::storage;
    constexpr auto operation = storage::StorageOperation::Hydrate;
    auto result = store.beginMaintenance(operation, 1);
    for (unsigned step = 0; result.inProgress() && step < 4096; ++step)
        result = store.stepMaintenance(operation, 1, {1});
    assert(result.completed() && store.isReady());
}

int main()
{
    const auto root = fs::temp_directory_path() / ("tm-sd-chat-" + std::to_string(getpid()));
    assert(fs::create_directories(root));
    setenv("TRAIL_MATE_TEST_SD_ROOT", root.c_str(), 1);
    chat::ChatMessage msg;
    msg.from = msg.peer = 23;
    msg.msg_id = 77;
    msg.text = "main";
    const auto mt = chat::conversationIdForMessage(msg);
    auto rt = msg;
    rt.protocol = chat::MeshProtocol::Reticulum;
    rt.reticulum_identity.valid = true;
    std::memset(rt.reticulum_identity.destination_hash, 0x33, chat::kReticulumPeerHashSize);
    std::memset(rt.reticulum_identity.identity_hash, 0x44, chat::kReticulumPeerHashSize);
    const auto primary = chat::conversationIdForMessage(rt);
    rt.channel = chat::ChannelId::SECONDARY;
    const auto secondary = chat::conversationIdForMessage(rt);
    const auto old = root / "data/v2/rt/chat/conversations/d_33333333333333333333333333333333";
    const auto scoped = fs::path(old.string() + "_c01");
    {
        chat::SdStore store;
        hydrate(store);
        assert(store.appendIncomingDurably(msg));
        msg.protocol = static_cast<chat::MeshProtocol>(5);
        assert(!store.appendIncomingDurably(msg));
        assert(!store.tryClearConversation(chat::conversationIdForMessage(msg)));
        assert(store.loadRecent(mt, 2).size() == 1);
        msg.protocol = chat::MeshProtocol::MeshCore;
        msg.channel = static_cast<chat::ChannelId>(7);
        assert(store.appendIncomingDurably(msg));
        assert(!store.getMessage(msg.msg_id, nullptr));
        assert(store.appendIncomingDurably(rt));
    }
    fs::rename(scoped, old); // Emulate a previous writer with an unscoped secondary slot.
    {
        chat::SdStore store;
        hydrate(store);
        assert(store.loadRecent(secondary, 2).size() == 1);
        assert(store.loadRecent(chat::conversationIdForMessage(msg), 2).size() == 1);
        rt.channel = chat::ChannelId::PRIMARY;
        rt.text = "primary";
        rt.timestamp = 99;
        assert(store.appendIncomingDurably(rt));
        chat::read::StoredConversation row;
        size_t total = 0;
        assert(store.readStoredConversation(rt.protocol, 0, row, total));
        assert(total == 2 && row.id == primary && row.last_timestamp == 99 && row.unread == 1);
        assert(store.readStoredConversation(rt.protocol, 1, row, total));
        assert(total == 2 && row.id == secondary && row.message_count == 1);
        assert(row.latest_sequence == store.loadRecent(secondary, 1).front().store_sequence);
        assert(store.readStoredConversation(msg.protocol, 0, row, total));
        assert(total == 1 && row.id == chat::conversationIdForMessage(msg));
        assert(row.id.channel == static_cast<chat::ChannelId>(7) && row.unread == 1);
        const auto original = row.latest_sequence;
        ++msg.msg_id;
        assert(store.appendIncomingDurably(msg));
        assert(store.readStoredConversation(msg.protocol, 0, row, total));
        assert(row.last_timestamp == msg.timestamp && row.latest_sequence != original && row.unread == 2);
        assert(store.loadPageFromLatest(row.id, 1, 1, nullptr).front().store_sequence == original);
        assert(store.getUnread(row.id) == 2);
        assert(store.tryClearConversation(primary));
        assert(store.readStoredConversation(rt.protocol, 0, row, total));
        assert(total == 1 && row.id == secondary && row.unread == 1);
        assert(store.readStoredConversation(rt.protocol, 1, row, total) && !row.latest_sequence);
        assert(store.loadRecent(primary, 2).empty());
        assert(store.loadRecent(secondary, 2).size() == 1);
        assert(store.loadRecent(mt, 2).size() == 1);
    }
    {
        chat::SdStore store;
        hydrate(store);
        checkReadContract(store);
    }
    {
        chat::SdStore store;
        hydrate(store);
        const chat::ConversationId thread(chat::ChannelId::PRIMARY, 0, chat::MeshProtocol::Meshtastic);
        assert(store.getUnread(thread) == 1);
        const auto seen = store.loadRecent(thread, 1).front();
        int remaining = -1;
        auto later = seen;
        ++later.msg_id;
        assert(store.appendIncomingDurably(later));
        team_store_test::fail_update_open = true;
        assert(!store.markReadThrough(thread, seen.store_sequence, remaining));
        team_store_test::fail_update_open = false;
        assert(store.getUnread(thread) == 2);
    }
    const chat::ConversationId thread(chat::ChannelId::PRIMARY, 0, chat::MeshProtocol::Meshtastic);
    {
        chat::SdStore store;
        hydrate(store);
        assert(store.getUnread(thread) == 2);
        const auto page = store.loadRecent(thread, 2);
        assert(page.size() == 2 && page.front().store_sequence != page.back().store_sequence);
        int remaining = -1;
        // A failed flush can still leave an intact read slot when closing
        // the file. Do not trust that slot's older catalog on retry.
        team_store_test::fail_flush = true;
        assert(!store.markReadThrough(thread, page.front().store_sequence, remaining));
        team_store_test::fail_flush = false;
        assert(store.getUnread(thread) == 2);
    }
    {
        chat::SdStore store;
        hydrate(store);
        const auto page = store.loadRecent(thread, 2);
        assert(page.size() == 2);
        int remaining = -1;
        assert(store.markReadThrough(thread, page.front().store_sequence, remaining) && remaining == 1);
    }
    const auto catalog = root / "data/v2/mt/chat/catalog.delta";
    uintmax_t catalog_before_read = 0;
    {
        chat::SdStore store;
        hydrate(store);
        assert(store.getUnread(thread) == 1);
        const auto page = store.loadRecent(thread, 2);
        int remaining = -1;
        assert(store.markReadThrough(thread, page.front().store_sequence, remaining) && remaining == 1);
        catalog_before_read = fs::file_size(catalog);
        assert(store.markReadThrough(thread, page.back().store_sequence, remaining) && remaining == 0);
    }
    // Simulate power loss after read.delta became durable but before the
    // corresponding catalog slot landed. Keep the entire message journal.
    assert(fs::file_size(catalog) > catalog_before_read);
    fs::resize_file(catalog, catalog_before_read);
    {
        chat::SdStore store;
        hydrate(store);
        assert(store.getUnread(thread) == 0);
        assert(store.getUnread({chat::ChannelId::SECONDARY, 0, chat::MeshProtocol::Meshtastic}) == 1);
    }
    fs::remove_all(root);
}
