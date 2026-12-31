/**
 * @file team_page_input.cpp
 * @brief Team page input handling
 */

#include "ui/screens/team/team_page_input.h"
#include "ui/app_runtime.h"
#include "ui/ui_common.h"
#include <algorithm>

namespace team
{
namespace ui
{
namespace
{
lv_group_t* s_group = nullptr;
// Callbacks borrow the live page fields. The root and focusable list are
// needed only while binding the group and never survive in this context.
struct CallbackContext
{
    lv_obj_t* body;
    ::ui::widgets::TopBar* top_bar;
    lv_obj_t** default_focus;
    TeamInteraction interaction;
};
static_assert(sizeof(CallbackContext) <= 4 * sizeof(void*));
CallbackContext s_context{};

lv_obj_t* back_button()
{
    return s_context.top_bar ? s_context.top_bar->back_btn : nullptr;
}

bool is_roster(TeamInteraction mode)
{
    return mode == TeamInteraction::Preview || mode == TeamInteraction::Tiles || mode == TeamInteraction::Ledger;
}

void fit_roster(lv_obj_t* target, TeamInteraction mode)
{
    auto* body = lv_obj_get_parent(target);
    // Measure the expanded row with its actual font and localized content.
    // Distribute the remaining height across whole rows, even on the last page.
    if (mode == TeamInteraction::Preview) lv_obj_set_height(target, LV_SIZE_CONTENT);
    lv_obj_update_layout(body);
    const int height = lv_obj_get_content_height(body);
    const int gap = lv_obj_get_style_pad_row(body, LV_PART_MAIN);
    const int minimum = std::max<int>(1, lv_obj_get_style_min_height(target, LV_PART_MAIN));
    const int extra = mode == TeamInteraction::Preview ? std::max<int>(0, lv_obj_get_height(target) - minimum) : 0;
    if (height < minimum + extra)
    {
        lv_obj_scroll_to_view(target, LV_ANIM_OFF);
        return;
    }
    const int count = static_cast<int>(lv_obj_get_child_count(body));
    const int room = height - extra + gap;
    const int rows = std::max<int>(1, room / (minimum + gap));
    const int index = lv_obj_get_index(target);
    const int first = std::min(index / rows * rows, std::max<int>(0, count - rows));
    for (int i = 0; i < count; ++i)
    {
        auto* item = lv_obj_get_child(body, i);
        const int h = room / rows - gap + (i % rows < room % rows) + (item == target ? extra : 0);
        if (lv_obj_get_height(item) != h) lv_obj_set_height(item, h);
    }
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, lv_obj_get_y(lv_obj_get_child(body, first)), LV_ANIM_OFF);
}

bool interaction_key(lv_obj_t* target, uint32_t key)
{
    const auto mode = s_context.interaction;
    if (mode == TeamInteraction::Native || !s_group || !s_context.body) return false;
    auto* body = s_context.body;
    const bool left = key == LV_KEY_LEFT;
    const bool right = key == LV_KEY_RIGHT;
    const bool up = key == LV_KEY_UP;
    const bool down = key == LV_KEY_DOWN;
    const bool previous = key == 'w' || key == 'W';
    const bool next = key == 's' || key == 'S';
    if (is_roster(mode) && lv_obj_get_parent(target) == body)
    {
        const unsigned shortcut = mode == TeamInteraction::Preview ? 'l' : mode == TeamInteraction::Tiles ? 'n'
                                                                                                          : 'o';
        if (key == shortcut || key == shortcut - ('a' - 'A'))
        {
            auto* actions = static_cast<lv_obj_t*>(lv_obj_get_user_data(body));
            if (actions && !lv_obj_has_flag(actions, LV_OBJ_FLAG_HIDDEN))
            {
                auto* button = static_cast<lv_obj_t*>(lv_obj_get_user_data(actions));
                if (button && !lv_obj_has_state(button, LV_STATE_DISABLED))
                {
                    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
                }
            }
            return true;
        }
    }
    if (is_roster(mode) && lv_obj_get_parent(target) == body && (left || right || up || down || previous || next))
    {
        if (mode == TeamInteraction::Preview && (left || right))
        {
            auto* preview = lv_obj_get_child_by_type(target, -1, &lv_label_class);
            const auto* font = lv_obj_get_style_text_font(preview, LV_PART_MAIN);
            lv_obj_set_height(preview, left ? lv_font_get_line_height(font) : LV_SIZE_CONTENT);
            fit_roster(target, mode);
            return true;
        }
        const int index = lv_obj_get_index(target);
        const int count = static_cast<int>(lv_obj_get_child_count(body));
        int stride = 1;
        if (mode == TeamInteraction::Tiles && !(left || right)) stride = 2;
        if (mode == TeamInteraction::Ledger && (left || right))
        {
            const int height = std::max<int>(1, lv_obj_get_style_min_height(target, LV_PART_MAIN));
            stride = std::max<int>(1, lv_obj_get_content_height(body) / height);
        }
        int dest = index + (left || up || previous ? -stride : stride);
        if (mode == TeamInteraction::Tiles && stride == 2)
        {
            // Stay in the same column when the final page is incomplete.
            if (dest < 0) dest = count - 1 - (count - 1 - index) % 2;
            else if (dest >= count) dest = index % 2;
        }
        lv_group_focus_obj(lv_obj_get_child(body, std::clamp(dest, 0, count - 1)));
        return true;
    }
    if (is_roster(mode)) return false;
    auto* control = s_context.default_focus ? *s_context.default_focus : nullptr;
    if (mode == TeamInteraction::Commands && control)
    {
        auto* actions = static_cast<lv_obj_t*>(lv_obj_get_user_data(body));
        if (left || right)
        {
            lv_group_focus_obj(control);
            bool open = right;
            lv_obj_send_event(control, LV_EVENT_VALUE_CHANGED, &open);
            return true;
        }
        if (lv_obj_has_flag(actions, LV_OBJ_FLAG_HIDDEN) &&
            ((key >= '1' && key <= '3') || (down && target == control)))
        {
            bool open = true;
            lv_obj_send_event(control, LV_EVENT_VALUE_CHANGED, &open);
        }
    }
    if (key >= '1' && key <= '3')
    {
        // Number keys only move focus. Disabled actions and confirmations
        // keep the original button callbacks and permission checks.
        auto* actions = static_cast<lv_obj_t*>(lv_obj_get_user_data(body));
        const auto index = key - '1';
        if (actions && index < lv_obj_get_child_count(actions))
        {
            auto* button = lv_obj_get_child(actions, index);
            if (!lv_obj_has_state(button, LV_STATE_DISABLED)) lv_group_focus_obj(button);
        }
        return true;
    }
    if (up || down)
    {
        if (up) lv_group_focus_prev(s_group);
        else lv_group_focus_next(s_group);
        return true;
    }
    if ((left || right) && control && lv_obj_get_parent(control) == body)
    {
        lv_group_focus_obj(control);
        bool second = right;
        lv_obj_send_event(control, LV_EVENT_VALUE_CHANGED, &second);
        return true;
    }
    if (left || right || previous || next)
    {
        const auto step = lv_obj_get_content_height(body) / 2;
        lv_obj_scroll_to_y(body, lv_obj_get_scroll_y(body) + (previous || left ? -step : step), LV_ANIM_OFF);
        return true;
    }
    return false;
}

void root_key_event_cb(lv_event_t* e)
{
    uint32_t key = lv_event_get_key(e);
    if (interaction_key(lv_event_get_target_obj(e), key))
    {
        lv_event_stop_bubbling(e);
        lv_event_stop_processing(e);
        return;
    }
    if (lv_event_get_target_obj(e) == s_context.body &&
        (key == 'w' || key == 'W' || key == 's' || key == 'S'))
    {
        const lv_coord_t step = lv_obj_get_content_height(s_context.body) / 3;
        lv_obj_scroll_by(s_context.body, 0,
                         key == 'w' || key == 'W' ? step : -step, LV_ANIM_OFF);
        lv_event_stop_processing(e);
        return;
    }
    if (key != LV_KEY_BACKSPACE && key != LV_KEY_ESC)
    {
        return;
    }
    if (back_button())
    {
        lv_obj_send_event(back_button(), LV_EVENT_CLICKED, nullptr);
    }
}

void body_focus_event_cb(lv_event_t* e)
{
    const auto mode = s_context.interaction;
    if (s_group && mode != TeamInteraction::Native)
    {
        auto* target = lv_event_get_target_obj(e);
        // Own the arrow keys while a custom control has focus so the generic
        // Pager list router cannot turn a two-column step into a single step.
        lv_group_set_editing(s_group, target != back_button());
        auto* body = s_context.body;
        if (!is_roster(mode) || lv_obj_get_parent(target) != body) return;
        if (mode == TeamInteraction::Preview)
        {
            for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i)
            {
                auto* row = lv_obj_get_child(body, i);
                if (lv_obj_get_child_count(row) < 2) continue;
                auto* info = lv_obj_get_child_by_type(row, -1, &lv_label_class);
                if (row == target)
                {
                    const auto* font = lv_obj_get_style_text_font(info, LV_PART_MAIN);
                    lv_obj_set_height(info, lv_font_get_line_height(font));
                    lv_obj_remove_flag(info, LV_OBJ_FLAG_HIDDEN);
                }
                else if (!lv_obj_has_flag(info, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(info, LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (mode == TeamInteraction::Tiles)
        {
            lv_obj_update_layout(body);
            const auto index = lv_obj_get_index(target);
            lv_obj_scroll_to_y(body, lv_obj_get_y(lv_obj_get_child(body, index - index % 4)), LV_ANIM_OFF);
        }
        else fit_roster(target, mode);
        return;
    }
    // Keep the shared keyboard router from turning reading arrows into footer
    // selection. Tab still leaves this viewport for ordinary action controls.
    if (s_group && lv_event_get_code(e) == LV_EVENT_FOCUSED)
        lv_group_set_editing(s_group, lv_event_get_target_obj(e) == s_context.body);
}

void group_clear_all(lv_group_t* group)
{
    if (!group)
    {
        return;
    }
    lv_group_remove_all_objs(group);
}

void add_if(lv_obj_t* obj)
{
    if (obj && s_group)
    {
        lv_group_add_obj(s_group, obj);
        lv_obj_remove_event_cb(obj, root_key_event_cb);
        lv_obj_add_event_cb(obj, root_key_event_cb, LV_EVENT_KEY, nullptr);
        lv_obj_remove_event_cb(obj, body_focus_event_cb);
        lv_obj_add_event_cb(obj, body_focus_event_cb, LV_EVENT_FOCUSED, nullptr);
    }
}
} // namespace

void init_team_input(const TeamPageInputContext& context)
{
    if (!::app_g)
    {
        return;
    }

    s_group = ::app_g;
    set_default_group(s_group);
    refresh_team_input(context);

    if (context.root)
    {
        lv_obj_add_event_cb(context.root, root_key_event_cb, LV_EVENT_KEY, nullptr);
    }
}

void refresh_team_input(const TeamPageInputContext& context)
{
    s_context = {context.body, context.top_bar, context.default_focus, context.interaction};
    if (!s_group)
    {
        return;
    }
    group_clear_all(s_group);

    if (back_button())
    {
        add_if(back_button());
    }

    if (context.root) lv_obj_update_layout(context.root);
    const bool needs_viewport = s_context.interaction == TeamInteraction::Native ||
                                !context.focusables || context.focusables->empty();
    const bool scrollable_body = needs_viewport && s_context.body &&
                                 (lv_obj_get_scroll_bottom(s_context.body) > 0 ||
                                  lv_obj_get_scroll_y(s_context.body) > 0);
    if (scrollable_body)
    {
        add_if(s_context.body);
    }

    if (context.focusables)
    {
        for (lv_obj_t* obj : *context.focusables)
        {
            add_if(obj);
        }
    }

    if (scrollable_body)
    {
        lv_group_focus_obj(s_context.body);
    }
    else if (s_context.default_focus && *s_context.default_focus)
    {
        lv_group_focus_obj(*s_context.default_focus);
    }
}

void cleanup_team_input()
{
    group_clear_all(s_group);
    s_group = nullptr;
    s_context = {};
}

} // namespace ui
} // namespace team
