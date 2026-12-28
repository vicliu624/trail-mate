#include "ui/team_presentation/team_rich_payload_projector.h"

#include "team/protocol/team_chat.h"
#include "team/protocol/team_location_marker.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace ui::team_presentation
{

namespace
{

// For a valid UTF-8 payload, move the ellipsis to the start of the
// character spanning the cut. All formats use the same bounded body.
void finishSummary(TeamRichPayloadDisplay& out, std::size_t length)
{
    auto& body = out.summary.data;
    if (length >= sizeof(body))
    {
        length = sizeof(body) - 4;
        while (length && (static_cast<unsigned char>(body[length]) & 0xC0) == 0x80) --length;
        std::memcpy(body + length, "...", 4);
    }
    else
    {
        body[length] = '\0';
    }
}

const char* teamCommandName(team::proto::TeamCommandType type)
{
    switch (type)
    {
    case team::proto::TeamCommandType::RallyTo:
        return "RallyTo";
    case team::proto::TeamCommandType::MoveTo:
        return "MoveTo";
    case team::proto::TeamCommandType::Hold:
        return "Hold";
    }
    return nullptr;
}

void formatCoordinate(char* out, std::size_t out_len, double lat, double lon)
{
    if (out == nullptr || out_len == 0)
    {
        return;
    }
    std::snprintf(out, out_len, "%.5f, %.5f", lat, lon);
}

} // namespace

bool TeamRichPayloadProjector::project(
    const ::team::ui::TeamChatLogEntry& entry,
    TeamRichPayloadDisplay& out) const
{
    out = TeamRichPayloadDisplay{};
    auto& body = out.summary.data;
    if (entry.type == team::proto::TeamChatType::Text)
    {
        out.kind = ui::chat::MessageKind::Text;
        if (entry.payload.empty() || entry.payload.front() == 0)
        {
            ui::copyText(out.summary, "Message");
            return true;
        }
        const auto count = entry.payload.size();
        std::memcpy(body, entry.payload.data(), count < sizeof(body) ? count : sizeof(body) - 1);
        finishSummary(out, count);
        return true;
    }

    if (entry.type == team::proto::TeamChatType::Location)
    {
        team::proto::TeamChatLocation loc;
        if (!team::proto::decodeTeamChatLocation(entry.payload.data(), entry.payload.size(), &loc))
        {
            ui::copyText(out.summary, "Location");
            return false;
        }

        out.kind = ui::chat::MessageKind::SharedLocation;
        char coord[64]{};
        formatCoordinate(coord, sizeof(coord), loc.lat_e7 / 1e7, loc.lon_e7 / 1e7);
        const bool marker = team::proto::team_location_marker_icon_is_valid(loc.source);
        const char* title = marker ? team::proto::team_location_marker_icon_name(loc.source) : "Location";
        ui::copyText(out.title, title);
        ui::copyText(out.badge, marker ? "Marker" : "Location");
        const char* label = marker ? "" : loc.label.c_str();
        const int written = std::snprintf(body, sizeof(body), "%s: %s%s%s", title, label, *label ? " " : "", coord);
        finishSummary(out, written > 0 ? static_cast<std::size_t>(written) : 0);
        return true;
    }

    if (entry.type == team::proto::TeamChatType::Command)
    {
        team::proto::TeamChatCommand command;
        if (!team::proto::decodeTeamChatCommand(entry.payload.data(), entry.payload.size(), &command))
        {
            ui::copyText(out.summary, "Command");
            return false;
        }
        const char* name = teamCommandName(command.cmd_type);
        if (!name)
        {
            ui::copyText(out.summary, "Unsupported team payload");
            return false;
        }
        out.kind = ui::chat::MessageKind::Command;
        ui::copyText(out.title, "Command");
        ui::copyText(out.badge, "Command");
        char coord[64]{};
        if (command.lat_e7 != 0 || command.lon_e7 != 0)
            formatCoordinate(coord, sizeof(coord), command.lat_e7 / 1e7, command.lon_e7 / 1e7);
        const int written = std::snprintf(body, sizeof(body), "Command: %s%s%s%s%s", name, *coord ? " " : "", coord,
                                          command.note.empty() ? "" : " ", command.note.c_str());
        finishSummary(out, written > 0 ? static_cast<std::size_t>(written) : 0);
        return true;
    }

    ui::copyText(out.summary, "Unsupported team payload");
    return false;
}

} // namespace ui::team_presentation
