/**
 * @file team_ui_snapshot_store.h
 * @brief Narrow Team UI snapshot persistence contract.
 */

#pragma once

#include "platform/ui/team_ui_types.h"
#include "team/domain/team_types.h"
#include "team/protocol/team_mgmt.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace team
{
namespace ui
{

inline uint32_t retainedTeamUnread(bool had_team, const TeamId& previous,
                                   bool has_team, const TeamId& next, uint32_t unread)
{
    return had_team && has_team && previous == next ? unread : 0;
}

struct TeamUiSnapshot
{
    bool in_team = false;
    bool pending_join = false;
    uint32_t pending_join_started_s = 0;
    bool kicked_out = false;
    bool self_is_leader = false;
    uint32_t last_event_seq = 0;
    uint32_t team_chat_unread = 0;
    uint32_t team_chat_received = 0;

    TeamId team_id{};
    bool has_team_id = false;

    std::string team_name;
    uint32_t security_round = 0;
    uint32_t last_update_s = 0;
    std::array<uint8_t, team::proto::kTeamChannelPskSize> team_psk{};
    bool has_team_psk = false;

    std::vector<TeamMemberUi> members;
};

// Non-secret projection of the membership already accepted by the Team
// owner. Reading this never loads keys, members, history or unread state.
struct TeamChatAccess
{
    TeamId team_id{};
    uint32_t security_round = 0;
};

inline bool projectTeamChatAccess(const TeamUiSnapshot& state, TeamChatAccess& out)
{
    out = {};
    if (!state.in_team || !state.has_team_id || !state.has_team_psk || state.pending_join ||
        state.kicked_out || !state.security_round || state.team_id == TeamId{}) return false;
    out = {state.team_id, state.security_round};
    return true;
}

class ITeamUiSnapshotStore
{
  public:
    virtual ~ITeamUiSnapshotStore() = default;
    virtual bool chatAccess(TeamChatAccess& out) const
    {
        out = {};
        return false;
    }
    virtual bool load(TeamUiSnapshot& out) = 0;
    virtual void save(const TeamUiSnapshot& in) = 0;
    // The platform stores override this with their actual publication result.
    // Legacy memory-backed stores confirm through an independent read.
    virtual bool trySave(const TeamUiSnapshot& in)
    {
        save(in);
        TeamUiSnapshot check;
        return load(check) && check.has_team_id == in.has_team_id &&
               check.team_id == in.team_id && check.team_chat_received == in.team_chat_received &&
               check.team_chat_unread == in.team_chat_unread;
    }
    bool commitChatRead(const TeamUiSnapshot& expected, uint32_t remaining)
    {
        // Recheck the live owner after the history lookup. Never write the
        // caller's older membership, keys or counters back into the snapshot.
        TeamUiSnapshot current;
        if (!expected.has_team_id || !load(current) || !current.in_team || !current.has_team_id ||
            current.pending_join || current.kicked_out || current.team_id != expected.team_id ||
            current.team_chat_unread != expected.team_chat_unread ||
            current.team_chat_received != expected.team_chat_received) return false;
        if (remaining >= current.team_chat_unread) return true;
        current.team_chat_unread = remaining;
        if (!trySave(current)) return false;
        last_read_team_ = current.team_id;
        last_read_remaining_ = remaining;
        last_read_received_ = current.team_chat_received;
        ++read_generation_;
        return true;
    }
    uint32_t readGeneration() const { return read_generation_; }
    uint32_t lastReadReceived() const { return last_read_received_; }
    bool readSince(const TeamId& team, uint32_t generation, uint32_t& remaining) const
    {
        if (generation == read_generation_ || team != last_read_team_) return false;
        remaining = last_read_remaining_;
        return true;
    }
    virtual void clear() = 0;

  private:
    TeamId last_read_team_{};
    uint32_t last_read_remaining_ = 0;
    uint32_t last_read_received_ = 0;
    uint32_t read_generation_ = 0;
};

// Simple in-memory fallback store used when no platform persistence store is installed.
class TeamUiSnapshotMemoryStore : public ITeamUiSnapshotStore
{
  public:
    bool chatAccess(TeamChatAccess& out) const override
    {
        out = {};
        return has_snapshot_ && projectTeamChatAccess(snapshot_, out);
    }
    bool load(TeamUiSnapshot& out) override;
    void save(const TeamUiSnapshot& in) override;
    void clear() override;

  private:
    static bool has_snapshot_;
    static TeamUiSnapshot snapshot_;
};

ITeamUiSnapshotStore& team_ui_snapshot_store();
void team_ui_set_snapshot_store(ITeamUiSnapshotStore* store);

} // namespace ui
} // namespace team
