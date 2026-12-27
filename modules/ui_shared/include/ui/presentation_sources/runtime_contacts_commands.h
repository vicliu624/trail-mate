#pragma once

#include "app/app_facade_access.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "team/usecase/team_controller.h"
#include "ui/presentation_sources/contacts_group_commands.h"
#include "ui/presentation_sources/team_position_command.h"

namespace ui::presentation_sources
{
[[gnu::always_inline]] inline PositionSendResult shareTeamPosition(const ::team::TeamId& id, uint32_t (*timestamp)())
{
    auto* controller = app::teamFacade().getTeamController();
    if (!controller) return PositionSendResult::Rejected;
    const auto fix = platform::ui::gps::get_data();
    if (!fix.valid) return PositionSendResult::NoFix;
    return sendTeamPosition(
        fix, timestamp(),
        [controller](auto& payload)
        { return controller->onPosition(payload, ::chat::ChannelId::PRIMARY); },
        [&id](const auto& pos)
        { ::team::ui::team_ui_posring_append(id, 0, pos.lat_e7, pos.lon_e7, pos.alt_m, pos.speed_dmps, pos.ts); });
}

[[gnu::always_inline]] inline GroupCommandResult saveContactGroup(
    const ::chat::ReticulumPeerIdentity& identity, const char* name, const char* key)
{
    return saveContactGroup(app::configFacade(), identity, name, key);
}

[[gnu::always_inline]] inline GroupCommandResult removeContactGroup(const ::chat::ReticulumPeerIdentity& identity)
{
    return removeContactGroup(app::configFacade(), identity);
}
} // namespace ui::presentation_sources
