/**
 * @file    button_bindings.cpp
 * @brief   Map the V4 R8 physical keys to existing shell actions.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-28
 * @note    The board driver has no dependency on individual application screens.
 */
#include "boards/heltec_v4_r8/button_bindings.h"
#include "boards/heltec_v4_r8/buttons.h"
#include "platform/ui/screen_runtime.h"
#include "ui/app_runtime.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_runtime.h"
#include "ui/screens/settings/settings_state.h"
#include <cstring>

namespace boards::heltec_v4_r8
{
namespace
{
using buttons::Gesture;
using buttons::Key;

struct InputContext
{
    lv_obj_t* back = nullptr;
    bool blocked = false;
};

/** @brief Detect page-local dialog backdrops that do not set the shell overlay flag. */
static bool is_backdrop(lv_obj_t* obj)
{
    lv_obj_t* parent = lv_obj_get_parent(obj);
    if (!parent || !lv_obj_check_type(obj, &lv_obj_class))
    {
        return false;
    }
    const lv_opa_t opacity = lv_obj_get_style_bg_opa(obj, LV_PART_MAIN);
    return opacity > LV_OPA_TRANSP && opacity < LV_OPA_COVER &&
           lv_obj_get_width(obj) >= lv_obj_get_width(parent) &&
           lv_obj_get_height(obj) >= lv_obj_get_height(parent);
}

/** @brief Locate the standard header Back control and protect live editors. */
static lv_obj_tree_walk_res_t inspect_control(lv_obj_t* obj, void* data)
{
    auto& context = *static_cast<InputContext*>(data);
    if (!lv_obj_is_visible(obj))
    {
        return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    }
    if (lv_obj_has_class(obj, &lv_textarea_class) || is_backdrop(obj))
    {
        context.blocked = true;
        return LV_OBJ_TREE_WALK_END;
    }
    if (lv_obj_check_type(obj, &lv_label_class) &&
        std::strcmp(lv_label_get_text(obj), LV_SYMBOL_LEFT) == 0)
    {
        lv_obj_t* button = lv_obj_get_parent(obj);
        lv_area_t bounds{};
        if (button && lv_obj_has_class(button, &lv_button_class) &&
            !lv_obj_has_state(button, LV_STATE_DISABLED))
        {
            lv_obj_get_coords(button, &bounds);
            lv_point_t center{(bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2};
            // Only activate the unobscured top-left header, never an arrow in a list.
            if (center.x < lv_display_get_horizontal_resolution(nullptr) / 4 &&
                center.y < lv_display_get_vertical_resolution(nullptr) / 6 &&
                lv_indev_search_obj(lv_screen_active(), &center) == button)
            {
                context.back = button;
            }
        }
    }
    return LV_OBJ_TREE_WALK_NEXT;
}

/** @brief Reject sleep, modal, editor and transitional states before changing pages. */
static bool navigation_allowed(InputContext& context)
{
    const auto scene = ::ui::menu_runtime::currentScene();
    if (!main_screen || !lv_obj_is_valid(main_screen) || !lv_obj_is_visible(main_screen) ||
        (scene != ::ui::menu_runtime::Scene::Menu && scene != ::ui::menu_runtime::Scene::App) ||
        ::platform::ui::screen::is_sleeping() || ::platform::ui::screen::is_saver_active() ||
        ui_is_overlay_active() || ui_is_interruption_app_active() || ui_is_transition_pending() ||
        lv_obj_is_scrolling(main_screen))
    {
        return false;
    }

    // Settings also uses opaque dialogs without a translucent backdrop.
    if (::settings::ui::g_state.modal_root || ::settings::ui::g_state.editing_item)
    {
        return false;
    }
    // The touch IME and other global dialogs live outside the app tree.
    lv_obj_t* top = lv_layer_top();
    for (uint32_t i = 0; i < lv_obj_get_child_count(top); ++i)
    {
        if (lv_obj_is_visible(lv_obj_get_child(top, i)))
        {
            return false;
        }
    }
    lv_obj_tree_walk(lv_screen_active(), inspect_control, &context);
    return !context.blocked;
}

/** @brief Ignore the entire press if it began in a protected context. */
static bool blocked_at_press()
{
    InputContext context{};
    return !navigation_allowed(context);
}

/** @brief Let the current page implement Back, including nested page navigation. */
static void navigate_back(lv_obj_t* back)
{
    if (back)
    {
        lv_obj_send_event(back, LV_EVENT_CLICKED, nullptr);
        return;
    }
    lv_group_t* group = lv_group_get_default();
    lv_obj_t* focused = group ? lv_group_get_focused(group) : nullptr;
    if (focused && lv_obj_is_visible(focused))
    {
        lv_group_send_data(group, LV_KEY_ESC);
    }
}

/** @brief Bind the upper key to app shortcuts and the lower key to navigation. */
static void handle_gesture(Key key, Gesture gesture)
{
    InputContext context{};
    if (gesture == Gesture::Click || !navigation_allowed(context))
    {
        return;
    }

    AppScreen* active = ui_get_active_app();
    if (key == Key::Aux)
    {
        const char* id = gesture == Gesture::DoubleClick ? "chat" : "map";
        if (!active || !active->stable_id() || std::strcmp(active->stable_id(), id) != 0)
        {
            (void)::ui::menu_layout::launchAppByStableId(id);
        }
    }
    else if (active && gesture == Gesture::LongPress)
    {
        ui_request_exit_to_menu();
    }
    else if (active)
    {
        navigate_back(context.back);
    }
}

/** @brief The normal shell loop skips the power-button hook during global overlays. */
static void drain_overlay_input(lv_timer_t*)
{
    if (ui_is_overlay_active())
    {
        buttons::poll([]()
                      { return true; });
    }
}
} // namespace

void install_button_bindings()
{
    static lv_timer_t* s_overlay_timer = nullptr;
    if (!s_overlay_timer)
    {
        s_overlay_timer = lv_timer_create(drain_overlay_input, 20, nullptr);
    }
    buttons::set_gesture_handler(handle_gesture, blocked_at_press);
}
} // namespace boards::heltec_v4_r8
