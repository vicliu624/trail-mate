#pragma once

#include "platform/ui/team_ui_snapshot_store.h"

namespace ui::presentation_sources
{
inline bool canReadTeamChat(const ::team::ui::TeamUiSnapshot& snapshot)
{
    return snapshot.in_team && snapshot.has_team_id && !snapshot.pending_join && !snapshot.kicked_out;
}
} // namespace ui::presentation_sources
