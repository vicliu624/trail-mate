#pragma once

#include "chat/domain/chat_types.h"
#include "ui/theme/layout.h"

namespace chat::ui::compose
{
inline ::ui::skin::Layout editor_layout(const ConversationId& conversation)
{
    using ::ui::skin::Route;
    const bool team = conversation.channel == ChannelId::TEAM && conversation.peer == 0;
    return ::ui::skin::layout(team ? Route::TeamCompose : Route::ChatCompose);
}
} // namespace chat::ui::compose
