#pragma once
#include "ui/localization.h"
#include <cstdio>
#include <cstring>

// Both radio pages use a pair of existing, read-only displays. Selection lives
// in the LVGL objects, so it cannot leak across page changes or theme swaps.
namespace radio
{
// Prefix the localized value without allocating a formatted string on every
// timer tick. Fall back to the complete translation if a prefix would truncate it.
inline void label_with_prefix(lv_obj_t* label, const char* prefix, const char* value)
{
    char text[48];
    const auto n = std::snprintf(text, sizeof(text), "%s  %s", prefix, value);
    const auto* next = n >= 0 && size_t(n) < sizeof(text) ? text : value;
    if (std::strcmp(lv_label_get_text(label), next)) ::ui::i18n::set_label_text_raw(label, next);
}

inline void radio_place(lv_obj_t* object, int x, int y, int width, int height)
{
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
}

inline void bind_readouts(lv_group_t* group, lv_obj_t* primary, lv_obj_t* level, lv_event_cb_t callback)
{
    for (auto* item : {primary, level})
    {
        lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
        // Layout may change on selection. Wait until the pointer is released.
        lv_obj_clear_flag(item, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(item, callback, LV_EVENT_FOCUSED, nullptr);
        lv_obj_add_event_cb(item, callback, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(item, callback, LV_EVENT_KEY, nullptr);
        lv_obj_set_style_outline_width(item, 2, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_pad(item, 1, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_color(item, lv_color_hex(0xC98118), LV_STATE_FOCUSED);
        lv_obj_set_style_bg_color(item, lv_color_hex(0xEBA341), LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(item, LV_OPA_20, LV_STATE_CHECKED);
        if (group) lv_group_add_obj(group, item);
    }
    if (group) lv_group_focus_obj(primary);
    else lv_obj_send_event(primary, LV_EVENT_FOCUSED, nullptr);
}

// The action pointer is only a focus destination. Never dispatch a click,
// receive request or PTT event while browsing the readouts.
inline bool navigate_readouts(lv_event_t* event, int mode, char shortcut, lv_obj_t* primary,
                              lv_obj_t* level, lv_obj_t* action, lv_event_cb_t fallback)
{
    auto* target = lv_event_get_current_target_obj(event);
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_FOCUSED)
    {
        lv_obj_set_state(primary, LV_STATE_CHECKED, target == primary);
        lv_obj_set_state(level, LV_STATE_CHECKED, target == level);
        return true;
    }
    if (code == LV_EVENT_KEY)
    {
        const auto key = lv_event_get_key(event);
        if (key == LV_KEY_LEFT || (mode == 1 && (key == unsigned(shortcut) || key == unsigned(shortcut - 'a' + 'A'))) ||
            (mode == 3 && key == '1') || ((key == LV_KEY_ESC || key == LV_KEY_BACKSPACE) && target == level))
            target = primary;
        else if (key == LV_KEY_RIGHT || (mode == 1 && (key == 'v' || key == 'V')) || (mode == 3 && key == '2'))
            target = level;
        else if (mode == 3 && key == '3' && !lv_obj_has_state(action, LV_STATE_DISABLED))
            target = action;
        else
        {
            fallback(event);
            return false;
        }
        lv_event_stop_bubbling(event);
        lv_event_stop_processing(event);
    }
    if (lv_obj_get_group(target)) lv_group_focus_obj(target);
    else if (target != action) lv_obj_send_event(target, LV_EVENT_FOCUSED, nullptr);
    return false;
}
} // namespace radio
