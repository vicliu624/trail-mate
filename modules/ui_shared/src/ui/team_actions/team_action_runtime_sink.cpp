#include "ui/team_actions/team_action_runtime_sink.h"

#include "team/protocol/team_chat.h"
#include "team/protocol/team_location_marker.h"

#include <cmath>
#include <cstring>
#include <string>

namespace ui::team_actions
{
namespace
{

bool validCoordinate(double lat, double lon)
{
    return std::isfinite(lat) && std::isfinite(lon) &&
           lat >= -90.0 && lat <= 90.0 &&
           lon >= -180.0 && lon <= 180.0;
}

int32_t coordinateToE7(double coordinate)
{
    return static_cast<int32_t>(std::lround(coordinate * 1e7));
}

int16_t clampAltitude(double altitude_m)
{
    if (altitude_m > 32767.0)
    {
        return 32767;
    }
    if (altitude_m < -32768.0)
    {
        return -32768;
    }
    return static_cast<int16_t>(std::lround(altitude_m));
}

uint16_t clampAccuracy(float accuracy_m)
{
    if (!std::isfinite(accuracy_m) || accuracy_m <= 0.0f)
    {
        return 0;
    }
    if (accuracy_m > 65535.0f)
    {
        return 65535;
    }
    return static_cast<uint16_t>(std::lround(accuracy_m));
}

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
        return commands_.sendText(request.text, request.text ? std::strlen(request.text) : 0);
    case TeamActionKind::LocationShare:
        return sendLocationShare(request);
    case TeamActionKind::LocationMarker:
        return sendLocationMarker(request);
    case TeamActionKind::Command:
        return sendCommand(request);
    }
    return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
}

ui::UiActionResult TeamActionRuntimeSink::sendLocationShare(
    const TeamActionRequest& request)
{
    TeamLocationShareRequest location = request.location_share;
    if (location.use_current_location)
    {
        if (location_source_ == nullptr)
        {
            return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        }

        TeamLocationSnapshot snapshot;
        if (!location_source_->currentTeamLocation(snapshot) || !snapshot.valid)
        {
            return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        }

        location.lat = snapshot.lat;
        location.lon = snapshot.lon;
        location.has_altitude = snapshot.has_altitude;
        location.altitude_m = snapshot.altitude_m;
        if (location.timestamp == 0)
        {
            location.timestamp = snapshot.timestamp;
        }
    }

    if (!validCoordinate(location.lat, location.lon))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    uint32_t ts = location.timestamp;
    if (ts == 0)
    {
        ts = TeamChatCommandRuntime::timestamp();
    }

    team::proto::TeamChatLocation loc;
    loc.lat_e7 = coordinateToE7(location.lat);
    loc.lon_e7 = coordinateToE7(location.lon);
    loc.alt_m = location.has_altitude ? clampAltitude(location.altitude_m) : 0;
    loc.ts = ts;
    if (location.label != nullptr)
    {
        loc.label = location.label;
    }

    return commands_.sendLocation(loc);
}

ui::UiActionResult TeamActionRuntimeSink::sendLocationMarker(
    const TeamActionRequest& request)
{
    TeamLocationMarkerRequest location = request.location;
    if (!team::proto::team_location_marker_icon_is_valid(location.marker_icon))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    if (location.use_current_location)
    {
        if (location_source_ == nullptr)
        {
            return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        }

        TeamLocationSnapshot snapshot;
        if (!location_source_->currentTeamLocation(snapshot) || !snapshot.valid)
        {
            return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        }

        location.lat = snapshot.lat;
        location.lon = snapshot.lon;
        location.has_altitude = snapshot.has_altitude;
        location.altitude_m = snapshot.altitude_m;
        if (location.accuracy_m <= 0.0f)
        {
            location.accuracy_m = snapshot.accuracy_m;
        }
        if (location.timestamp == 0)
        {
            location.timestamp = snapshot.timestamp;
        }
    }

    if (!validCoordinate(location.lat, location.lon))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    uint32_t ts = location.timestamp;
    if (ts == 0)
    {
        ts = TeamChatCommandRuntime::timestamp();
    }

    team::proto::TeamChatLocation loc;
    loc.lat_e7 = coordinateToE7(location.lat);
    loc.lon_e7 = coordinateToE7(location.lon);
    loc.alt_m = location.has_altitude ? clampAltitude(location.altitude_m) : 0;
    loc.acc_m = clampAccuracy(location.accuracy_m);
    loc.ts = ts;
    loc.source = location.marker_icon;
    loc.label = location.label != nullptr
                    ? std::string(location.label)
                    : std::string(team::proto::team_location_marker_icon_name(
                          location.marker_icon));

    return commands_.sendLocation(loc);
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
    if (!validCoordinate(command.lat, command.lon))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    team::proto::TeamChatCommand cmd;
    cmd.cmd_type = toProtoCommand(command.kind);
    cmd.lat_e7 = coordinateToE7(command.lat);
    cmd.lon_e7 = coordinateToE7(command.lon);
    cmd.radius_m = command.radius_m;
    cmd.priority = command.priority;
    if (command.payload != nullptr)
    {
        cmd.note = command.payload;
    }

    return commands_.sendCommand(cmd);
}

} // namespace ui::team_actions
