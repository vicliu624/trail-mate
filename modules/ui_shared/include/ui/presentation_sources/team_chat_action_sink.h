#pragma once

#include "ui/team_actions/team_chat_command_runtime.h"
#include "ui_presentation/chat/chat_action_sink.h"

#include <stddef.h>
#include <stdint.h>

namespace team
{
namespace ui
{
class ITeamUiChatLogStore;
class ITeamUiSnapshotStore;
} // namespace ui
} // namespace team

namespace ui::presentation_sources
{

// TeamChatActionSink is the Phase 5.6-f command adapter for team chat.
//
// Pattern:
//   Command Sink / Bounded Presentation Context.
//
// It handles ConversationKind::Team actions only. It must not send Team
// through runtime chat sinks or core chat direct/channel send paths.
class TeamChatActionSink final : public ui::chat::IChatActionSink
{
  public:
    TeamChatActionSink(::team::ui::ITeamUiSnapshotStore& snapshot_store,
                       ::team::ui::ITeamUiChatLogStore& chat_log_store,
                       ITeamChatCommandPort* command_port,
                       uint8_t team_channel_raw = 2);

    ui::UiActionResult selectConversation(ui::chat::ConversationId id) override;
    ui::UiActionResult sendMessage(const ui::chat::SendMessageView& message) override;
    ui::UiActionResult markReadThrough(ui::chat::ConversationId id, const ui::chat::MessageRef& last,
                                       uint64_t& ticket) override;

  private:
    ::ui::team_actions::TeamChatCommandRuntime commands_;
};

} // namespace ui::presentation_sources
