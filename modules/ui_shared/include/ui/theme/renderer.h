#pragma once

#include "lvgl.h"
#include "ui/theme/presentation.h"

// Adapt LVGL's transient draw descriptors. There is one renderer for the entire
// display, including the top layer. No extra styles are attached to widgets.
// Native preserves the original descriptors, including third-party widgets.
namespace ui::skin
{
inline lv_color_t color(Rgb rgb)
{
    return lv_color_make(rgb.r, rgb.g, rgb.b);
}

#if defined(TRAIL_MATE_THEME_RUNTIME)
const Palette* native_palette();
#else
inline constexpr const Palette* native_palette()
{
    return nullptr;
}
#endif

// The native widgets still use ui_theme.h values and equivalent literal
// colors. Translate only these tokens. Leave arbitrary raster data, opacity,
// gradients, radii, borders and state handling under the native widget.
inline void native_color(const Palette& p, lv_color_t& value, bool foreground = false)
{
    switch ((uint32_t(value.red) << 16) | (uint32_t(value.green) << 8) | value.blue)
    {
    case 0xFFF3DF:
        value = color(p.canvas);
        break;
    case 0xFFF7E9:
        value = color(p.panel);
        break;
    case 0xEBA341:
        value = color(foreground ? p.warning : p.selected);
        break;
    case 0xD9B06A:
        value = color(p.rule);
        break;
    case 0x3A2A1A:
        value = color(p.ink);
        break;
    case 0x6A5646:
        value = color(p.muted);
        break;
    case 0x5BAF4A:
        value = color(p.accent);
        break;
    case 0xCC0000:
        value = color(p.error);
        break;
    case 0x2F6FD6:
        value = color(p.link);
        break;
    default:
        break;
    }
}

// Existing pages use both semantic styles and literal colors. Preserve the
// red/amber/cyan/green status channels even on the legacy pages.
inline Rgb foreground(const Palette& p, lv_color_t original)
{
    const int r = original.red;
    const int g = original.green;
    const int b = original.blue;
    if (r > g + 65 && r > b + 45)
        return g < 105 ? p.error : p.warning;
    if (b > r + 35 && b > g + 15)
        return p.link;
    if (g > r + 25 && g > b + 10)
        return p.accent;
    if (g >= 80 && g < 202)
        return p.muted;
    return p.ink;
}

inline void console_rect(const Palette& p, bool paper, lv_obj_t* obj, lv_part_t part,
                         lv_draw_rect_dsc_t& dsc)
{
    if (dsc.radius != LV_RADIUS_CIRCLE)
        dsc.radius = 0;
    dsc.shadow_opa = LV_OPA_TRANSP;
    if (paper)
        return;

    const auto state = lv_obj_get_state(obj);
    const bool active = (state & (LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY | LV_STATE_PRESSED | LV_STATE_CHECKED)) != 0;
    if (dsc.bg_opa > LV_OPA_MIN)
    {
        const auto bg = dsc.bg_color;
        dsc.bg_grad.dir = LV_GRAD_DIR_NONE;
        // Keep sliders, progress fills, cursors and scrollbars distinct.
        if (part == LV_PART_INDICATOR || part == LV_PART_CURSOR || part == LV_PART_KNOB ||
            part == LV_PART_SCROLLBAR)
            dsc.bg_color = color(part == LV_PART_KNOB ? p.ink : p.accent);
        else if (active || (bg.red > 185 && bg.green < 190 && bg.blue < 125))
            dsc.bg_color = color(p.selected);
        else if (bg.green >= 240 && bg.green < 246)
            dsc.bg_color = color(p.canvas);
        else
            dsc.bg_color = color(p.panel);
    }
    dsc.border_color = color(active ? p.accent : p.rule);
    dsc.outline_color = color(p.accent);
    if (active && part == LV_PART_MAIN && dsc.bg_opa >= LV_OPA_MAX && dsc.border_width == 0)
    {
        dsc.border_width = 1;
        dsc.border_side = LV_BORDER_SIDE_FULL;
        dsc.border_opa = LV_OPA_COVER;
    }
}

inline void console_label(const Palette& p, lv_draw_label_dsc_t& dsc)
{
    if (dsc.opa > LV_OPA_MIN)
    {
        dsc.color = color(foreground(p, dsc.color));
        dsc.sel_color = color(p.canvas);
        dsc.sel_bg_color = color(p.accent);
    }
}
} // namespace ui::skin
