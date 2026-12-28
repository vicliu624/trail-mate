#pragma once

#include "platform/ui/team_ui_chat_log_store.h"
#include <filesystem>

struct sqlite3;

namespace platform::linux_runtime
{
// Profile-owned Team history, separate from the ordinary chat/settings DB.
// Calls are serialized by the UI owner; payloads are borrowed only for a call.
class TeamChatLogStore final : public team::ui::ITeamUiChatLogStore
{
  public:
    struct Limits
    {
        uint32_t entries_per_team = 128;
        uint32_t teams = 32;
        uint32_t payload_bytes = 4096;
        uint32_t database_pages = 8192;
    };
    explicit TeamChatLogStore(std::filesystem::path path);
    TeamChatLogStore(std::filesystem::path path, Limits limits);
    ~TeamChatLogStore() override;
    TeamChatLogStore(const TeamChatLogStore&) = delete;
    TeamChatLogStore& operator=(const TeamChatLogStore&) = delete;
    uint32_t latestReceived(const team::TeamId&) override;
    team::TeamChatWrite recordIncoming(const team::TeamId&, uint32_t peer, uint32_t ts,
                                       team::proto::TeamChatType, const std::vector<uint8_t>& payload,
                                       const team::TeamChatSource&, uint32_t accounted) override;
    bool appendText(const team::TeamId&, uint32_t peer, bool incoming, uint32_t ts,
                    const std::string& text) override;
    bool appendStructured(const team::TeamId&, uint32_t peer, bool incoming, uint32_t ts,
                          team::proto::TeamChatType, const std::vector<uint8_t>& payload) override;
    bool loadRecent(const team::TeamId&, size_t count, std::vector<team::ui::TeamChatLogEntry>& out) override;
    bool loadPage(const team::TeamId&, size_t offset, size_t limit,
                  std::vector<team::ui::TeamChatLogEntry>& out, size_t& total) override;
    bool countIncomingAfter(const team::TeamId&, uint64_t through, uint32_t& remaining) override;

  private:
    bool persist(const team::TeamId&, uint32_t peer, bool incoming, uint32_t ts,
                 team::proto::TeamChatType type, const std::vector<uint8_t>& payload,
                 const team::TeamChatSource& source, team::TeamChatWrite* receipt);
    bool open();
    bool fail();
    std::filesystem::path path_;
    Limits limits_;
    sqlite3* database_ = nullptr;
    bool ready_ = false;
};
} // namespace platform::linux_runtime

namespace team::ui
{
// Linux composition lends the provider for its lifetime. Null restores the
// demo/test memory store; a failing persistent provider never falls back to RAM.
void team_ui_set_chat_log_store(ITeamUiChatLogStore* store);
} // namespace team::ui
