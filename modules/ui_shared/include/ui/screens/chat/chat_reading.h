#pragma once

#include "ui/chat_ui_runtime.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"

namespace chat::ui
{
// Suppress an alert only when the current timeline can actually display
// this arrival. Having a recipient selected in a draft is insufficient.
inline bool readingTimeline(const ::ui::chat::ConversationId& target,
                            const ::ui::chat::ChatWorkspaceSnapshot& page,
                            ChatUiState state, bool loaded, bool foreground, bool covered)
{
    return target.isValid() && state == ChatUiState::Conversation && loaded && foreground && !covered &&
           page.header.valid && page.selected_conversation == target && !page.message_offset && !page.has_newer_messages;
}
} // namespace chat::ui
