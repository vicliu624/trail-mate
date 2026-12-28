/**
 * @file contacts_page_input.cpp
 * @brief Contacts page input handling implementation
 */

#include "ui/screens/contacts/contacts_page_input.h"

#include "ui/components/air_status_footer.h"
#include "ui/components/page_navigation.h"
#include "ui/screens/contacts/contacts_filter_profile.h"
#include "ui/screens/contacts/contacts_page_components.h"
#include "ui/screens/contacts/contacts_state.h"

namespace
{

using Adapter = ::ui::components::page_navigation::Adapter;

static ::ui::components::page_navigation::Controller s_controller{};

static int mode_to_index(contacts::ui::ContactsMode mode)
{
    using namespace contacts::ui;
    for (size_t i = 0; i < kFilterCount; ++i)
        if (kFilters[i].mode == mode) return static_cast<int>(i);
    return 0;
}

static lv_obj_t* get_key_target(void* /*ctx*/)
{
    return contacts::ui::g_contacts_state.root
               ? contacts::ui::g_contacts_state.root
               : contacts::ui::g_contacts_state.list_panel;
}

static lv_obj_t* get_top_back_button(void* /*ctx*/)
{
    return contacts::ui::g_contacts_state.top_bar.back_btn;
}

static size_t get_filter_count(void* /*ctx*/)
{
    return contacts::ui::g_contacts_state.filter_panel_visible ? contacts::ui::kFilterCount : 0;
}

static lv_obj_t* get_filter_button(void* /*ctx*/, size_t index)
{
    using namespace contacts::ui;
    return index < kFilterCount ? filterButton(kFilters[index]) : nullptr;
}

static int get_preferred_filter_index(void* /*ctx*/)
{
    if (!contacts::ui::g_contacts_state.filter_panel_visible)
    {
        return -1;
    }
    const contacts::ui::ContactsMode mode =
        contacts::ui::g_contacts_state.focused_filter_mode_valid
            ? contacts::ui::g_contacts_state.focused_filter_mode
            : contacts::ui::g_contacts_state.current_mode;
    return mode_to_index(mode);
}

static size_t get_list_count(void* /*ctx*/)
{
    return contacts::ui::g_contacts_state.list_items.size();
}

static lv_obj_t* get_list_button(void* /*ctx*/, size_t index)
{
    auto& items = contacts::ui::g_contacts_state.list_items;
    return (index < items.size()) ? items[index] : nullptr;
}

static int get_preferred_list_index(void* /*ctx*/)
{
    const int selected = contacts::ui::g_contacts_state.selected_index;
    if (selected < 0)
    {
        return -1;
    }

    const auto& items = contacts::ui::g_contacts_state.list_items;
    for (size_t i = 0; i < items.size(); ++i)
    {
        lv_obj_t* item = items[i];
        if (item == nullptr || !lv_obj_is_valid(item))
        {
            continue;
        }
        const intptr_t item_index =
            reinterpret_cast<intptr_t>(lv_obj_get_user_data(item));
        if (item_index == selected)
        {
            return static_cast<int>(i);
        }
    }

    return -1;
}

static lv_obj_t* get_list_back_button(void* /*ctx*/)
{
    return contacts::ui::g_contacts_state.back_btn;
}

static bool handle_filter_activate(void* /*ctx*/, lv_obj_t* focused)
{
    return activate_contacts_filter(focused);
}

static void handle_menu_changed(void* /*ctx*/, bool open)
{
    lv_group_set_editing(s_controller.group(), contacts::ui::uses_node_card() && !open);
    if (!open) contacts::ui::g_contacts_state.focused_filter_mode_valid = false;
}

static bool handle_list_enter(void* /*ctx*/, lv_obj_t* focused)
{
    using namespace contacts::ui;
    if (!focused || !lv_obj_is_valid(focused))
    {
        return false;
    }

    if (focused == g_contacts_state.prev_btn || focused == g_contacts_state.next_btn)
    {
        lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return true;
    }

    for (auto* item : g_contacts_state.list_items)
    {
        if (focused == item)
        {
            lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
            return true;
        }
    }
    return false;
}

static Adapter make_adapter()
{
    Adapter adapter{};
    adapter.filter_panel = contacts::ui::g_contacts_state.filter_panel;
    adapter.bottom_bar = contacts::ui::g_contacts_state.bottom_container;
    adapter.build_info = ::ui::components::air_status_footer::populate_info;
    adapter.get_key_target = get_key_target;
    adapter.get_top_back_button = get_top_back_button;
    adapter.get_filter_count = get_filter_count;
    adapter.get_filter_button = get_filter_button;
    adapter.get_preferred_filter_index = get_preferred_filter_index;
    adapter.get_list_count = get_list_count;
    adapter.get_list_button = get_list_button;
    adapter.get_preferred_list_index = get_preferred_list_index;
    adapter.get_list_back_button = get_list_back_button;
    adapter.handle_filter_activate = handle_filter_activate;
    adapter.handle_list_enter = handle_list_enter;
    adapter.on_menu_changed = handle_menu_changed;
    adapter.menu_back_last = true;
    return adapter;
}

} // namespace

void init_contacts_input()
{
    s_controller.init(make_adapter());
}

void cleanup_contacts_input()
{
    s_controller.cleanup();
}

void contacts_input_on_ui_refreshed()
{
    s_controller.on_ui_refreshed();
}

void contacts_focus_to_filter()
{
    s_controller.open_menu();
}

void contacts_focus_to_list()
{
    s_controller.focus_content();
}

lv_group_t* contacts_input_get_group()
{
    return s_controller.group();
}
