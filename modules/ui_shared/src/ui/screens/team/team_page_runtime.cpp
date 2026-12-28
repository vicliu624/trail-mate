#include "ui/screens/team/team_page_runtime.h"

#include "app/app_facade_access.h"
#include "team/usecase/team_controller.h"
#include "ui/chat_ui_runtime.h"
#include "ui/screens/team/team_page_components.h"

namespace team::ui::runtime
{

bool is_available()
{
    return app::hasAppFacade();
}

bool is_team_chat_visible()
{
    auto* chat_ui = app::runtimeFacade().getChatUiRuntime();
    if (!chat_ui) return false;
    const auto state = chat_ui->getState();
    // A draft has a recipient but does not display the conversation timeline.
    return state == chat::ui::ChatUiState::Conversation &&
           chat_ui->isTeamConversationActive();
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    (void)host;
    if (!is_available())
    {
        return;
    }

    team_page_create(parent);
}

void exit(lv_obj_t* parent)
{
    (void)parent;
    // LVGL resources belong to the page even after the service was unbound.
    auto* controller = is_available() ? app::teamFacade().getTeamController() : nullptr;
    if (controller)
    {
        controller->resetUiState();
    }
    team_page_destroy();
}

bool handle_event(sys::Event* event)
{
    if (!is_available())
    {
        (void)event;
        return false;
    }

    return team_page_handle_event(event);
}

} // namespace team::ui::runtime
