#include "ui/screens/chat/chat_team_workflow.h"

#include "team/protocol/team_location_marker.h"

namespace chat::ui
{

::ui::chat::ConversationProvider ChatTeamWorkflow::provider(
    ::ui::chat::IChatPresentationSource& source, ::ui::chat::IChatActionSink& sink,
    ::ui::chat::ConversationActions (*actions)(const ::ui::chat::ConversationId&))
{
    return {::ui::chat::ChatProtocolKind::TrailMate, &source, &sink, nullptr, actions,
            nullptr, "Sent", textSendFailureMessage};
}

::ui::UiActionResult ChatTeamWorkflow::sendCurrentLocationMarker(
    ::ui::team_actions::ITeamActionSink* sink, const ::ui::chat::ConversationId& selected, uint8_t icon_id)
{
    if (selected.kind != ::ui::chat::ConversationKind::Team ||
        selected.protocol != ::ui::chat::ChatProtocolKind::TrailMate)
        return ::ui::UiActionResult::fail(::ui::UiActionFailure::InvalidInput);
    if (!team::proto::team_location_marker_icon_is_valid(icon_id))
    {
        return ::ui::UiActionResult::fail(::ui::UiActionFailure::InvalidInput);
    }
    if (sink == nullptr)
    {
        return ::ui::UiActionResult::fail(::ui::UiActionFailure::NotReady);
    }

    ::ui::team_actions::TeamActionRequest request;
    request.expected_team = &selected;
    request.kind = ::ui::team_actions::TeamActionKind::LocationMarker;
    request.location.use_current_location = true;
    request.location.marker_icon = icon_id;
    request.location.label = team::proto::team_location_marker_icon_name(icon_id);

    return sink->sendTeamAction(request);
}

const char* ChatTeamWorkflow::textSendFailureMessage(
    ::ui::UiActionResult result)
{
    if (result.failure == ::ui::UiActionFailure::NotReady)
    {
        return "Team keys not ready";
    }
    if (result.failure == ::ui::UiActionFailure::Unsupported)
    {
        return "Team chat unsupported";
    }
    if (result.failure == ::ui::UiActionFailure::InvalidInput)
    {
        return "Message unavailable";
    }
    return "Team chat send failed";
}

const char* ChatTeamWorkflow::locationSendFailureMessage(
    ::ui::UiActionResult result)
{
    if (result.failure == ::ui::UiActionFailure::NotReady)
    {
        return "Team location not ready";
    }
    if (result.failure == ::ui::UiActionFailure::Unsupported)
    {
        return "Team location unsupported";
    }
    if (result.failure == ::ui::UiActionFailure::InvalidInput)
    {
        return "Invalid marker";
    }
    return "Team location send failed";
}

} // namespace chat::ui
