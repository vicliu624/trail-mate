#include "ui/components/page_navigation.h"

#include "ui/app_runtime.h"
#include "ui/page/page_profile.h"

namespace ui::components::page_navigation
{
namespace
{
static void show_submenu(Binding* binding, lv_obj_t* content);
static bool is_valid(lv_obj_t* obj)
{
    return obj && lv_obj_is_valid(obj);
}

static bool is_visible(lv_obj_t* obj)
{
    if (!is_valid(obj)) return false;
    for (lv_obj_t* cur = obj; cur != nullptr; cur = lv_obj_get_parent(cur))
    {
        if (lv_obj_has_flag(cur, LV_OBJ_FLAG_HIDDEN))
        {
            return false;
        }
    }
    return true;
}

static bool binding_alive(const Binding* binding)
{
    if (!binding || !binding->group) return false;
    if (!binding->adapter.is_alive) return true;
    return binding->adapter.is_alive(binding->adapter.ctx);
}

static lv_obj_t* get_key_target(Binding* binding);
static lv_obj_t* get_top_back_button(Binding* binding);
static lv_obj_t* get_filter_button(Binding* binding, size_t index);
static lv_obj_t* get_list_button(Binding* binding, size_t index);
static lv_obj_t* get_list_back_button(Binding* binding);
static size_t get_filter_count(Binding* binding);
static size_t get_list_count(Binding* binding);
static bool has_activation_handlers(Binding* binding);

static void clear_focus_state(lv_obj_t* obj)
{
    if (!is_valid(obj))
    {
        return;
    }
    lv_obj_clear_state(obj, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

static void clear_managed_focus_states(Binding* binding)
{
    if (!binding)
    {
        return;
    }

    clear_focus_state(get_top_back_button(binding));
    clear_focus_state(get_list_back_button(binding));

    const size_t filter_count = get_filter_count(binding);
    for (size_t index = 0; index < filter_count; ++index)
    {
        clear_focus_state(get_filter_button(binding, index));
    }

    const size_t list_count = get_list_count(binding);
    for (size_t index = 0; index < list_count; ++index)
    {
        clear_focus_state(get_list_button(binding, index));
    }
}

static void root_key_event_cb(lv_event_t* e);
static void managed_click_event_cb(lv_event_t* e);

static void attach_key_handler(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !binding->group || !is_valid(obj)) return;
    lv_obj_remove_event_cb(obj, root_key_event_cb);
    lv_obj_add_event_cb(obj, root_key_event_cb, LV_EVENT_KEY, binding);
}

static void attach_click_handler(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !has_activation_handlers(binding) || !is_valid(obj)) return;
    lv_obj_remove_event_cb(obj, managed_click_event_cb);
    lv_obj_add_event_cb(obj, managed_click_event_cb, LV_EVENT_CLICKED, binding);
}

static void group_add_if_visible(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !binding->group || !is_visible(obj)) return;
    lv_group_add_obj(binding->group, obj);
    attach_key_handler(binding, obj);
}

static void focus_first_valid(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !binding->group || !is_valid(obj)) return;
    lv_group_focus_obj(obj);
    if (is_valid(obj))
    {
        lv_obj_scroll_to_view(obj, LV_ANIM_OFF);
    }
}

static lv_obj_t* get_key_target(Binding* binding)
{
    return (binding && binding->adapter.get_key_target)
               ? binding->adapter.get_key_target(binding->adapter.ctx)
               : nullptr;
}

static lv_obj_t* get_top_back_button(Binding* binding)
{
    return (binding && binding->adapter.get_top_back_button)
               ? binding->adapter.get_top_back_button(binding->adapter.ctx)
               : nullptr;
}

static lv_obj_t* get_filter_button(Binding* binding, size_t index)
{
    return (binding && binding->adapter.get_filter_button)
               ? binding->adapter.get_filter_button(binding->adapter.ctx, index)
               : nullptr;
}

static lv_obj_t* get_list_button(Binding* binding, size_t index)
{
    return (binding && binding->adapter.get_list_button)
               ? binding->adapter.get_list_button(binding->adapter.ctx, index)
               : nullptr;
}

static lv_obj_t* get_list_back_button(Binding* binding)
{
    return (binding && binding->adapter.get_list_back_button)
               ? binding->adapter.get_list_back_button(binding->adapter.ctx)
               : nullptr;
}

static int get_preferred_filter_index(Binding* binding)
{
    return (binding && binding->adapter.get_preferred_filter_index)
               ? binding->adapter.get_preferred_filter_index(binding->adapter.ctx)
               : -1;
}

static int get_preferred_list_index(Binding* binding)
{
    return (binding && binding->adapter.get_preferred_list_index)
               ? binding->adapter.get_preferred_list_index(binding->adapter.ctx)
               : -1;
}

static size_t get_filter_count(Binding* binding)
{
    return (binding && binding->adapter.get_filter_count)
               ? binding->adapter.get_filter_count(binding->adapter.ctx)
               : 0;
}

static size_t get_list_count(Binding* binding)
{
    return (binding && binding->adapter.get_list_count)
               ? binding->adapter.get_list_count(binding->adapter.ctx)
               : 0;
}

static bool has_activation_handlers(Binding* binding)
{
    return binding && (binding->adapter.handle_filter_activate ||
                       binding->adapter.handle_list_activate ||
                       binding->adapter.handle_list_back_activate);
}

static void enable_event_bubble_subtree(lv_obj_t* obj)
{
    if (!is_valid(obj))
    {
        return;
    }
    lv_obj_add_flag(obj, LV_OBJ_FLAG_EVENT_BUBBLE);
    const uint32_t child_count = lv_obj_get_child_count(obj);
    for (uint32_t index = 0; index < child_count; ++index)
    {
        enable_event_bubble_subtree(lv_obj_get_child(obj, index));
    }
}

static void enable_event_bubble_route(lv_obj_t* obj, lv_obj_t* stop)
{
    if (!is_valid(obj))
    {
        return;
    }
    enable_event_bubble_subtree(obj);
    for (lv_obj_t* cur = lv_obj_get_parent(obj); cur != nullptr; cur = lv_obj_get_parent(cur))
    {
        lv_obj_add_flag(cur, LV_OBJ_FLAG_EVENT_BUBBLE);
        if (cur == stop)
        {
            break;
        }
    }
}

static void prepare_touch_routing(Binding* binding)
{
    if (!has_activation_handlers(binding))
    {
        return;
    }

    lv_obj_t* key_target = get_key_target(binding);
    if (!is_valid(key_target))
    {
        return;
    }

    const size_t filter_count = get_filter_count(binding);
    for (size_t index = 0; index < filter_count; ++index)
    {
        lv_obj_t* button = get_filter_button(binding, index);
        enable_event_bubble_route(button, key_target);
    }

    const size_t list_count = get_list_count(binding);
    for (size_t index = 0; index < list_count; ++index)
    {
        lv_obj_t* button = get_list_button(binding, index);
        attach_click_handler(binding, button);
        enable_event_bubble_route(button, key_target);
    }

    lv_obj_t* back_button = get_list_back_button(binding);
    attach_click_handler(binding, back_button);
    enable_event_bubble_route(back_button, key_target);
}

static bool is_filter_button(Binding* binding, lv_obj_t* obj)
{
    if (!is_visible(obj))
    {
        return false;
    }
    const size_t count = get_filter_count(binding);
    for (size_t index = 0; index < count; ++index)
    {
        if (obj == get_filter_button(binding, index))
        {
            return true;
        }
    }
    return false;
}

static bool is_list_button(Binding* binding, lv_obj_t* obj)
{
    if (!is_visible(obj))
    {
        return false;
    }
    const size_t count = get_list_count(binding);
    for (size_t index = 0; index < count; ++index)
    {
        if (obj == get_list_button(binding, index))
        {
            return true;
        }
    }
    return false;
}

static bool activate_filter_button(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !is_filter_button(binding, obj) ||
        !binding->adapter.handle_filter_activate)
    {
        return false;
    }
    if (!binding->adapter.handle_filter_activate(binding->adapter.ctx, obj))
    {
        return false;
    }
    if (binding_alive(binding)) binding->menu.close();
    return true;
}

static bool activate_list_back(Binding* binding, lv_obj_t* obj)
{
    lv_obj_t* back = get_list_back_button(binding);
    if (!binding || obj != back || !is_visible(back))
    {
        return false;
    }
    if (binding->adapter.handle_list_back_activate)
    {
        return binding->adapter.handle_list_back_activate(binding->adapter.ctx, obj);
    }
    binding->menu.open();
    return true;
}

static bool activate_list_button(Binding* binding, lv_obj_t* obj)
{
    if (!binding || !is_list_button(binding, obj) ||
        !binding->adapter.handle_list_activate)
    {
        return false;
    }
    return binding->adapter.handle_list_activate(binding->adapter.ctx, obj);
}

// The popup owns visibility. Rebuild only the active set of focusable objects.
static void rebuild_focus(Binding* binding)
{
    if (!binding_alive(binding) || binding->menu.in_submenu()) return;
    auto* group = binding->group;
    const auto& adapter = binding->adapter;
    const bool open = binding->menu.is_open();
    const bool back_first = open ? !adapter.menu_back_last : adapter.content_back_first;
    auto* back = get_top_back_button(binding);
    lv_group_focus_freeze(group, true);
    clear_managed_focus_states(binding);
    lv_group_remove_all_objs(group);
    lv_group_set_editing(group, false);
    if (back_first) group_add_if_visible(binding, back);

    const auto count = open ? get_filter_count(binding) : get_list_count(binding);
    const int preferred = open ? get_preferred_filter_index(binding) : get_preferred_list_index(binding);
    lv_obj_t* target = nullptr;
    for (size_t i = 0; i < count; ++i)
    {
        auto* item = open ? get_filter_button(binding, i) : get_list_button(binding, i);
        if (!is_visible(item)) continue;
        group_add_if_visible(binding, item);
        if (!target || static_cast<int>(i) == preferred) target = item;
    }
    if (open)
    {
        group_add_if_visible(binding, binding->info_button);
        group_add_if_visible(binding, binding->menu.button());
        if (!back_first) group_add_if_visible(binding, back);
    }
    else
    {
        auto* list_back = get_list_back_button(binding);
        group_add_if_visible(binding, list_back);
        if (!target && is_visible(list_back)) target = list_back;
#if defined(ARDUINO_T_LORA_PAGER)
        if (!back_first) group_add_if_visible(binding, back);
#endif
        group_add_if_visible(binding, binding->menu.button());
    }
    lv_group_focus_freeze(group, false);
    if (!target && is_visible(back) && lv_obj_get_group(back) == group) target = back;
    if (!target) target = binding->menu.button();
    prepare_touch_routing(binding);
    focus_first_valid(binding, target);
}

static void menu_changed(void* context, bool open)
{
    auto* binding = static_cast<Binding*>(context);
    if (!binding_alive(binding)) return;
    rebuild_focus(binding);
    if (binding->adapter.on_menu_changed)
        binding->adapter.on_menu_changed(binding->adapter.ctx, open);
}

static void menu_item_clicked(lv_event_t* event)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(event));
    if (!binding_alive(binding) || !binding->menu.is_open() || binding->menu.in_submenu()) return;
    auto* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    if (!activate_filter_button(binding, target)) binding->menu.close();
}

static void info_back_clicked(lv_event_t* event)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(event));
    binding->menu.back();
}

static void info_clicked(lv_event_t* event)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(event));
    if (!binding_alive(binding) || !binding->adapter.build_info) return;
    auto* panel = lv_obj_create(get_key_target(binding));
    binding->adapter.build_info(panel);
    show_submenu(binding, panel);
}

static void init_menu(Binding* binding)
{
    if (!binding->adapter.filter_panel) return;
    binding->menu_bar = binding->adapter.bottom_bar;
    binding->owns_menu_bar = !binding->menu_bar;
    if (!binding->menu_bar) binding->menu_bar = bottom_bar::create(get_key_target(binding));
    auto* button = bottom_bar::add_button(binding->menu_bar, "Menu");
    attach_key_handler(binding, button);
    auto* panel = binding->adapter.filter_panel;
    const size_t count = get_filter_count(binding);
    for (size_t index = 0; index < count; ++index)
    {
        if (auto* item = get_filter_button(binding, index))
        {
            lv_obj_remove_event_cb(item, menu_item_clicked);
            lv_obj_add_event_cb(item, menu_item_clicked, LV_EVENT_CLICKED, binding);
        }
    }
    if (binding->adapter.build_info)
    {
        binding->info_button = bottom_bar::add_button(panel, "Info", info_clicked, binding);
        lv_obj_set_height(binding->info_button, ::ui::page_profile::current().filter_button_height);
        attach_key_handler(binding, binding->info_button);
    }
    binding->menu.init(get_key_target(binding), button, panel, menu_changed, binding);
}

static void root_key_event_cb(lv_event_t* e)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(e));
    if (!binding_alive(binding)) return;

    const uint32_t key = lv_event_get_key(e);
    if ((key == LV_KEY_UP || key == LV_KEY_DOWN) && binding->group &&
        !lv_group_get_editing(binding->group))
    {
        lv_event_stop_bubbling(e);
        lv_event_stop_processing(e);
        if (key == LV_KEY_UP) lv_group_focus_prev(binding->group);
        else lv_group_focus_next(binding->group);
        if (auto* focused = lv_group_get_focused(binding->group)) lv_obj_scroll_to_view(focused, LV_ANIM_OFF);
        return;
    }
    if (binding->adapter.filter_panel && (key == 'm' || key == 'M'))
    {
        lv_event_stop_bubbling(e);
        lv_event_stop_processing(e);
        binding->menu.toggle();
        return;
    }
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC)
    {
        lv_event_stop_bubbling(e);
        lv_event_stop_processing(e);
        if (lv_obj_t* back = get_top_back_button(binding))
        {
            lv_obj_send_event(back, LV_EVENT_CLICKED, nullptr);
        }
        return;
    }

    if (key != LV_KEY_ENTER)
    {
#if defined(ARDUINO_T_LORA_PAGER)
        auto* target = lv_event_get_target_obj(e);
        auto* root = get_key_target(binding);
        if (target != root && is_valid(root) && !lv_obj_has_flag(target, LV_OBJ_FLAG_EVENT_BUBBLE))
        {
            uint32_t forwarded = key;
            lv_obj_send_event(root, LV_EVENT_KEY, &forwarded);
            lv_event_stop_processing(e);
        }
#endif
        return;
    }

    lv_obj_t* focused = binding->group ? lv_group_get_focused(binding->group) : nullptr;
    if (!focused) return;
    lv_event_stop_bubbling(e);
    lv_event_stop_processing(e);
    if (auto* device = lv_indev_active(); device && lv_indev_get_type(device) == LV_INDEV_TYPE_KEYPAD)
    {
        // This handler activates manually. Suppress LVGL's later Enter-release
        // click, which would toggle the menu twice or activate the new focus.
        lv_indev_wait_release(device);
        lv_indev_stop_processing(device);
    }
    if (binding->menu.in_submenu())
    {
        lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return;
    }
    if (focused == binding->menu.button() || focused == binding->info_button)
    {
        lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return;
    }

    if (binding->menu.is_open())
    {
        if (focused == get_top_back_button(binding) || is_filter_button(binding, focused))
            lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        else
            binding->menu.close();
        return;
    }
    if (activate_list_back(binding, focused))
    {
        return;
    }

    if (focused == get_top_back_button(binding) && is_visible(focused))
    {
        lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return;
    }

    if (binding->adapter.handle_list_enter &&
        binding->adapter.handle_list_enter(binding->adapter.ctx, focused))
    {
        return;
    }

    if (activate_list_button(binding, focused))
    {
        return;
    }

    if (is_list_button(binding, focused))
    {
        lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return;
    }
}

static void managed_click_event_cb(lv_event_t* e)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(e));
    if (!binding_alive(binding) || !has_activation_handlers(binding))
    {
        return;
    }

    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    if (!is_valid(target))
    {
        return;
    }

    if (activate_list_back(binding, target))
    {
        return;
    }
    (void)activate_list_button(binding, target);
}

void show_submenu(Binding* binding, lv_obj_t* content)
{
    if (!binding_alive(binding) || !binding->menu.is_open() || binding->menu.in_submenu() || !is_valid(content)) return;
    auto* back = bottom_bar::add_button(content, "Back", info_back_clicked, binding);
    lv_obj_set_height(back, ::ui::page_profile::current().filter_button_height);
    lv_obj_move_to_index(back, 0);
    binding->menu.show_submenu(content);
    lv_group_remove_all_objs(binding->group);
    for (uint32_t i = 0; i < lv_obj_get_child_count(content); ++i)
    {
        auto* item = lv_obj_get_child(content, i);
        if (lv_obj_has_flag(item, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_state(item, LV_STATE_DISABLED)) group_add_if_visible(binding, item);
    }
    lv_group_focus_obj(back);
}

} // namespace

void Controller::show_submenu(lv_obj_t* content)
{
    page_navigation::show_submenu(&binding_, content);
}

void Controller::init(const Adapter& adapter)
{
    cleanup();
    auto* binding = &binding_;
    binding->adapter = adapter;
    binding->group = lv_group_create();
    if (!binding->group) return;
    binding->prev_group = lv_group_get_default();
    init_menu(binding);

    set_default_group(nullptr);
    set_default_group(binding->group);
    lv_group_set_default(nullptr);
    menu_changed(binding, false);
    attach_key_handler(binding, get_key_target(binding));
}

void Controller::cleanup()
{
    auto* binding = &binding_;
    if (!binding->group) return;
    auto* menu_button = binding->menu.button();
    binding->menu.reset();
    if (is_valid(menu_button)) lv_obj_del(menu_button);
    if (is_valid(binding->info_button)) lv_obj_del(binding->info_button);
    binding->info_button = nullptr;
    if (binding->owns_menu_bar && is_valid(binding->menu_bar)) lv_obj_del(binding->menu_bar);
    binding->menu_bar = nullptr;
    binding->owns_menu_bar = false;

    if (binding->group)
    {
        set_default_group(nullptr);
        lv_group_del(binding->group);
        binding->group = nullptr;
    }
    if (binding->prev_group)
    {
        set_default_group(binding->prev_group);
    }

    binding->prev_group = nullptr;
    binding->adapter = Adapter{};
}

void Controller::on_ui_refreshed()
{
    auto* binding = &binding_;
    if (!binding_alive(binding) || !binding->group) return;
    if (binding->menu.in_submenu()) return;
    auto* focused = lv_group_get_focused(binding->group);
    rebuild_focus(binding);
    // Background status refresh must not move the user's current selection.
    if (is_visible(focused) && lv_obj_get_group(focused) == binding->group)
        lv_group_focus_obj(focused);
}

void Controller::open_menu()
{
    if (!binding_alive(&binding_)) return;
    if (binding_.menu.is_open()) rebuild_focus(&binding_);
    else binding_.menu.open();
}

void Controller::focus_content()
{
    if (!binding_alive(&binding_)) return;
    if (binding_.menu.is_open()) binding_.menu.close();
    else rebuild_focus(&binding_);
}
} // namespace ui::components::page_navigation
