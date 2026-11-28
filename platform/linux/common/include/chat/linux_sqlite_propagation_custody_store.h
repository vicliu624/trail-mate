#pragma once

#include "chat/ports/i_propagation_custody_store.h"
struct sqlite3;

namespace trailmate::linux_app
{
// Separate caller-selected custody database; never changes the chat/config DB.
// Paths and parent directories are prepared by composition, not by this class.
class LinuxSqlitePropagationCustodyStore final : public chat::IPropagationCustodyStore
{
  public:
    LinuxSqlitePropagationCustodyStore(const char* path, chat::PropagationCustodyLimits limits, uint32_t page_limit = 0)
        : path_(path), limits_(limits), page_limit_(page_limit) {}
    ~LinuxSqlitePropagationCustodyStore() override;
    LinuxSqlitePropagationCustodyStore(const LinuxSqlitePropagationCustodyStore&) = delete;
    LinuxSqlitePropagationCustodyStore& operator=(const LinuxSqlitePropagationCustodyStore&) = delete;
    chat::PropagationCustodyResult recover() override;
    chat::PropagationCustodyResult putCommitted(const chat::PropagationCustodyRecord&, const uint8_t*) override;
    chat::PropagationCustodyResult list(const uint8_t destination[16], uint32_t& cursor,
                                        chat::PropagationCustodyRecord*, size_t capacity, size_t& count) override;
    chat::PropagationCustodyResult read(const chat::PropagationCustodyKey&, uint32_t offset,
                                        uint8_t*, size_t capacity, size_t& count, chat::PropagationCustodyRecord&) override;
    chat::PropagationCustodyResult eraseAuthorized(const chat::PropagationCustodyKey&) override;
    // Database page budget; rollback-journal disk overhead is additional.
    uint64_t databaseByteLimit() const { return uint64_t(pageLimit()) * 4096; }

  private:
    chat::PropagationCustodyResult endTransaction(bool commit, chat::PropagationCustodyResult success);
    uint32_t pageLimit() const { return page_limit_ ? page_limit_ : uint32_t(64 + 3 * limits_.entries + (limits_.total_bytes + 4095) / 4096); }
    const char* path_;
    chat::PropagationCustodyLimits limits_;
    uint32_t page_limit_ = 0;
    sqlite3* db_ = nullptr;
    bool ready_ = false;
};
} // namespace trailmate::linux_app
