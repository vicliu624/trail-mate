#pragma once

#include "ui/menu/menu_profile.h"
#include "ui/theme/design_style.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ui::menu_layout::appearance
{
// The focus panel is reserved padding on the scrollable grid. It paints
// in viewport coordinates, shares the original swipe target and cannot take
// focus. The fixed bars and the dashboard keep their full hit areas.
inline int reserve(const skin::Launcher& settings, int width, int columns)
{
    if (!settings.panel) return 0;
    const int minimum = settings.art >= 2 ? 106 : 76;
    const int size = std::max(minimum, width * settings.percent / 100);
    return width - size >= columns * 54 ? size : 0;
}

inline int gap(skin::Layout plan, const skin::Launcher& settings)
{
    return settings.decoration == 2 && !(plan.columns() & 1)
               ? std::max<int>(6, plan.gap())
               : plan.gap();
}

inline bool panel_area(lv_obj_t* grid, const skin::Launcher& settings, lv_area_t& area)
{
    const auto& profile = menu_profile::current();
    const int width = lv_obj_get_width(grid);
    const auto plan = skin::layout(skin::Route::Dashboard);
    const int available = width - profile.grid_pad_left - profile.grid_pad_right -
                          (plan.columns() - 1) * gap(plan, settings);
    const int size = reserve(settings, available, plan.columns());
    if (!size || plan.native()) return false;
    lv_obj_get_coords(grid, &area);
    if (settings.panel == 1)
    {
        area.x1 += profile.grid_pad_left;
        area.x2 = area.x1 + size - 5;
    }
    else
    {
        area.x2 -= profile.grid_pad_right;
        area.x1 = area.x2 - size + 5;
    }
    return true;
}

inline void focus_changed(lv_obj_t* button)
{
    const auto* design = skin::design();
    if (!design || !button) return;
    auto* grid = lv_obj_get_parent(button);
    lv_area_t area;
    if (grid && panel_area(grid, design->launcher, area)) lv_obj_invalidate_area(grid, &area);
}

inline void bar(lv_layer_t* layer, int x, int y, int w, int h, lv_color_t color)
{
    const lv_area_t area{x, y, x + w - 1, y + h - 1};
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    lv_draw_rect(layer, &dsc, &area);
}

inline void ornament(lv_layer_t* layer, const lv_area_t& card, const skin::Design& style)
{
    const auto ink = skin::pigment(style.focus.ink);
    const int x = card.x1 + 2;
    const int y = card.y1 + 2;
    const int mid = (card.y1 + card.y2) / 2;
    if (style.launcher.decoration == 1)
    {
        for (int left : {x, card.x2 - 8})
        {
            const int side = left == x ? left : left + 5;
            for (int top : {y, card.y2 - 8})
            {
                bar(layer, left, top == y ? top : top + 5, 7, 2, ink);
                bar(layer, side, top, 2, 7, ink);
            }
        }
    }
    else if (style.launcher.decoration == 2)
    {
        // Bookmark with a split tip, inset from the touch target's edge.
        bar(layer, x + 2, y, 6, 7, ink);
        bar(layer, x + 2, y + 7, 2, 2, ink);
        bar(layer, x + 6, y + 7, 2, 2, ink);
    }
    else if (style.launcher.decoration == 3)
    {
        for (int step = 0; step < 4; ++step)
            bar(layer, x + 2 + step * 2, mid - 4 + step, 2, 9 - step * 2, ink);
    }
}

inline void artwork(lv_layer_t* layer, const void* src, int w, int h, int cx, int cy, int width, int height, bool scalable)
{
    if (!src || w < 1 || h < 1 || width < 1 || height < 1) return;
    if (!scalable && (width < w || height < h)) return;
    const int scale = scalable ? std::min({512, width * 256 / w, height * 256 / h}) : 256;
    const int x = cx - w * scale / 512;
    const int y = cy - h * scale / 512;
    const lv_area_t area{x, y, x + w - 1, y + h - 1};
    lv_draw_image_dsc_t image;
    lv_draw_image_dsc_init(&image);
    image.src = src;
    image.scale_x = image.scale_y = scale;
    lv_draw_image(layer, &image, &area);
}

inline void detail(lv_layer_t* layer, const lv_area_t& area, const skin::Design& design,
                   lv_obj_t* icon, const lv_image_dsc_t* source, lv_obj_t* title, unsigned position, unsigned total)
{
    const auto& panel = design.panel;
    const auto& settings = design.launcher;
    const auto& profile = menu_profile::current();
    const int width = lv_area_get_width(&area);
    const int height = lv_area_get_height(&area);
    const int cx = (area.x1 + area.x2 + 1) / 2;
    const int cy = (area.y1 + area.y2 + 1) / 2;
    const auto ink = skin::pigment(panel.ink);
    const auto stroke = skin::pigment(panel.stroke);
    lv_draw_rect_dsc_t frame;
    lv_draw_rect_dsc_init(&frame);
    frame.bg_color = skin::pigment(panel.fill);
    frame.radius = panel.radius;
    frame.border_color = stroke;
    frame.border_width = panel.width;
    frame.border_side = static_cast<lv_border_side_t>(panel.sides);
    lv_draw_rect(layer, &frame, &area);

    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.font = profile.card_label_font;
    label.align = LV_TEXT_ALIGN_CENTER;
    label.color = ink;
    const int line = lv_font_get_line_height(label.font);
    const int inset = 6 + panel.width;
    char counter[16];
    std::snprintf(counter, sizeof(counter), "%02u / %02u", position, total);
    label.text = counter;
    label.text_local = 1;
    lv_area_t text{area.x1 + inset, area.y1 + inset, area.x2 - inset, area.y1 + inset + line - 1};
    lv_draw_label(layer, &label, &text);

    const int end = area.y2 - inset;
    if (settings.meter)
    {
        constexpr int segments = 10;
        const int step = lv_area_get_width(&text) / segments;
        for (int i = 0; i < segments; ++i)
            bar(layer, cx - step * 5 + i * step, end - 3, step - 2, 4,
                i * total < position * segments ? ink : stroke);
    }
    const int bottom = end - (settings.meter ? 9 : 0);
    if (title)
    {
        label.text_local = 0;
        label.font = lv_obj_get_style_text_font(title, LV_PART_MAIN);
        label.text = lv_label_get_text(title);
        lv_point_t size;
        lv_text_get_size(&size, label.text, label.font, 0, 0, lv_area_get_width(&text), LV_TEXT_FLAG_NONE);
        const int lines = std::min<int>(size.y, 2 * lv_font_get_line_height(label.font));
        text.y1 = settings.art ? bottom - lines + 1 : cy - lines / 2;
        text.y2 = text.y1 + lines - 1;
        lv_draw_label(layer, &label, &text);
    }
    else
        text.y1 = bottom;
    const int top = area.y1 + inset + line + 2;
    const int space = std::max(0, text.y1 - top - 2);
    const int middle = top + space / 2;
    const int span = std::min({width - 10, space, height});
    // LVGL's width/height getters update CONTAIN scaling and invalidate the
    // image. During drawing use the catalog geometry and the resolved source.
    if (settings.art == 1 && icon && source)
        artwork(layer, lv_image_get_src(icon), source->header.w, source->header.h, cx, middle, span, span, true);
    else if (settings.art >= 2)
    {
        if (settings.art == 2 || !design.hero)
            artwork(layer, skin::launcher_logo(), 90, 59, cx, middle, width - 8, space, false);
        else
            artwork(layer, skin::launcher_art(), 64, 64, cx, middle, span, span, true);
    }
}

template <typename Item, size_t N>
void draw(lv_event_t* event, const Item (&items)[N], lv_group_t* group, lv_obj_t* caption)
{
    const auto* design = skin::design();
    if (!design || !group) return;
    auto* grid = lv_event_get_target_obj(event);
    auto* focused = lv_group_get_focused(group);
    auto* layer = lv_event_get_layer(event);
    const auto& settings = design->launcher;
    const auto plan = skin::layout(skin::Route::Dashboard);
    if (settings.decoration == 2 && !(plan.columns() & 1))
    {
        lv_area_t viewport;
        lv_obj_get_content_coords(grid, &viewport);
        const int mid = (viewport.x1 + viewport.x2 + 1) / 2;
        for (int x : {mid - 2, mid + 1})
            bar(layer, x, viewport.y1, 1, lv_area_get_height(&viewport), skin::pigment(design->panel.stroke));
    }
    if (settings.decoration && focused && lv_obj_get_parent(focused) == grid)
    {
        lv_area_t card;
        lv_obj_get_coords(focused, &card);
        ornament(layer, card, *design);
    }
    lv_area_t area;
    const auto& clip = layer->_clip_area;
    if (!panel_area(grid, settings, area) || clip.x2 < area.x1 || clip.x1 > area.x2 ||
        clip.y2 < area.y1 || clip.y1 > area.y2)
        return;
    const Item* current = nullptr;
    unsigned position = 0, total = 0;
    for (const auto& item : items)
    {
        if (!item.button || lv_obj_has_flag(item.button, LV_OBJ_FLAG_HIDDEN)) continue;
        ++total;
        if (item.button == focused || !current)
        {
            current = &item;
            position = total;
        }
    }
    if (current)
        detail(layer, area, *design, current->icon, current->app ? current->app->icon() : nullptr,
               current->button == focused && caption ? caption : current->label, position, total);
}
} // namespace ui::menu_layout::appearance
