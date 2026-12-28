#pragma once

#include "ui/team_actions/team_chat_command_port.h"
#include "ui_presentation/chat/chat_identity.h"
#include "ui_presentation/common/ui_action_result.h"

namespace team::ui
{
class ITeamUiSnapshotStore;
class ITeamUiChatLogStore;
struct TeamUiSnapshot;
} // namespace team::ui

namespace ui::team_actions
{

// Shared application-send owner. Adapters construct semantic payloads; this
// runtime owns keys, IDs, transport outcome and local-history outcome. It holds
// only borrowed ports, with no queue, payload cache or per-view ID sequence.
class TeamChatCommandRuntime
{
  public:
    TeamChatCommandRuntime(::team::ui::ITeamUiSnapshotStore& snapshots,
                           ::team::ui::ITeamUiChatLogStore& history,
                           ::ui::presentation_sources::ITeamChatCommandPort* port,
                           uint8_t channel = 2);

    ui::UiActionResult sendText(const char* text, size_t length,
                                uint32_t* message_id = nullptr, const ui::chat::ConversationId* expected_team = nullptr);
    ui::UiActionResult sendLocation(const ::team::proto::TeamChatLocation& location, const ui::chat::ConversationId* expected_team = nullptr);
    ui::UiActionResult sendCommand(const ::team::proto::TeamChatCommand& command, const ui::chat::ConversationId* expected_team = nullptr);
    ui::UiActionResult markReadThrough(const ui::chat::ConversationId& expected_team, uint64_t through);
    bool isCurrentTeam(const ui::chat::ConversationId& id) const;
    static uint32_t timestamp();

  private:
    bool prepare(::team::ui::TeamUiSnapshot& snapshot, const ui::chat::ConversationId* expected_team);
    ui::UiActionResult send(::team::proto::TeamChatMessage& message,
                            const ::team::TeamId& team_id,
                            uint32_t* message_id = nullptr);
    ::team::ui::ITeamUiSnapshotStore& snapshots_;
    ::team::ui::ITeamUiChatLogStore& history_;
    ::ui::presentation_sources::ITeamChatCommandPort* port_;
    uint8_t channel_;
};

static_assert(sizeof(TeamChatCommandRuntime) <= 4 * sizeof(void*),
              "Team send ownership must remain a small borrowed-port value");

} // namespace ui::team_actions
