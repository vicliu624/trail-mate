#pragma once

#include "platform/ui/team_ui_store_runtime.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui_presentation/position/position_policy.h"

namespace ui::presentation_sources
{
inline bool visibleTeamMemberPosition(const ::team::ui::TeamUiSnapshot& snapshot, const ::team::ui::TeamPosSample& sample)
{
    // Member 0 denotes our own stored transmission. It cannot serve as a
    // new local measurement or as the location of another member.
    ::communication::business::Peer member;
    if (!teamMemberPeer(snapshot, sample.member_id, member) || !member.capabilities.details) return false;
    return position::evaluate(position::Basis::Report, position::Purpose::Participant,
                              sample.lat_e7 / 1e7, sample.lon_e7 / 1e7, true) == position::Decision::Available;
}
} // namespace ui::presentation_sources
