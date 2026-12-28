#include "ui/team_actions/team_action_runtime_sink.h"

#include "team/usecase/position_share.h"

#include <cstring>

namespace ui::team_actions
{
namespace
{

team::proto::TeamCommandType toProtoCommand(TeamCommandKind kind)
{
    switch (kind)
    {
    case TeamCommandKind::RallyPoint:
        return team::proto::TeamCommandType::RallyTo;
    case TeamCommandKind::MoveTo:
        return team::proto::TeamCommandType::MoveTo;
    case TeamCommandKind::Hold:
        return team::proto::TeamCommandType::Hold;
    case TeamCommandKind::Custom:
    case TeamCommandKind::Unknown:
        break;
    }
    return team::proto::TeamCommandType::RallyTo;
}

} // namespace

TeamActionRuntimeSink::TeamActionRuntimeSink(
    ::team::ui::ITeamUiSnapshotStore& snapshot_store,
    ::team::ui::ITeamUiChatLogStore& chat_log_store,
    ::ui::presentation_sources::ITeamChatCommandPort* command_port,
    ITeamLocationSource* location_source,
    uint8_t team_channel_raw)
    : commands_(snapshot_store, chat_log_store, command_port, team_channel_raw),
      location_source_(location_source)
{
}

ui::UiActionResult TeamActionRuntimeSink::sendTeamAction(
    const TeamActionRequest& request)
{
    switch (request.kind)
    {
    case TeamActionKind::Text:
        return commands_.sendText(request.text, request.text ? std::strlen(request.text) : 0, nullptr, request.expected_team);
    case TeamActionKind::LocationShare:
    case TeamActionKind::LocationMarker:
        return sendLocationShare(request);
    case TeamActionKind::Command:
        return sendCommand(request);
    }
    return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
}

ui::UiActionResult TeamActionRuntimeSink::sendLocationShare(
    const TeamActionRequest& request)
{
    const bool marker = request.kind == TeamActionKind::LocationMarker;
    const auto& pin = request.location;
    const auto& share = request.location_share;
    if (marker && !team::proto::team_location_marker_icon_is_valid(pin.marker_icon))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);

    team::position::Location location = marker
                                            ? team::position::Location{pin.lat, pin.lon, pin.has_altitude, pin.altitude_m, pin.accuracy_m, pin.timestamp}
                                            : team::position::Location{share.lat, share.lon, share.has_altitude, share.altitude_m, 0, share.timestamp};
    if (marker ? pin.use_current_location : share.use_current_location)
    {
        TeamLocationSnapshot fix;
        if (!location_source_ || !location_source_->currentTeamLocation(fix) || !fix.valid)
            return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        location.latitude = fix.lat;
        location.longitude = fix.lon;
        location.has_altitude = fix.has_altitude;
        location.altitude_m = fix.altitude_m;
        if (marker && location.accuracy_m <= 0) location.accuracy_m = fix.accuracy_m;
        if (!location.timestamp) location.timestamp = fix.timestamp;
    }
    if (!location.timestamp) location.timestamp = TeamChatCommandRuntime::timestamp();
    team::proto::TeamChatLocation payload;
    if (!team::position::prepareChatLocation(location, marker ? pin.marker_icon : 0,
                                             marker ? pin.label : share.label, payload))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    return commands_.sendLocation(payload, request.expected_team);
}

ui::UiActionResult TeamActionRuntimeSink::sendCommand(
    const TeamActionRequest& request)
{
    const auto& command = request.command;
    if (command.kind == TeamCommandKind::Unknown)
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }
    if (command.kind == TeamCommandKind::Custom)
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    }
    team::proto::TeamChatCommand cmd;
    if (!team::position::designatedCoordinates(command.lat, command.lon, cmd.lat_e7, cmd.lon_e7))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    cmd.cmd_type = toProtoCommand(command.kind);
    cmd.radius_m = command.radius_m;
    cmd.priority = command.priority;
    if (command.payload != nullptr)
    {
        cmd.note = command.payload;
    }

    return commands_.sendCommand(cmd, request.expected_team);
}

} // namespace ui::team_actions
