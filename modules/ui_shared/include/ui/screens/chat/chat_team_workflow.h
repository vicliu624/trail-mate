#pragma once

#include "ui/team_actions/team_action_sink.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include "ui_presentation/common/ui_action_result.h"

#include <stdint.h>

namespace chat::ui
{

class ChatTeamWorkflow
{
  public:
    static ::ui::chat::ConversationProvider provider(
        ::ui::chat::IChatPresentationSource& source, ::ui::chat::IChatActionSink& sink,
        ::ui::chat::ConversationActions (*actions)(const ::ui::chat::ConversationId&));
    static ::ui::UiActionResult sendCurrentLocationMarker(
        ::ui::team_actions::ITeamActionSink* sink, const ::ui::chat::ConversationId& selected, uint8_t icon_id);
    static const char* textSendFailureMessage(::ui::UiActionResult result);
    static const char* locationSendFailureMessage(::ui::UiActionResult result);
};

} // namespace chat::ui
