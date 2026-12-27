// The page owns selection and the current GNSS snapshot. Draw one focusable
// surface instead of allocating a label, a tag and two objects per satellite.
// This file is included in gnss_skyplot_page_runtime.cpp's private namespace.
namespace sky_view
{
enum Mode : uint8_t
{
    Inspect = 1,
    Scope,
    Signals
};

struct View
{
    int w, h, cx, cy, radius, step, rows;
    uint8_t mode;

    explicit View(lv_obj_t* obj)
    {
        mode = s_page_state->interaction;
        if (s_ui.status_overlay_visible)
            mode = mode == Signals ? Scope : Signals;
        w = lv_obj_get_width(obj);
        h = lv_obj_get_height(obj);
        const int size = mode == Inspect ? std::min(w - std::clamp(w * 2 / 5, 122, 250), h) : std::min(w, h - 36);
        cx = mode == Inspect ? size / 2 : w / 2;
        cy = mode == Inspect ? h / 2 : (h - 36) / 2;
        radius = std::max(1, size / 2 - 21);
        rows = std::clamp((h - 26) / 24, 1, 12);
        step = (h - 26) / rows;
    }

    lv_point_t point(const SatInfo& sat) const
    {
        const float r = radius * (1.0f - std::clamp(sat.elevation, 0.0f, 90.0f) / 90.0f);
        const float a = sat.azimuth * 0.01745329252f;
        return {cx + int(std::round(r * std::sin(a))), cy - int(std::round(r * std::cos(a)))};
    }
};

struct Painter
{
    lv_layer_t* layer;
    lv_area_t frame;

    void box(int x, int y, int w, int h, lv_color_t color, int radius = 0, int stroke = 0) const
    {
        if (w <= 0 || h <= 0) return;
        lv_draw_rect_dsc_t pen;
        lv_draw_rect_dsc_init(&pen);
        pen.radius = radius;
        pen.bg_color = color;
        if (stroke)
        {
            pen.bg_opa = LV_OPA_TRANSP;
            pen.border_width = stroke;
            pen.border_color = color;
        }
        const lv_area_t bounds{frame.x1 + x, frame.y1 + y, frame.x1 + x + w - 1, frame.y1 + y + h - 1};
        lv_draw_rect(layer, &pen, &bounds);
    }

    void text(int x, int y, int w, const char* str, lv_color_t color, const lv_font_t* font = &lv_font_montserrat_12,
              lv_text_align_t align = LV_TEXT_ALIGN_CENTER) const
    {
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = str;
        d.text_local = 1;
        d.color = color;
        d.align = align;
        d.font = font;
        const int left = frame.x1 + x;
        const int top = frame.y1 + y - int(lv_font_get_line_height(font)) / 2;
        const lv_area_t bounds{left, top, left + w - 1, top + int(lv_font_get_line_height(font)) - 1};
        lv_draw_label(layer, &d, &bounds);
    }
};

void draw(lv_event_t* e)
{
    if (!s_page_state || !s_cached_sat_count || !::ui::skin::design()) return;
    const View view(s_ui.panel_sky);
    const int w = view.w, h = view.h, index = s_page_state->cursor;
    const auto& sat = s_cached_sats[index];
    const auto& design = *::ui::skin::design();
    using ::ui::skin::pigment;
    const auto paper = pigment(0), ink = pigment(4), muted = pigment(5), rule = pigment(3);
    const auto selected = pigment(design.focus.fill), contrast = pigment(design.focus.ink);
    Painter p{lv_event_get_layer(e), {}};
    lv_obj_get_coords(s_ui.panel_sky, &p.frame);
    p.box(0, 0, w, h, paper);
    char line[56];
    char snr[12];
    if (sat.snr < 0) std::strcpy(snr, "--");
    else std::snprintf(snr, sizeof(snr), "%d", sat.snr);
    if (view.mode == Signals)
    {
        const int start = index / view.rows * view.rows;
        const int end = std::min(s_cached_sat_count, start + view.rows);
        const int chart = w * 64 / 100;
        const int meter = w - chart - 42;
        p.text(8, 12, w / 4, "SV", muted, &lv_font_montserrat_12, LV_TEXT_ALIGN_LEFT);
        p.text(w / 4, 12, w / 6, "AZ", muted);
        p.text(w * 5 / 12, 12, w / 6, "EL", muted);
        std::snprintf(line, sizeof(line), "SNR   %02d/%02d", index + 1, s_cached_sat_count);
        p.text(chart - 8, 12, w - chart + 6, line, muted);
        p.box(0, 24, w, 1, rule);
        for (int i = start; i < end; ++i)
        {
            const auto& row = s_cached_sats[i];
            const int y = 26 + (i - start) * view.step;
            const int mid = y + view.step / 2;
            const auto pen = i == index ? contrast : ink;
            if (i == index) p.box(2, y, w - 4, view.step - 1, selected, design.focus.radius);
            if (row.used) p.box(5, mid - 3, 4, 7, pen);
            std::snprintf(line, sizeof(line), "%s %02d", sys_text(row.sys), row.id);
            p.text(13, mid, w / 4 - 10, line, pen, &lv_font_montserrat_14, LV_TEXT_ALIGN_LEFT);
            std::snprintf(line, sizeof(line), "%03d", int(row.azimuth));
            p.text(w / 4, mid, w / 6, line, pen);
            std::snprintf(line, sizeof(line), "%d", int(row.elevation));
            p.text(w * 5 / 12, mid, w / 6, line, pen);
            if (row.snr >= 0)
            {
                p.box(chart, mid - 1, meter, 2, i == index ? pen : rule);
                p.box(chart, mid - 4, meter * std::clamp(row.snr, 0, 60) / 60, 8, pen);
                std::snprintf(line, sizeof(line), "%d", row.snr);
            }
            else std::strcpy(line, "--");
            p.text(w - 40, mid, 36, line, pen);
        }
        return;
    }

    const int cx = view.cx, cy = view.cy, radius = view.radius;
    const bool scope = view.mode == Scope;
    if (scope)
    {
        const int grid = std::max(25, radius / 2);
        const auto guide = lv_color_mix(rule, paper, LV_OPA_20);
        for (int i = cx % grid; i < w; i += grid) p.box(i, 0, 1, h - 36, guide);
        for (int i = cy % grid; i < h - 36; i += grid) p.box(0, i, w, 1, guide);
    }
    for (int i = 3; i > 0; --i)
    {
        const int r = radius * i / 3;
        p.box(cx - r, cy - r, 2 * r + 1, 2 * r + 1, i == 3 ? muted : rule, LV_RADIUS_CIRCLE, 1);
    }
    p.box(cx, cy - radius, 1, 2 * radius, rule);
    p.box(cx - radius, cy, 2 * radius, 1, rule);
    p.text(cx - 10, cy - radius - 12, 20, "N", ink);
    p.text(cx - 10, cy + radius + 12, 20, "S", ink);
    p.text(cx + radius + 2, cy, 18, "E", ink);
    p.text(cx - radius - 20, cy, 18, "W", ink);
    const auto target = view.point(sat);
    for (int i = 0; i < s_cached_sat_count; ++i)
    {
        if (i == index) continue;
        const auto& other = s_cached_sats[i];
        const auto pt = view.point(other);
        const int r = scope ? 3 : 4;
        p.box(pt.x - r - 1, pt.y - r - 1, r * 2 + 3, r * 2 + 3, paper, scope ? 0 : LV_RADIUS_CIRCLE);
        p.box(pt.x - r, pt.y - r, r * 2 + 1, r * 2 + 1, muted, scope ? 0 : LV_RADIUS_CIRCLE, other.used ? 0 : 1);
    }
    if (scope)
    {
        const int x = target.x, y = target.y;
        p.box(x - 5, y - 5, 11, 11, ink);
        p.box(x - 3, y - 3, 7, 7, selected);
        for (int i : {-1, 1})
            for (int j : {-1, 1})
            {
                p.box(x + (i < 0 ? -10 : 5), y + j * 10, 6, 2, ink);
                p.box(x + i * 10, y + (j < 0 ? -10 : 5), 2, 6, ink);
            }
        std::snprintf(line, sizeof(line), "%s %02d", sys_text(sat.sys), sat.id);
        const int side = std::max(58, cx - radius - 24);
        p.box(5, 6, side - 4, 24, selected, 3);
        p.text(5, 18, side - 4, line, contrast);
        std::snprintf(line, sizeof(line), "%02d/%02d", index + 1, s_cached_sat_count);
        p.text(w - side, 18, side, line, ink);
        p.text(0, h - 58, side, LV_SYMBOL_LEFT "  " LV_SYMBOL_RIGHT, muted, &lv_font_montserrat_14);
        p.text(w - side, h - 58, side, LV_SYMBOL_LIST, muted, &lv_font_montserrat_14);
        p.box(0, h - 36, w, 36, selected);
        std::snprintf(line, sizeof(line), "AZ %03d    EL %02d    SNR %s    %s", int(sat.azimuth),
                      int(sat.elevation), snr, sat.used ? "USE" : "--");
        p.text(0, h - 18, w, line, contrast, &lv_font_montserrat_14);
        return;
    }
    p.box(target.x - 8, target.y - 8, 17, 17, ink, LV_RADIUS_CIRCLE);
    p.box(target.x - 5, target.y - 5, 11, 11, selected, LV_RADIUS_CIRCLE);
    const int left = cx * 2 + 2, width = w - left - 8;
    const int top = std::max(6, (h - 186) / 2);
    const int height = h - 2 * top;
    p.box(left, top, width, height, selected, std::min(18, width / 5));
    std::snprintf(line, sizeof(line), "%s %02d", sys_text(sat.sys), sat.id);
    p.text(left, top + height / 6, width, line, contrast, &lv_font_montserrat_20);
    std::snprintf(line, sizeof(line), "%s  %02d/%02d", sat.used ? "USE" : "--", index + 1, s_cached_sat_count);
    p.text(left, top + height / 3, width, line, contrast);
    std::snprintf(line, sizeof(line), "SNR %s", snr);
    p.text(left, top + height / 2, width, line, contrast, &lv_font_montserrat_16);
    p.box(left + 14, top + height * 3 / 5, width - 28, 5, contrast, 2, 1);
    p.box(left + 14, top + height * 3 / 5, (width - 28) * std::clamp(sat.snr, 0, 60) / 60, 5, contrast, 2);
    std::snprintf(line, sizeof(line), "AZ %03d  EL %d", int(sat.azimuth), int(sat.elevation));
    p.text(left, top + height * 3 / 4, width, line, contrast);
    p.text(left, top + height * 9 / 10, width, LV_SYMBOL_LIST "   " LV_SYMBOL_RIGHT, contrast, &lv_font_montserrat_14);
}

void toggle()
{
    s_ui.status_overlay_visible = !s_ui.status_overlay_visible;
    lv_obj_invalidate(s_ui.panel_sky);
}

void input(lv_event_t* e)
{
    if (!s_page_state) return;
    const View view(s_ui.panel_sky);
    const int count = s_cached_sat_count;
    int index = s_page_state->cursor;
    if (lv_event_get_code(e) == LV_EVENT_KEY)
    {
        const auto key = lv_event_get_key(e);
        if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
        {
            if (s_ui.status_overlay_visible) toggle();
            else request_exit();
            return;
        }
        if (!count) return;
        int delta = 0;
        const bool wheel = lv_indev_active() && lv_indev_get_type(lv_indev_active()) == LV_INDEV_TYPE_ENCODER;
        const int jump = view.mode == Signals && !wheel ? view.rows : 1;
        if (key == LV_KEY_RIGHT || key == 'd') delta = jump;
        if (key == LV_KEY_LEFT || key == 'a') delta = -jump;
        if (key == LV_KEY_DOWN || key == 's') delta = 1;
        if (key == LV_KEY_UP || key == 'w') delta = -1;
        if (!delta) return; // ENTER generates a single CLICKED event.
        if (view.mode == Scope && !wheel)
        {
            // Prefer a nearby satellite in the requested direction. At an edge,
            // continue in catalog order so even coincident fixes are reachable.
            const bool vertical = key == LV_KEY_DOWN || key == LV_KEY_UP || key == 'w' || key == 's';
            const auto origin = view.point(s_cached_sats[index]);
            int best = INT32_MAX;
            int next = (index + delta + count) % count;
            for (int i = 0; i < count; ++i)
            {
                const auto candidate = view.point(s_cached_sats[i]);
                const int dx = candidate.x - origin.x, dy = candidate.y - origin.y;
                if ((vertical ? dy : dx) * delta <= 0) continue;
                const int score = vertical ? dy * dy + 3 * dx * dx : dx * dx + 3 * dy * dy;
                if (score < best)
                {
                    best = score;
                    next = i;
                }
            }
            index = next;
        }
        else
        {
            if (delta < 0 && !index) index = count - 1;
            else if (delta > 0 && index == count - 1) index = 0;
            else index = std::clamp(index + delta, 0, count - 1);
        }
    }
    else
    {
        if (!count) return;
        auto* dev = lv_indev_active();
        if (!dev || lv_indev_get_type(dev) != LV_INDEV_TYPE_POINTER)
        {
            toggle();
            return;
        }
        lv_point_t pos;
        lv_indev_get_point(dev, &pos);
        lv_area_t frame;
        lv_obj_get_coords(s_ui.panel_sky, &frame);
        pos.x -= frame.x1;
        pos.y -= frame.y1;
        if (view.mode == Signals)
        {
            if (pos.y < 26)
            {
                toggle();
                return;
            }
            const int row = (pos.y - 26) / view.step;
            const int chosen = index / view.rows * view.rows + row;
            if (row >= view.rows || chosen >= count) return;
            if (index == chosen) toggle();
            index = chosen;
        }
        else if ((view.mode == Scope && (pos.y >= view.h - 36 || (pos.y >= view.h - 78 && pos.x >= view.cx + view.radius + 24))) ||
                 (view.mode == Inspect && pos.x >= view.cx * 2))
        {
            toggle();
            return;
        }
        else
        {
            int best = 22 * 22;
            if (view.mode == Scope && pos.x < view.cx - view.radius - 24 && pos.y >= view.h - 78)
            {
                const bool advance = pos.x >= (view.cx - view.radius - 24) / 2;
                s_page_state->cursor = (index + (advance ? 1 : -1) + count) % count;
                lv_obj_invalidate(s_ui.panel_sky);
                return;
            }
            // Cycle between coincident targets without perturbing their coordinates.
            for (int n = 1; n <= count; ++n)
            {
                const int i = (s_page_state->cursor + n) % count;
                const auto pt = view.point(s_cached_sats[i]);
                const int dx = pt.x - pos.x, dy = pt.y - pos.y;
                const int distance = dx * dx + dy * dy;
                if (distance < best)
                {
                    best = distance;
                    index = i;
                }
            }
        }
    }
    s_page_state->cursor = index;
    lv_obj_invalidate(s_ui.panel_sky);
}

void swipe(lv_event_t*)
{
    if (!s_page_state || !s_cached_sat_count || !lv_indev_active()) return;
    const auto dir = lv_indev_get_gesture_dir(lv_indev_active());
    const View view(s_ui.panel_sky);
    const int step = view.mode == Signals ? view.rows : 1;
    const bool forward = dir == LV_DIR_LEFT || dir == LV_DIR_TOP;
    const int next = s_page_state->cursor + (forward ? step : -step);
    s_page_state->cursor = std::clamp(next, 0, s_cached_sat_count - 1);
    lv_indev_wait_release(lv_indev_active());
    lv_obj_invalidate(s_ui.panel_sky);
}

void create(int top, int w, int h)
{
    auto* panel = s_ui.panel_sky = lv_obj_create(s_ui.root);
    lv_obj_remove_style_all(panel);
    lv_obj_set_pos(panel, 0, top);
    lv_obj_set_size(panel, w, h - top);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(panel, draw, LV_EVENT_DRAW_POST, nullptr);
    lv_obj_add_event_cb(panel, input, LV_EVENT_KEY, nullptr);
    lv_obj_add_event_cb(panel, input, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(panel, swipe, LV_EVENT_GESTURE, nullptr);
    // Tab returns LVGL to group navigation. This canvas owns one cursor, so
    // keep forwarding encoder ticks to it after a focus change or modal exit.
    lv_obj_add_event_cb(
        panel, [](lv_event_t* e)
        {
        auto* group = lv_obj_get_group(lv_event_get_target_obj(e));
        if (group && !lv_group_get_editing(group)) lv_group_set_editing(group, true); },
        LV_EVENT_FOCUSED, nullptr);
    s_ui.empty_state_label = lv_label_create(panel);
    // The focus stays on the chart. Its label sits on the canvas, not on
    // the selected marker, and must keep the canvas/ink contrast pair.
    ::ui::skin::mark_data_color(s_ui.empty_state_label);
    lv_obj_set_style_text_color(s_ui.empty_state_label, ::ui::skin::pigment(4), 0);
    lv_obj_set_width(s_ui.empty_state_label, w - 24);
    lv_obj_set_style_text_align(s_ui.empty_state_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_ui.empty_state_label);
    lv_obj_add_flag(s_ui.empty_state_label, LV_OBJ_FLAG_HIDDEN);
}
} // namespace sky_view
