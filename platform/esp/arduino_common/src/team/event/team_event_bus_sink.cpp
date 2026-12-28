#include "platform/esp/arduino_common/team/event/team_event_bus_sink.h"

#include "sys/event_bus.h"
#include "team/protocol/team_position.h"

namespace team::infra
{

void TeamEventBusSink::onTeamKick(const TeamKickEvent& event)
{
    sys::EventBus::publish(new sys::TeamKickEvent(event), 0);
}

void TeamEventBusSink::onTeamTransferLeader(const TeamTransferLeaderEvent& event)
{
    sys::EventBus::publish(new sys::TeamTransferLeaderEvent(event), 0);
}

void TeamEventBusSink::onTeamKeyDist(const TeamKeyDistEvent& event)
{
    sys::EventBus::publish(new sys::TeamKeyDistEvent(event), 0);
}

void TeamEventBusSink::onTeamKeyRequest(const TeamKeyRequestEvent& event)
{
    sys::EventBus::publish(new sys::TeamKeyRequestEvent(event), 0);
}

void TeamEventBusSink::onTeamStatus(const TeamStatusEvent& event)
{
    sys::EventBus::publish(new sys::TeamStatusEvent(event), 0);
}

void TeamEventBusSink::onTeamPosition(const TeamPositionEvent& event)
{
    // A team member ID has no unambiguous mesh protocol or public
    // address. Only the team-scoped consumer owns this observation.
    sys::EventBus::publish(new sys::TeamPositionEvent(event), 0);
}

void TeamEventBusSink::onTeamWaypoint(const TeamWaypointEvent& event)
{
    sys::EventBus::publish(new sys::TeamWaypointEvent(event), 0);
}

void TeamEventBusSink::onTeamTrack(const TeamTrackEvent& event)
{
    sys::EventBus::publish(new sys::TeamTrackEvent(event), 0);
}

void TeamEventBusSink::onTeamChat(const TeamChatEvent& event)
{
    sys::EventBus::publish(new sys::TeamChatEvent(event), 0);
}

void TeamEventBusSink::onTeamError(const TeamErrorEvent& event)
{
    sys::EventBus::publish(new sys::TeamErrorEvent(event), 0);
}

} // namespace team::infra
