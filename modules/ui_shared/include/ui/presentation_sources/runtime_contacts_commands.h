#pragma once

#include "app/app_facade_access.h"
#include "chat/usecase/peer_discovery.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "team/usecase/team_controller.h"
#include "ui/presentation_sources/contacts_group_commands.h"
#include "ui/presentation_sources/team_access.h"
#include "ui/presentation_sources/team_position_command.h"

namespace ui::presentation_sources
{
inline ::chat::peer_discovery::DiscoveryCapabilities discoveryCapabilities()
{
    const auto& config = app::configFacade().readConfig();
    return ::chat::peer_discovery::capabilities(
        config.mesh_protocol, config, app::messagingFacade().getMeshAdapter());
}

inline ::chat::MeshActionResult submitDiscovery(::chat::MeshProtocol expected,
                                                ::chat::peer_discovery::DiscoveryIntent intent)
{
    return ::chat::peer_discovery::submit(expected, app::configFacade().readConfig(),
                                          app::messagingFacade().getMeshAdapter(), intent);
}

[[gnu::always_inline]] inline PositionSendResult shareTeamPosition(const ::team::TeamId& id, uint32_t (*timestamp)())
{
    auto* controller = app::teamFacade().getTeamController();
    const auto* mesh = app::messagingFacade().getMeshAdapter();
    ::team::ui::TeamUiSnapshot snapshot;
    if (!controller || !mesh || !::team::ui::team_ui_snapshot_store().load(snapshot))
        return PositionSendResult::Unavailable;
    const ::team::position::ReportAccess access{
        snapshot.team_id, snapshot.security_round,
        canReadTeamChat(snapshot) && snapshot.has_team_psk && mesh->getCapabilities().supports_unicast_appdata};
    const auto fix = platform::ui::gps::get_data();
    return ::team::position::shareMemberPosition(
        id, access, fix, timestamp(),
        [controller](const ::team::TeamId& selected, uint32_t round, const auto& payload)
        { return controller->onPositionForTeam(selected, round, payload, ::chat::ChannelId::PRIMARY); },
        [](const ::team::TeamId& selected, const auto& pos)
        { return ::team::ui::team_ui_posring_append(selected, 0, pos.lat_e7, pos.lon_e7, pos.alt_m, pos.speed_dmps, pos.ts); });
}

[[gnu::always_inline]] inline GroupCommandResult saveContactGroup(
    const ::chat::ReticulumPeerIdentity& identity, const char* name, const char* key,
    const ::chat::ReticulumPeerIdentity& original)
{
    return saveContactGroup(app::configFacade(), identity, name, key, &original);
}

[[gnu::always_inline]] inline GroupCommandResult removeContactGroup(const ::chat::ReticulumPeerIdentity& identity)
{
    return removeContactGroup(app::configFacade(), identity);
}
} // namespace ui::presentation_sources
