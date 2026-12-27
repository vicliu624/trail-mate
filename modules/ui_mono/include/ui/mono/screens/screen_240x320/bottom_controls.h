#pragma once

#include "lvgl.h"
#include "ui/theme/selection.h"
#include <cstdint>

namespace ui::mono::screens::screen_240x320::bottom_controls
{

enum class Slot : uint8_t
{
    Back,
    Primary,
    Menu,
    Next,
    Left,
    Right,
};

inline lv_obj_t* create(lv_obj_t* parent, int height = 60, bool top = false)
{
    auto* bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bar, 240, height);
    lv_obj_set_pos(bar, 0, 320 - height);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_white(), LV_PART_MAIN);
    auto* rule = lv_obj_create(bar);
    lv_obj_set_user_data(bar, rule);
    lv_obj_remove_style_all(rule);
    lv_obj_remove_flag(rule, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(rule, 240, 2);
    if (top) lv_obj_align(rule, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(rule, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    return bar;
}

namespace detail
{

inline void colors(lv_obj_t* button, Slot slot, bool pressed)
{
    const bool inverse = pressed || slot == Slot::Primary || slot == Slot::Next;
    lv_obj_set_style_bg_color(button, inverse ? lv_color_black() : lv_color_white(), 0);
    lv_obj_set_style_text_color(static_cast<lv_obj_t*>(lv_obj_get_user_data(button)), inverse ? lv_color_white() : lv_color_black(), 0);
}

inline void paint(lv_event_t* event)
{
    auto* button = lv_event_get_target_obj(event);
    const auto slot = static_cast<Slot>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST ||
        code == LV_EVENT_FOCUSED || code == LV_EVENT_DEFOCUSED)
    {
        if (lv_obj_get_child_count(button)) colors(button, slot, code == LV_EVENT_PRESSED);
        return;
    }
    if (code != LV_EVENT_DRAW_MAIN_END) return;

    // Draw these small symbols on the pixel grid, independently of font packs.
    lv_area_t box{};
    lv_obj_get_coords(button, &box);
    const int mid = (box.y1 + box.y2) / 2;
    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_opa = LV_OPA_COVER;
    ink.bg_color = lv_obj_get_style_text_color(static_cast<lv_obj_t*>(lv_obj_get_user_data(button)), LV_PART_MAIN);
    auto stroke = [&](int x, int y, int width, int height)
    {
        lv_area_t area{x, y, x + width - 1, y + height - 1};
        lv_draw_rect(lv_event_get_layer(event), &ink, &area);
    };
    if (slot == Slot::Menu)
    {
        if (::ui::skin::console())
        {
            for (int i = 0; i < 5; ++i)
            {
                stroke(box.x1 + 5 + i, mid - 4 + i, 2, 2);
                stroke(box.x1 + 5 + i, mid + 4 - i, 2, 2);
            }
            stroke(box.x1 + 12, mid + 4, 7, 2);
        }
        else
        {
            for (int y = -5; y <= 5; y += 5) stroke(box.x1 + 6, mid + y, 14, 2);
        }
    }
    if (slot == Slot::Back || slot == Slot::Next)
    {
        const bool left = slot == Slot::Back;
        const int tip = left ? box.x1 + 5 : box.x2 - 7;
        stroke(left ? tip + 1 : tip - 10, mid, 13, 2);
        for (int i = 0; i < 6; ++i)
        {
            const int x = tip + (left ? i : -i);
            stroke(x, mid - i, 3, 1);
            stroke(x, mid + 1 + i, 3, 1);
        }
    }
    if (lv_obj_has_state(button, LV_STATE_FOCUSED))
        stroke((box.x1 + box.x2) / 2 - 12, mid + 11, 25, 2);
}

} // namespace detail

// Adopt an existing page button without replacing its label, action or group.
inline void place(lv_obj_t* bar, lv_obj_t* button, lv_obj_t* label, Slot slot)
{
    if (lv_obj_get_parent(button) != bar) lv_obj_set_parent(button, bar);
    lv_obj_remove_event_cb(button, detail::paint);
    lv_obj_remove_style_all(button);
    lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    const bool left = slot == Slot::Back || slot == Slot::Left;
    const bool right = slot == Slot::Menu || slot == Slot::Right;
    const int width = left || right ? 70 : 86;
    const int height = lv_obj_get_style_height(bar, LV_PART_MAIN);
    const int inset = height >= 52 ? (height - 44) / 2 : 2;
    lv_obj_set_pos(button, left ? 2 : right ? 168
                                            : 77,
                   inset);
    lv_obj_set_size(button, width, height >= 52 ? 44 : height - inset);
    lv_obj_set_style_radius(button, ::ui::skin::console() ? 0 : 10, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_user_data(button, label);
    const bool leading = slot == Slot::Back || slot == Slot::Menu;
    const bool trailing = slot == Slot::Next;
    lv_obj_set_width(label, width - (leading || trailing ? 22 : 4));
    lv_obj_set_height(label, 16);
    lv_obj_set_style_text_font(label, LV_FONT_DEFAULT, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_align(label, LV_ALIGN_CENTER, leading ? 9 : trailing ? -9
                                                                : 0,
                 0);
    detail::colors(button, slot, false);
    lv_obj_add_event_cb(button, detail::paint, LV_EVENT_ALL, reinterpret_cast<void*>(static_cast<uintptr_t>(slot)));
}

inline lv_obj_t* add(lv_obj_t* bar, Slot slot, const char* text, lv_event_cb_t clicked = nullptr,
                     void* data = nullptr, bool focusable = false)
{
    auto* button = lv_button_create(bar);
    if (!focusable)
    {
        lv_group_remove_obj(button);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    }
    auto* label = lv_label_create(button);
    lv_label_set_text(label, text);
    place(bar, button, label, slot);
    if (clicked) lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, data);
    return button;
}

} // namespace ui::mono::screens::screen_240x320::bottom_controls
