#pragma once

#include "ui_presentation/chat/chat_workspace_snapshot.h"

namespace ui::mono::screens::screen_240x320::detail
{
inline bool step_history(const ::ui::chat::ChatWorkspaceSnapshot& page, bool older, uint16_t& offset)
{
    constexpr auto step = ::ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
    if (!page.header.valid || page.message_offset != offset) return false;
    if (older)
    {
        if (!page.has_older_messages || offset > UINT16_MAX - step) return false;
        offset = static_cast<uint16_t>(offset + step);
    }
    else
    {
        if (!page.has_newer_messages || !offset) return false;
        offset = offset < step ? 0 : static_cast<uint16_t>(offset - step);
    }
    return true;
}

// The same view serves Team and direct conversations. Only the renderer
// knows whether both the tail and the incoming text survived clipping.
template <class Model>
bool confirm_history(const ::ui::chat::ChatWorkspaceSnapshot& page, Model& model, bool tail_visible,
                     bool incoming_visible, uint64_t& confirmed)
{
    if (!tail_visible || !incoming_visible || page.message_offset || page.has_newer_messages ||
        !page.header.valid || page.message_count > page.kMaxMessages)
        return false;
    for (size_t i = page.message_count; i; --i)
    {
        const auto& row = page.messages[i - 1];
        if (row.outgoing) continue;
        const auto sequence = row.ref.local_id;
        if (!sequence || confirmed == sequence || !model.markVisibleRead(page).ok) return false;
        confirmed = sequence;
        return true;
    }
    return false;
}
} // namespace ui::mono::screens::screen_240x320::detail
