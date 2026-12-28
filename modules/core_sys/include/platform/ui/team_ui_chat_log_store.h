/**
 * @file team_ui_chat_log_store.h
 * @brief Narrow Team chat log persistence contract.
 */

#pragma once

#include "team/domain/chat_receipt.h"
#include "team/domain/team_types.h"
#include "team/protocol/team_chat.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace team
{
namespace ui
{

struct TeamChatLogEntry
{
    bool incoming = false;
    uint32_t ts = 0;
    uint32_t peer_id = 0;
    team::proto::TeamChatType type = team::proto::TeamChatType::Text;
    std::vector<uint8_t> payload;
    // Opaque row identity scoped to this Team and history provider. Zero is
    // never a read receipt. Radio IDs and wall clocks can both repeat.
    uint64_t local_id = 0;
};

enum class TeamHistoryStatus : uint8_t
{
    Ok,
    Unsupported,
    Unauthorized,
    InvalidField,
    Conflict,
    Busy,
    StorageUnavailable,
    LimitExceeded,
    StaleIdentity,
};

class ITeamUiChatLogStore
{
  public:
    virtual ~ITeamUiChatLogStore() = default;
    // Optional read-only export of the active journal. The caller owns the
    // output and echoes total and the opaque media token on each continuation.
    virtual bool supportsHistoryChunks() const { return false; }
    virtual TeamHistoryStatus readHistoryChunk(const TeamId&, uint32_t, uint32_t, uint32_t&, uint32_t&,
                                               uint8_t*, size_t, size_t& count) const
    {
        count = 0;
        return TeamHistoryStatus::Unsupported;
    }
    virtual TeamChatWrite recordIncoming(const TeamId&, uint32_t, uint32_t, team::proto::TeamChatType,
                                         const std::vector<uint8_t>&, const TeamChatSource&, uint32_t)
    {
        return {};
    }
    virtual uint32_t latestReceived(const TeamId&) { return 0; }

    virtual bool appendText(const TeamId& team_id,
                            uint32_t peer_id,
                            bool incoming,
                            uint32_t ts,
                            const std::string& text) = 0;
    virtual bool appendStructured(const TeamId& team_id,
                                  uint32_t peer_id,
                                  bool incoming,
                                  uint32_t ts,
                                  team::proto::TeamChatType type,
                                  const std::vector<uint8_t>& payload) = 0;
    virtual bool loadRecent(const TeamId& team_id,
                            std::size_t max_count,
                            std::vector<TeamChatLogEntry>& out) = 0;
    // Offset is measured from the newest row. Rows within the page retain
    // display order. A legacy provider can expose just its latest window.
    virtual bool loadPage(const TeamId& team_id, std::size_t offset, std::size_t limit,
                          std::vector<TeamChatLogEntry>& out, std::size_t& total)
    {
        out.clear();
        total = 0;
        if (offset || !limit || !loadRecent(team_id, limit, out)) return false;
        total = out.size();
        return true;
    }
    // Only an existing inbound row may advance the read point. A missing,
    // rotated or foreign row must fail without clearing unread state.
    virtual bool countIncomingAfter(const TeamId&, uint64_t, uint32_t&) { return false; }
};

ITeamUiChatLogStore& team_ui_chat_log_store();

} // namespace ui
} // namespace team
