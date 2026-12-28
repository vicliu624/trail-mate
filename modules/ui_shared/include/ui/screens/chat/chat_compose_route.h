#pragma once

#include "chat/domain/chat_types.h"
#include "ui/theme/layout.h"
#include "ui_presentation/chat/chat_identity.h"

namespace chat::ui::compose
{
struct EditorContext
{
    ::ui::chat::ConversationKind kind;
    NodeId peer; // Only for the legacy preview title.
};

inline ::ui::chat::ConversationKind editor_kind(const ConversationId& preview, ::ui::chat::ConversationKind kind)
{
    using ::ui::chat::ConversationKind;
    // Live workspaces supply their own kind. Older preview hosts have
    // only the layout marker and do not bind a messaging service.
    if (kind != ConversationKind::None) return kind;
    return preview.channel == ChannelId::TEAM && !preview.peer ? ConversationKind::Team : ConversationKind::Channel;
}

inline ::ui::skin::Layout editor_layout(const EditorContext& editor)
{
    using ::ui::skin::Route;
    return ::ui::skin::layout(editor.kind == ::ui::chat::ConversationKind::Team ? Route::TeamCompose : Route::ChatCompose);
}
} // namespace chat::ui::compose
