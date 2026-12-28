#pragma once

#include "ui/menu/menu_profile.h"
#include "ui/theme/design_style.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ui::menu_layout::appearance
{
// The caption and clock are existing objects. A horizontal strip can move
// them out of the scrolling area and omit redundant per-icon labels.
struct Band
{
    int top, height, title, clock;
};

inline Band rail_band(const skin::Design* recipe)
{
    if (!recipe || recipe->launcher.panel < 3) return {};
    const auto& profile = menu_profile::current();
    const int top = profile.variant == menu_profile::LayoutVariant::CompactGrid ? profile.top_bar_height : profile.grid_top_offset;
    int available = lv_display_get_vertical_resolution(nullptr) - top;
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    if (profile.show_node_id) available -= profile.top_bar_height;
#endif
    const int header = std::max(64, available * recipe->launcher.percent / 100);
    const bool above = recipe->launcher.panel == 3;
    const int title_height = lv_font_get_line_height(profile.desc_font) + 8;
    const int height = available - header - title_height;
    const int title = top + (above ? header : header + height);
    return {top + header + (above ? title_height : 0), height, title, top + header / 2};
}

// The focus panel is reserved padding on the scrollable grid. It paints
// in viewport coordinates, shares the original swipe target and cannot take
// focus. The fixed bars and the dashboard keep their full hit areas.
inline int reserve(const skin::Launcher& settings, int width, int columns)
{
    if (!settings.panel || settings.panel > 2) return 0;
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

// Compute the visible index from the flex tracks. The catalog can hide apps
// at runtime, so a child index is not necessarily a navigation index.
inline int key_step(skin::Layout plan, lv_obj_t* button, uint32_t key, int count)
{
    lv_obj_update_layout(button);
    const auto* grid = lv_obj_get_parent(button);
    const int col = lv_obj_get_x(button) / std::max(1, int(lv_obj_get_width(button) + lv_obj_get_style_pad_column(grid, LV_PART_MAIN)));
    const int row = lv_obj_get_y(button) / std::max(1, int(lv_obj_get_height(button) + plan.gap()));
    const int index = plan.rail() ? col : row * plan.columns() + col;
    const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    const bool backward = key == LV_KEY_UP || key == LV_KEY_LEFT;
    if (key == LV_KEY_LEFT && (!index || (plan.pages() && !col))) return 0;
    const int stride = horizontal ? (plan.list() ? plan.rows() : 1) : plan.columns();
    if (plan.pages() && !horizontal)
    {
        // Stay in the same column even when the last page has a short row.
        const int last_row = (count - 1 - col) / stride;
        if (backward) return row ? -stride : last_row * stride;
        return row < last_row ? stride : -row * stride;
    }
    if (backward) return index ? -std::min(index, stride) : -1;
    return index < count - 1 ? std::min(count - 1 - index, stride) : 1;
}

inline void focus_changed(lv_obj_t* button)
{
    const auto* design = skin::design();
    if (!design || !button) return;
    auto* grid = lv_obj_get_parent(button);
    const auto plan = skin::layout(skin::Route::Dashboard);
    if (grid && (plan.rail() || plan.list() || plan.pages()))
    {
        lv_obj_update_layout(grid);
        if (plan.rail() && design->launcher.meter)
        {
            lv_area_t meter;
            lv_obj_get_coords(grid, &meter);
            meter.y1 = meter.y2 - 24;
            lv_obj_invalidate_area(grid, &meter);
        }
        if (plan.pages())
        {
            const int span = (lv_obj_get_height(button) + plan.gap()) * plan.rows();
            if (span <= 0) return;
            const int top = lv_obj_get_y(button) / span * span;
            // The last page may have fewer rows. Snap its first row to
            // the same origin without allocating placeholder buttons.
            lv_obj_scroll_by(grid, 0, lv_obj_get_scroll_y(grid) - top, LV_ANIM_OFF);
        }
        else
            lv_obj_scroll_to_view(button, LV_ANIM_OFF);
        return;
    }
    lv_area_t area;
    if (grid && panel_area(grid, design->launcher, area)) lv_obj_invalidate_area(grid, &area);
}

// A fling can move the entire focused control out of view. Align the track
// and move focus onto the newly visible controls without activating an app.
inline void settle(lv_obj_t* grid, lv_group_t* group)
{
    auto* button = group ? lv_group_get_focused(group) : nullptr;
    if (!button || lv_obj_get_parent(button) != grid) return;
    const auto plan = skin::layout(skin::Route::Dashboard);
    const bool rail = plan.rail();
    const int stride = (rail ? lv_obj_get_width(button) : lv_obj_get_height(button)) + plan.gap();
    const int extent = plan.pages() ? stride * plan.rows() : stride;
    if (extent <= 0) return;
    const int offset = rail ? lv_obj_get_scroll_x(grid) : lv_obj_get_scroll_y(grid);
    const int aligned = std::max(0, (offset + extent / 2) / extent) * extent;
    if (offset != aligned)
    {
        if (rail) lv_obj_scroll_to_x(grid, aligned, LV_ANIM_OFF);
        else if (plan.pages()) lv_obj_scroll_by(grid, 0, offset - aligned, LV_ANIM_OFF);
        else lv_obj_scroll_to_y(grid, aligned, LV_ANIM_OFF);
    }
    const int origin = rail ? lv_obj_get_scroll_x(grid) : lv_obj_get_scroll_y(grid);
    const int end = origin + stride * (rail ? plan.columns() : plan.rows());
    const int pos = rail ? lv_obj_get_x(button) : lv_obj_get_y(button);
    if (pos >= origin && pos < end) return;
    const auto n = lv_obj_get_child_count(grid);
    for (unsigned i = 0; i < n; ++i)
    {
        auto* next = lv_obj_get_child(grid, i);
        if (lv_obj_has_flag(next, LV_OBJ_FLAG_HIDDEN)) continue;
        const int at = rail ? lv_obj_get_x(next) : lv_obj_get_y(next);
        if (at >= origin && at < end)
        {
            lv_group_focus_obj(next);
            return;
        }
    }
}

inline void bar(lv_layer_t* layer, int x, int y, int w, int h, lv_color_t color)
{
    const lv_area_t area{x, y, x + w - 1, y + h - 1};
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    lv_draw_rect(layer, &dsc, &area);
}

inline void title_arrows(lv_event_t* event)
{
    auto* grid = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    auto* label = lv_event_get_target_obj(event);
    if (!grid || !lv_obj_is_valid(grid)) return;
    lv_area_t area;
    lv_obj_get_coords(label, &area);
    const int mid = (area.y1 + area.y2) / 2;
    const auto ink = lv_obj_get_style_text_color(label, LV_PART_MAIN);
    auto* layer = lv_event_get_layer(event);
    const bool left = lv_obj_get_scroll_x(grid) > 0;
    const bool right = lv_obj_get_scroll_right(grid) > 0;
    for (int i = 0; i < 5; ++i)
    {
        if (left) bar(layer, area.x1 + 7 + i * 2, mid - i, 2, 2 * i + 1, ink);
        if (right) bar(layer, area.x2 - 8 - i * 2, mid - i, 2, 2 * i + 1, ink);
    }
}

inline void progress(lv_layer_t* layer, lv_obj_t* grid, lv_obj_t* button, skin::Layout plan,
                     const skin::Design& style, unsigned position, unsigned total)
{
    const unsigned span = plan.columns() * plan.rows();
    if (!span || total <= span) return;
    lv_area_t area;
    if (plan.list())
    {
        lv_obj_get_coords(button, &area);
        const auto* font = menu_profile::current().card_label_font;
        const int line = lv_font_get_line_height(font);
        const int top = (area.y1 + area.y2 + 1 - line) / 2;
        const lv_area_t text{area.x2 - 61, top, area.x2 - 8, top + line - 1};
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.font = font;
        label.align = LV_TEXT_ALIGN_RIGHT;
        label.color = skin::pigment(lv_obj_has_state(button, LV_STATE_PRESSED) ? style.pressed.ink : style.focus.ink);
        char count[12];
        std::snprintf(count, sizeof(count), "%02u/%02u", unsigned(uint8_t(position)), unsigned(uint8_t(total)));
        label.text = count;
        label.text_local = 1;
        lv_draw_label(layer, &label, &text);
        return;
    }
    lv_obj_get_coords(grid, &area);
    const auto ink = skin::pigment(style.panel.ink);
    const int count = plan.rail() ? total : (total + span - 1) / span;
    const int selected = plan.rail() ? position - 1 : (position - 1) / span;
    const int length = plan.rail() ? lv_area_get_width(&area) : lv_area_get_height(&area);
    const int step = std::min(10, (length - 12) / count);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    // A separate softkey bar already reserves the bottom of the display.
    // Use the space below the focused tile, clear of its caption.
    constexpr int meter_offset = 5;
#else
    constexpr int meter_offset = 18;
#endif
    for (int i = 0; i < count; ++i)
    {
        const int offset = (length - (count - 1) * step) / 2 + i * step;
        const int half = i == selected ? 4 : 1;
        if (plan.rail()) bar(layer, area.x1 + offset - half, area.y2 - meter_offset, 2 * half + 1, 3, ink);
        else bar(layer, area.x2 - 3, area.y1 + offset - half, 3, 2 * half + 1, ink);
    }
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
    if (settings.panel >= 3)
    {
        lv_area_t bounds;
        lv_obj_get_coords(grid, &bounds);
        bar(layer, bounds.x1 + 4, bounds.y1, lv_area_get_width(&bounds) - 8, 1, skin::pigment(design->panel.stroke));
    }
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
    const bool meter = settings.meter && (plan.rail() || plan.list() || plan.pages());
    if (!meter && (!panel_area(grid, settings, area) || clip.x2 < area.x1 || clip.x1 > area.x2 ||
                   clip.y2 < area.y1 || clip.y1 > area.y2))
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
    if (current && meter)
        progress(layer, grid, current->button, plan, *design, position, total);
    else if (current)
        detail(layer, area, *design, current->icon, current->app ? current->app->icon() : nullptr,
               current->button == focused && caption ? caption : current->label, position, total);
}
} // namespace ui::menu_layout::appearance
