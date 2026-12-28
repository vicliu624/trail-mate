#include "ui/screens/team/team_page_activity_sink.h"

#include "team/protocol/team_position.h"
#include "team/protocol/team_waypoint.h"
#include "ui/runtime/ui_feedback.h"

#include <cstddef>

namespace team
{
namespace ui
{
namespace
{
TeamChatArrival chat_arrival = nullptr;
void* chat_arrival_context = nullptr;
bool chat_arrival_rich = false;
bool* chat_commit_receipt = nullptr;
} // namespace

void bindTeamChatArrival(TeamChatArrival arrival, void* context, bool include_rich_messages,
                         bool* committed_incoming)
{
    chat_arrival = arrival;
    chat_arrival_context = arrival ? context : nullptr;
    chat_arrival_rich = arrival && include_rich_messages;
    chat_commit_receipt = committed_incoming;
    if (chat_commit_receipt) *chat_commit_receipt = false;
}

TeamPageActivitySink::TeamPageActivitySink(
    ITeamPagePositionLog& position_log,
    ITeamPageChatLog& chat_log,
    ITeamPageGpsTrackLoader& gps_track_loader,
    ITeamPageUnreadPublisher& unread_publisher,
    TeamPageActivityContext context)
    : position_log_(position_log),
      chat_log_(chat_log),
      gps_track_loader_(gps_track_loader),
      unread_publisher_(unread_publisher),
      context_(context)
{
}

void TeamPageActivitySink::consumePosition(
    TeamPageActivityState& state,
    const team::TeamPositionEvent& event) const
{
    if (!state.has_team_id || event.payload.empty())
    {
        return;
    }

    team::proto::TeamPositionMessage position;
    if (!team::proto::decodeTeamPositionMessage(event.payload.data(),
                                                event.payload.size(),
                                                &position))
    {
        return;
    }

    const int16_t alt_m =
        team::proto::teamPositionHasAltitude(position) ? position.alt_m : 0;
    const uint16_t speed_dmps =
        team::proto::teamPositionHasSpeed(position) ? position.speed_dmps : 0;
    appendPositionSample(state,
                         event.ctx.from,
                         position.lat_e7,
                         position.lon_e7,
                         alt_m,
                         speed_dmps,
                         fallbackTimestamp(position.ts, event.ctx.timestamp), PositionKind::Member);
}

void TeamPageActivitySink::consumeWaypoint(
    TeamPageActivityState& state,
    const team::TeamWaypointEvent& event) const
{
    if (!state.has_team_id ||
        !team::proto::teamWaypointHasLocation(event.msg))
    {
        return;
    }

    appendPositionSample(state,
                         event.ctx.from,
                         event.msg.lat_e7,
                         event.msg.lon_e7,
                         0,
                         0,
                         fallbackTimestamp(0, event.ctx.timestamp), PositionKind::Waypoint);
}

void TeamPageActivitySink::consumeTrack(
    TeamPageActivityState& state,
    const team::TeamTrackEvent& event) const
{
    if (!state.has_team_id || event.payload.empty())
    {
        return;
    }

    team::proto::TeamTrackMessage track;
    if (!team::proto::decodeTeamTrackMessage(event.payload.data(),
                                             event.payload.size(),
                                             &track) ||
        track.version != team::proto::kTeamTrackVersion)
    {
        return;
    }

    const uint32_t base_ts =
        fallbackTimestamp(track.start_ts, event.ctx.timestamp);
    for (size_t i = 0; i < track.points.size(); ++i)
    {
        if ((track.valid_mask & (1u << static_cast<uint32_t>(i))) == 0)
        {
            continue;
        }

        const auto& point = track.points[i];
        const uint32_t ts =
            base_ts + static_cast<uint32_t>(track.interval_s) *
                          static_cast<uint32_t>(i);
        appendPositionSample(state,
                             event.ctx.from,
                             point.lat_e7,
                             point.lon_e7,
                             0,
                             0,
                             ts, PositionKind::Track);
    }

    position_log_.appendMemberTrack(state.team_id, event.ctx.from, track);
    if (gps_track_loader_.selectedMemberId() != event.ctx.from)
    {
        return;
    }

    std::string track_path;
    if (position_log_.memberTrackPath(state.team_id,
                                      event.ctx.from,
                                      track_path))
    {
        gps_track_loader_.loadTrackFile(track_path.c_str(), false);
    }
}

void TeamPageActivitySink::consumeChat(
    TeamPageActivityState& state,
    const team::TeamChatEvent& event) const
{
    if (!state.has_team_id || event.ctx.team_id != state.team_id)
    {
        return;
    }

    const uint32_t from_id =
        event.msg.header.from != 0 ? event.msg.header.from : event.ctx.from;
    const uint32_t ts =
        fallbackTimestamp(event.msg.header.ts, event.ctx.timestamp);

    const bool incoming = from_id != 0 && from_id != context_.self_node_id;
    const TeamChatSource source{event.ctx.key_id, event.msg.header.msg_id, event.msg.header.ts != 0};
    const auto write = chat_log_.appendStructuredChat(state.team_id, from_id, incoming, ts,
                                                      event.msg.header.type, event.msg.payload, source,
                                                      state.team_chat_received);
    if (!write.saved)
    {
        (void)::ui::feedback::show_notice({"Team message history was not saved", 5000,
                                           ::ui::feedback::Severity::Warning});
    }
    else
    {
        if (!write.inserted && write.received <= state.team_chat_received) return;
        const uint32_t previous_unread = state.team_chat_unread;
        auto candidate = state;
        if (incoming) accountTeamChat(write.received, candidate.team_chat_received, candidate.team_chat_unread);
        if (context_.commit_chat && !context_.commit_chat(candidate))
        {
            (void)::ui::feedback::show_notice("Save failed", 2000);
        }
        else
        {
            state = candidate;
            publishUnreadIfChanged(previous_unread, state.team_chat_unread);
            // Recover accounting on replay without redisplaying a historical alert.
            if (!write.inserted) return;
            if (incoming && chat_commit_receipt) *chat_commit_receipt = true;
            if (chat_arrival && incoming && !context_.team_chat_visible && !event.msg.payload.empty() &&
                (event.msg.header.type == team::proto::TeamChatType::Text || chat_arrival_rich))
                chat_arrival(chat_arrival_context, event);
        }
        if (!write.inserted) return;
    }

    if (event.msg.header.type != team::proto::TeamChatType::Location)
    {
        return;
    }

    team::proto::TeamChatLocation location;
    if (!team::proto::decodeTeamChatLocation(event.msg.payload.data(),
                                             event.msg.payload.size(),
                                             &location))
    {
        return;
    }

    appendPositionSample(state,
                         from_id,
                         location.lat_e7,
                         location.lon_e7,
                         location.alt_m,
                         0,
                         fallbackTimestamp(location.ts, ts), PositionKind::ChatLocation);
}

uint32_t TeamPageActivitySink::fallbackTimestamp(uint32_t preferred_ts,
                                                 uint32_t event_ts) const
{
    if (preferred_ts != 0)
    {
        return preferred_ts;
    }
    if (event_ts != 0)
    {
        return event_ts;
    }
    return context_.now_s;
}

bool TeamPageActivitySink::appendPositionSample(
    const TeamPageActivityState& state,
    uint32_t member_id,
    int32_t lat_e7,
    int32_t lon_e7,
    int16_t alt_m,
    uint16_t speed_dmps,
    uint32_t ts,
    PositionKind kind) const
{
    if (!state.has_team_id)
    {
        return false;
    }
    return position_log_.appendPosition(state.team_id,
                                        member_id,
                                        lat_e7,
                                        lon_e7,
                                        alt_m,
                                        speed_dmps,
                                        ts,
                                        kind);
}

void TeamPageActivitySink::publishUnreadIfChanged(uint32_t previous,
                                                  uint32_t current) const
{
    if (current != previous)
    {
        unread_publisher_.publishTeamUnread(current);
    }
}

} // namespace ui
} // namespace team
