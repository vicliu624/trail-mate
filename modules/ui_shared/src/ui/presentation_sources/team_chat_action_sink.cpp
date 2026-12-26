#include "ui/presentation_sources/team_chat_action_sink.h"

namespace ui::presentation_sources
{
namespace
{

bool isTeamConversation(ui::chat::ConversationId id)
{
    return id.isValid() && id.kind == ui::chat::ConversationKind::Team;
}

} // namespace

TeamChatActionSink::TeamChatActionSink(::team::ui::ITeamUiSnapshotStore& snapshot_store,
                                       ::team::ui::ITeamUiChatLogStore& chat_log_store,
                                       ITeamChatCommandPort* command_port,
                                       uint8_t team_channel_raw)
    : commands_(snapshot_store, chat_log_store, command_port, team_channel_raw)
{
}

ui::UiActionResult TeamChatActionSink::selectConversation(
    ui::chat::ConversationId id)
{
    if (!id.isValid())
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }
    if (!isTeamConversation(id))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    }
    return ui::UiActionResult::success();
}

ui::UiActionResult TeamChatActionSink::sendMessage(
    const ui::chat::SendMessageView& message)
{
    if (!isTeamConversation(message.conversation))
    {
        return message.conversation.isValid()
                   ? ui::UiActionResult::fail(ui::UiActionFailure::Unsupported)
                   : ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }
    return commands_.sendText(message.text, message.text_len);
}

ui::UiActionResult TeamChatActionSink::markRead(ui::chat::ConversationId id)
{
    if (!id.isValid())
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }
    if (!isTeamConversation(id))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    }

    return commands_.markRead();
}

} // namespace ui::presentation_sources
