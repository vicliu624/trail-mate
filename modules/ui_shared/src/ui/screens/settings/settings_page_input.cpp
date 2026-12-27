/**
 * @file settings_page_input.cpp
 * @brief Settings input handling
 */

#include "ui/screens/settings/settings_page_input.h"

#include "ui/components/page_navigation.h"
#include "ui/screens/settings/settings_page_components.h"
#include "ui/screens/settings/settings_state.h"
#include "ui/theme/layout.h"

namespace settings
{
namespace ui
{
namespace input
{
namespace
{

using Adapter = ::ui::components::page_navigation::Adapter;

static ::ui::components::page_navigation::Controller s_controller{};

static constexpr bool use_touch_first_settings_mode()
{
#if defined(ARDUINO_T_DECK)
    return true;
#else
    return false;
#endif
}

static lv_obj_t* get_key_target(void* /*ctx*/)
{
    return g_state.root ? g_state.root : g_state.list_panel;
}

static lv_obj_t* get_top_back_button(void* /*ctx*/)
{
    return g_state.top_bar.back_btn;
}

static size_t get_filter_count(void* /*ctx*/)
{
    return g_state.filter_count;
}

static lv_obj_t* get_filter_button(void* /*ctx*/, size_t index)
{
    return (index < g_state.filter_count) ? g_state.filter_buttons[index] : nullptr;
}

static int get_preferred_filter_index(void* /*ctx*/)
{
    return g_state.current_category;
}

static size_t get_list_count(void* /*ctx*/)
{
    return g_state.item_count;
}

static lv_obj_t* get_list_button(void* /*ctx*/, size_t index)
{
    return (index < g_state.item_count) ? g_state.item_widgets[index].btn : nullptr;
}

static int get_preferred_list_index(void* /*ctx*/)
{
    return -1;
}

static lv_obj_t* get_list_back_button(void* /*ctx*/)
{
    return g_state.list_back_btn;
}

static bool handle_filter_activate(void* /*ctx*/, lv_obj_t* filter_button)
{
    return settings::ui::components::activate_filter_button(filter_button);
}

static bool handle_list_activate(void* /*ctx*/, lv_obj_t* list_button)
{
    return settings::ui::components::activate_list_button(list_button);
}

static bool handle_list_back_activate(void* /*ctx*/, lv_obj_t* back_button)
{
    return settings::ui::components::activate_list_back_button(back_button);
}

static Adapter make_adapter()
{
    Adapter adapter{};
    adapter.filter_panel = g_state.filter_panel;
    adapter.get_key_target = get_key_target;
    adapter.get_top_back_button = get_top_back_button;
    adapter.get_filter_count = get_filter_count;
    adapter.get_filter_button = get_filter_button;
    adapter.get_preferred_filter_index = get_preferred_filter_index;
    adapter.get_list_count = get_list_count;
    adapter.get_list_button = get_list_button;
    adapter.get_preferred_list_index = get_preferred_list_index;
    adapter.get_list_back_button = get_list_back_button;
    if (use_touch_first_settings_mode())
    {
        adapter.handle_filter_activate = handle_filter_activate;
        adapter.handle_list_activate = handle_list_activate;
        adapter.handle_list_back_activate = handle_list_back_activate;
    }
    adapter.content_back_first = true;
    return adapter;
}

} // namespace

void init()
{
    s_controller.init(make_adapter());
    const auto plan = ::ui::skin::layout(::ui::skin::Route::SettingsFilters);
    auto* anchor = s_controller.menu().button();
    if (!plan.native() && anchor)
    {
        // The menu positions itself relative to this button when opened.
        auto* bar = lv_obj_get_parent(anchor);
        lv_obj_set_flex_align(bar, plan.reverse() ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_END,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_hor(bar, plan.gap(), LV_PART_MAIN);
    }
}

void cleanup()
{
    s_controller.cleanup();
}

void on_ui_refreshed()
{
    s_controller.on_ui_refreshed();
}

void focus_to_filter()
{
    s_controller.open_menu();
}

void focus_to_list()
{
    s_controller.focus_content();
}

lv_group_t* get_group()
{
    return s_controller.group();
}

} // namespace input
} // namespace ui
} // namespace settings
