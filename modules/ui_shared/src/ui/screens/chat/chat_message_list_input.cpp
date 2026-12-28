#if !defined(ARDUINO_T_WATCH_S3)
#include "ui/screens/chat/chat_message_list_input.h"
#include "ui/components/air_status_footer.h"

#include "ui/screens/chat/chat_message_list_components.h"

namespace chat
{
namespace ui
{
namespace message_list
{
namespace input
{
namespace
{

using Adapter = ::ui::components::page_navigation::Adapter;

static bool screen_alive(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen && screen->isAlive();
}

static lv_obj_t* get_key_target(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getObj() : nullptr;
}

static lv_obj_t* get_top_back_button(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getBackButton() : nullptr;
}

static size_t get_filter_count(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    if (!screen || !screen->isFilterPanelVisible())
    {
        return 0;
    }
    return 3;
}

static lv_obj_t* get_filter_button(void* ctx, size_t index)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    if (!screen) return nullptr;
    switch (index)
    {
    case 0:
        return screen->getDirectButton();
    case 1:
        return screen->getBroadcastButton();
    case 2:
        return screen->getTeamButton();
    default:
        return nullptr;
    }
}

static int get_preferred_filter_index(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    if (!screen || !screen->isFilterPanelVisible()) return -1;
    if (lv_obj_t* btn = screen->getDirectButton())
    {
        if (lv_obj_has_state(btn, LV_STATE_CHECKED)) return 0;
    }
    if (lv_obj_t* btn = screen->getBroadcastButton())
    {
        if (lv_obj_has_state(btn, LV_STATE_CHECKED)) return 1;
    }
    if (lv_obj_t* btn = screen->getTeamButton())
    {
        if (lv_obj_has_state(btn, LV_STATE_CHECKED)) return 2;
    }
    return 0;
}

static size_t get_list_count(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getNavigationCount() : 0;
}

static lv_obj_t* get_list_button(void* ctx, size_t index)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getNavigationButton(index) : nullptr;
}

static int get_preferred_list_index(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getSelectedIndex() : -1;
}

static lv_obj_t* get_list_back_button(void* ctx)
{
    auto* screen = static_cast<ChatMessageListScreen*>(ctx);
    return screen ? screen->getListBackButton() : nullptr;
}

static Adapter make_adapter(ChatMessageListScreen* screen)
{
    Adapter adapter{};
    adapter.ctx = screen;
    adapter.filter_panel = screen && screen->getDirectButton() ? lv_obj_get_parent(screen->getDirectButton()) : nullptr;
    adapter.build_info = ::ui::components::air_status_footer::populate_info;
    adapter.is_alive = screen_alive;
    adapter.get_key_target = get_key_target;
    adapter.get_top_back_button = get_top_back_button;
    adapter.get_filter_count = get_filter_count;
    adapter.get_filter_button = get_filter_button;
    adapter.get_preferred_filter_index = get_preferred_filter_index;
    adapter.get_list_count = get_list_count;
    adapter.get_list_button = get_list_button;
    adapter.get_preferred_list_index = get_preferred_list_index;
    adapter.get_list_back_button = get_list_back_button;
    adapter.on_menu_changed = [](void* ctx, bool open)
    {
        auto* owner = static_cast<ChatMessageListScreen*>(ctx);
        if (owner && owner->isAlive()) owner->setInboxMenuOpen(open);
    };
    return adapter;
}

} // namespace

void init(ChatMessageListScreen* screen, Controller* controller)
{
    if (!controller) return;
    controller->init(make_adapter(screen));
}

void cleanup(Controller* controller)
{
    if (!controller) return;
    controller->cleanup();
}

void on_ui_refreshed(Controller* controller)
{
    if (!controller) return;
    controller->on_ui_refreshed();
}

void focus_filter(Controller* controller)
{
    if (!controller) return;
    controller->open_menu();
}

void focus_list(Controller* controller)
{
    if (!controller) return;
    controller->focus_content();
}

} // namespace input
} // namespace message_list
} // namespace ui
} // namespace chat

#endif
