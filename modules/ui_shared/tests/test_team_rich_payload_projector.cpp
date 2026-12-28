#include "platform/ui/team_ui_chat_log_store.h"
#include "team/protocol/team_chat.h"
#include "team/protocol/team_location_marker.h"
#include "ui/team_presentation/team_rich_payload_projector.h"

#include <cassert>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace
{

team::ui::TeamChatLogEntry makeEntry(team::proto::TeamChatType type,
                                     std::vector<uint8_t> payload)
{
    team::ui::TeamChatLogEntry entry;
    entry.type = type;
    entry.payload = std::move(payload);
    return entry;
}

bool contains(const ui::FixedText<160>& text, const char* needle)
{
    return std::strstr(text.c_str(), needle) != nullptr;
}

} // namespace

int main()
{
    ui::team_presentation::TeamRichPayloadProjector projector;
    ui::team_presentation::TeamRichPayloadDisplay display;

    std::vector<uint8_t> text_payload(180, 'a');
    assert(projector.project(makeEntry(team::proto::TeamChatType::Text,
                                       text_payload),
                             display));
    assert(display.kind == ui::chat::MessageKind::Text);
    assert(display.badge.empty() && display.title.empty());
    assert(std::strlen(display.summary.c_str()) == 159);
    assert(contains(display.summary, "..."));
    const std::string split = std::string(155, 't') + "\xe6\xb0\xb4\xf0\x9f\x8c\x8d";
    assert(projector.project(makeEntry(team::proto::TeamChatType::Text, {split.begin(), split.end()}), display));
    assert(display.summary.c_str() == std::string(155, 't') + "...");
    const std::string fits = std::string(155, 't') + "\xf0\x9f\x8c\x8d";
    assert(projector.project(makeEntry(team::proto::TeamChatType::Text, {fits.begin(), fits.end()}), display));
    assert(display.summary.c_str() == fits);

    team::proto::TeamChatLocation loc;
    loc.lat_e7 = 312345678;
    loc.lon_e7 = 1219876543;
    loc.alt_m = 42;
    loc.source = static_cast<uint8_t>(team::proto::TeamLocationMarkerIcon::Rally);
    std::vector<uint8_t> location_payload;
    assert(team::proto::encodeTeamChatLocation(loc, location_payload));
    assert(projector.project(makeEntry(team::proto::TeamChatType::Location,
                                       location_payload),
                             display));
    assert(display.kind == ui::chat::MessageKind::SharedLocation);
    assert(std::strcmp(display.badge.c_str(), "Marker") == 0);
    assert(contains(display.summary, "Rally"));
    assert(contains(display.summary, "31.23457"));
    assert(!std::strcmp(display.title.c_str(), "Rally"));
    team::proto::TeamChatLocation decoded;
    assert(team::proto::decodeTeamChatLocation(location_payload.data(), location_payload.size(), &decoded));
    assert(decoded.alt_m == 42 && decoded.source == loc.source);

    loc = team::proto::TeamChatLocation{};
    loc.lat_e7 = -123456789;
    loc.lon_e7 = 987654321;
    loc.label = "Trailhead";
    location_payload.clear();
    assert(team::proto::encodeTeamChatLocation(loc, location_payload));
    assert(projector.project(makeEntry(team::proto::TeamChatType::Location,
                                       location_payload),
                             display));
    assert(display.kind == ui::chat::MessageKind::SharedLocation);
    assert(std::strcmp(display.badge.c_str(), "Location") == 0);
    assert(contains(display.summary, "Trailhead"));
    assert(contains(display.summary, "-12.34568"));

    team::proto::TeamChatCommand command;
    command.cmd_type = team::proto::TeamCommandType::Hold;
    command.note = "wait";
    std::vector<uint8_t> command_payload;
    assert(team::proto::encodeTeamChatCommand(command, command_payload));
    assert(projector.project(makeEntry(team::proto::TeamChatType::Command,
                                       command_payload),
                             display));
    assert(display.kind == ui::chat::MessageKind::Command);
    assert(!std::strcmp(display.badge.c_str(), "Command"));
    assert(contains(display.summary, "Command: Hold"));
    assert(contains(display.summary, "wait"));

    command = team::proto::TeamChatCommand{};
    command.cmd_type = team::proto::TeamCommandType::MoveTo;
    command.lat_e7 = 111111111;
    command.lon_e7 = -222222222;
    command.radius_m = 25;
    command.priority = 3;
    command_payload.clear();
    assert(team::proto::encodeTeamChatCommand(command, command_payload));
    assert(projector.project(makeEntry(team::proto::TeamChatType::Command,
                                       command_payload),
                             display));
    assert(display.kind == ui::chat::MessageKind::Command);
    assert(contains(display.summary, "Command: MoveTo"));
    team::proto::TeamChatCommand original;
    assert(team::proto::decodeTeamChatCommand(command_payload.data(), command_payload.size(), &original));
    assert(original.radius_m == 25 && original.priority == 3);
    assert(contains(display.summary, "11.11111"));
    assert(contains(display.summary, "-22.22222"));

    assert(!projector.project(makeEntry(team::proto::TeamChatType::Location,
                                        {0x01, 0x02}),
                              display));
    assert(display.kind == ui::chat::MessageKind::Unsupported);
    assert(display.title.empty() && display.badge.empty());
    assert(std::strcmp(display.summary.c_str(), "Location") == 0);

    assert(!projector.project(makeEntry(team::proto::TeamChatType::Command,
                                        {0x03}),
                              display));
    assert(display.kind == ui::chat::MessageKind::Unsupported);
    assert(std::strcmp(display.summary.c_str(), "Command") == 0);

    command_payload[0] = 99;
    assert(!projector.project(makeEntry(team::proto::TeamChatType::Command, command_payload), display));
    assert(display.kind == ui::chat::MessageKind::Unsupported);
    assert(!display.summary.empty() && display.title.empty() && display.badge.empty());

    assert(!projector.project(makeEntry(
                                  static_cast<team::proto::TeamChatType>(99),
                                  {}),
                              display));
    assert(display.kind == ui::chat::MessageKind::Unsupported);
    assert(std::strcmp(display.summary.c_str(),
                       "Unsupported team payload") == 0);

    return 0;
}
