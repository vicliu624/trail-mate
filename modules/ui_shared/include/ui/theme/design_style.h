#pragma once

#include "ui/theme/data_color.h"
#include "ui/theme/design.h"
#include "ui/theme/renderer.h"

namespace ui::skin
{
// Colors in a signed recipe are validated indices, never LVGL style pointers.
inline lv_color_t pigment(uint8_t index)
{
    if (index < 10)
    {
        static_assert(sizeof(Palette) == 30);
        const auto* p = data_palette();
        if (!p) return lv_color_black();
        Rgb rgb;
        std::memcpy(&rgb, reinterpret_cast<const uint8_t*>(p) + 3 * index, 3);
        return color(rgb);
    }
    const auto* recipe = design();
    if (!recipe || index >= 14) return lv_color_black();
    const auto* c = recipe->colors[index - 10];
    return lv_color_make(c[0], c[1], c[2]);
}

inline void style_surface(lv_style_t* style, const Surface& s)
{
    lv_style_set_bg_color(style, pigment(s.fill));
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_text_color(style, pigment(s.ink));
    lv_style_set_border_color(style, pigment(s.stroke));
    lv_style_set_border_width(style, s.width);
    lv_style_set_border_side(style, static_cast<lv_border_side_t>(s.sides));
    lv_style_set_radius(style, s.radius);
}

inline void style_surface(lv_obj_t* obj, const Surface& s, lv_style_selector_t selector = 0)
{
    mark_data_color(obj);
    lv_obj_set_style_bg_color(obj, pigment(s.fill), selector);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, selector);
    lv_obj_set_style_text_color(obj, pigment(s.ink), selector);
    lv_obj_set_style_border_color(obj, pigment(s.stroke), selector);
    lv_obj_set_style_border_width(obj, s.width, selector);
    lv_obj_set_style_border_side(obj, static_cast<lv_border_side_t>(s.sides), selector);
    lv_obj_set_style_radius(obj, s.radius, selector);
}

// Role bits are scoped to the specific objects marked by the page adapter.
// They do not allocate a style, keep an object alive or intercept events.
constexpr auto kCard = LV_OBJ_FLAG_USER_2;
constexpr auto kBar = LV_OBJ_FLAG_USER_1;
constexpr auto kMap = static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_USER_1 | LV_OBJ_FLAG_USER_2);
constexpr auto kHeader = static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_USER_1 | LV_OBJ_FLAG_USER_3);
constexpr auto kInputPanel = static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_USER_2 | LV_OBJ_FLAG_USER_3);
inline void mark_input_panel(lv_obj_t* obj)
{
    if (obj && design()) lv_obj_add_flag(obj, kInputPanel);
}
inline void mark_card(lv_obj_t* obj)
{
    if (design()) lv_obj_add_flag(obj, kCard);
}
inline void mark_bar(lv_obj_t* obj)
{
    if (design()) lv_obj_add_flag(obj, kBar);
}
inline void mark_map(lv_obj_t* obj)
{
    if (design()) lv_obj_add_flag(obj, kMap);
}
inline void mark_header(lv_obj_t* obj)
{
    if (design()) lv_obj_add_flag(obj, kHeader);
}

inline const Surface* role_surface(const Design& d, lv_obj_t* obj)
{
    const Surface* fallback = nullptr;
    for (unsigned level = 0; obj && level < 3; ++level, obj = lv_obj_get_parent(obj))
    {
        if (lv_obj_has_flag(obj, kDataColor)) return nullptr;
        // Modal and viewport roots receive keys on behalf of their content.
        // Their focus must never invert an entire page behind nested labels.
        if (lv_obj_has_flag(obj, kInputPanel)) return &d.panel;
        if (lv_obj_has_flag(obj, kHeader)) return &d.header;
        if (lv_obj_has_flag(obj, kMap)) return &d.map;
        if (lv_obj_has_flag(obj, kBar)) return &d.bar;
        const bool card = lv_obj_has_flag(obj, kCard);
        const bool label = lv_obj_check_type(obj, &lv_label_class);
        if (!label)
        {
            const auto state = lv_obj_get_state(obj);
            if (state & LV_STATE_PRESSED) return &d.pressed;
            if (state & (LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY | LV_STATE_CHECKED)) return &d.focus;
            if (card) return &d.card;
            // A normal button inherits the nearest marked toolbar. A press
            // or focus on the button still takes priority over that toolbar.
            if (lv_obj_check_type(obj, &lv_button_class)) fallback = &d.panel;
        }
    }
    return fallback;
}

inline void design_rect(const Design& d, lv_obj_t* obj, lv_part_t part, lv_draw_rect_dsc_t& rect)
{
    if (part != LV_PART_MAIN)
    {
        if (part == LV_PART_INDICATOR || part == LV_PART_CURSOR || part == LV_PART_SCROLLBAR || part == LV_PART_KNOB)
            rect.bg_color = pigment(part == LV_PART_KNOB ? 4 : 6);
        return;
    }
    if (rect.bg_opa <= LV_OPA_MIN && !rect.border_width) return;
    const auto* role = role_surface(d, obj);
    const auto& s = role ? *role : d.panel;
    // A keyboard outline or pressed shadow must not restore a frame that
    // the author removed. Keep unrelated controls' focus affordances intact.
    if ((!s.width || !s.sides) && lv_obj_has_flag(obj, kCard) && lv_obj_check_type(obj, &lv_button_class))
    {
        rect.outline_width = rect.shadow_width = 0;
        rect.outline_opa = rect.shadow_opa = LV_OPA_TRANSP;
    }
    if (rect.bg_opa > LV_OPA_MIN)
    {
        rect.bg_grad.dir = LV_GRAD_DIR_NONE;
        rect.bg_color = !role && !lv_obj_get_parent(obj) ? pigment(0) : pigment(s.fill);
    }
    rect.border_color = pigment(s.stroke);
    rect.outline_color = pigment(d.focus.stroke);
    if (rect.radius != LV_RADIUS_CIRCLE && (role || rect.radius)) rect.radius = s.radius;
    if (role || rect.border_width)
    {
        rect.border_side = static_cast<lv_border_side_t>(s.sides);
        rect.border_width = s.width;
        rect.border_opa = s.width ? LV_OPA_COVER : LV_OPA_TRANSP;
    }
}

inline void design_label(const Design& d, const Palette& p, lv_obj_t* obj, lv_draw_label_dsc_t& label)
{
    if (label.opa <= LV_OPA_MIN) return;
    const auto* role = role_surface(d, obj);
    const auto semantic = foreground(p, label.color);
    const bool alert = (label.color.red > label.color.green + 65 && label.color.red > label.color.blue + 45);
    label.color = role && !alert ? pigment(role->ink) : color(semantic);
    label.sel_color = pigment(d.focus.ink);
    label.sel_bg_color = pigment(d.focus.fill);
}
} // namespace ui::skin
