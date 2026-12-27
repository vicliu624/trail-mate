// Included by tracker_page_components.cpp. Use the existing directory, single
// location projection and controls for all three views. Never open a file from
// a drawing callback or hydrate the other entries on the current page.
int tracker_row()
{
    return page_profile().large_touch_hitbox ? 44 : 27;
}

int tracker_choice()
{
    const auto& s = g_tracker_state;
    return s.mode == TrackerPageState::Mode::Record ? s.selected_record_idx : s.selected_route_idx;
}

int tracker_page()
{
    return tracker_choice() / 4 * 4;
}

bool tracker_summary()
{
    return lv_obj_has_state(g_tracker_state.item_card, LV_STATE_USER_1);
}

int tracker_hit()
{
    // Jump to the next format in the displayed order without changing the
    // directory or the identity used by load, preview and delete.
    const auto& files = g_tracker_state.mode == TrackerPageState::Mode::Record ? s_record_names : s_route_names;
    const int count = static_cast<int>(files.size());
    const int current = tracker_choice();
    if (current < 0 || current >= count) return -1;
    const auto& name = files[current];
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) return -1;
    for (int n = 1; n < count; ++n)
    {
        const int next = (current + n) % count;
        const auto& other = files[next];
        const auto ext = other.rfind('.');
        if (ext != std::string::npos &&
            (other.size() - ext != name.size() - dot ||
             !std::equal(name.begin() + dot, name.end(), other.begin() + ext, [](unsigned char a, unsigned char b)
                         { return std::tolower(a) == std::tolower(b); })))
            return next;
    }
    return -1;
}

void tracker_change(int index)
{
    const auto& files = g_tracker_state.mode == TrackerPageState::Mode::Record ? s_record_names : s_route_names;
    if (index < 0 || index >= static_cast<int>(files.size()) || index == tracker_choice()) return;
    step_item_card(index - tracker_choice());
}

void tracker_toggle()
{
    auto* card = g_tracker_state.item_card;
    if (tracker_summary()) lv_obj_remove_state(card, LV_STATE_USER_1);
    else if (tracker_choice() >= 0) lv_obj_add_state(card, LV_STATE_USER_1);
    lv_obj_invalidate(card);
}

void tracker_draw(lv_event_t* event)
{
    const auto& s = g_tracker_state;
    const auto* design = ::ui::skin::design();
    if (!design) return;
    const int mode = tracker_mode();
    const bool tracks = s.mode == TrackerPageState::Mode::Record;
    const auto& names = tracks ? s_record_names : s_route_names;
    const int selected = tracker_choice();
    const int count = static_cast<int>(names.size());
    const int top = tracker_row();
    lv_area_t area;
    lv_obj_get_coords(s.item_card, &area);
    const int w = lv_area_get_width(&area);
    const int h = lv_obj_get_y(lv_obj_get_parent(s.card_previous));
    if (h <= top || w <= 0) return;
    using ::ui::skin::pigment;
    const auto ink = pigment(4), paper = pigment(0), muted = pigment(5);
    const auto focus = pigment(design->focus.fill), contrast = pigment(design->focus.ink);
    const auto fill = pigment(design->card.fill), text = pigment(design->card.ink);
    const auto* body = ::ui::page_profile::resolve_body_font();
    const auto* small = ::ui::page_profile::resolve_caption_font();
    auto* layer = lv_event_get_layer(event);
    const auto tracker_box = [&](int x, int y, int width, int height, lv_color_t color, int radius = 0)
    {
        if (width <= 0 || height <= 0) return;
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.bg_color = color;
        r.radius = radius;
        const lv_area_t bounds{area.x1 + x, area.y1 + y, area.x1 + x + width - 1, area.y1 + y + height - 1};
        lv_draw_rect(layer, &r, &bounds);
    };
    const auto tracker_text = [&](int x, int center, int width, const char* value, lv_color_t color,
                                  const lv_font_t* font, lv_text_align_t align = LV_TEXT_ALIGN_LEFT)
    {
        if (!value || !*value || width <= 0) return;
        const int line = lv_font_get_line_height(font);
        const int y = area.y1 + center - line / 2;
        // A label draw command can wrap past its bounds. Shorten the middle
        // of a long filename, keeping both the prefix and the differentiating
        // suffix. Never alter the underlying directory or split a UTF-8 glyph.
        lv_point_t extent{};
        lv_text_get_size(&extent, value, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        std::string shortened;
        if (extent.x > width || extent.y > line)
        {
            const auto bytes = std::strcspn(value, "\r\n");
            size_t keep = bytes * width / std::max<int>(1, extent.x);
            keep = std::min(keep, bytes);
            do
            {
                size_t left = (keep + 1) / 2;
                size_t right = bytes - keep / 2;
                while (left && (value[left] & 0xc0) == 0x80) --left;
                while (right < bytes && (value[right] & 0xc0) == 0x80) ++right;
                shortened.assign(value, left);
                shortened += "..";
                shortened.append(value + right, bytes - right);
                lv_text_get_size(&extent, shortened.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                if (extent.x <= width || !keep) break;
                keep = keep > 2 ? keep - 2 : 0;
            } while (true);
            value = shortened.c_str();
        }
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = value;
        d.text_local = 1;
        d.color = color;
        d.font = font;
        d.align = align;
        const lv_area_t bounds{area.x1 + x, y, area.x1 + x + width - 1, y + line - 1};
        lv_draw_label(layer, &d, &bounds);
    };
    tracker_box(0, 0, w, h, paper);
    if (s.action_menu_modal)
    {
        if (selected >= 0 && selected < count)
            tracker_text(6, top / 2, w - 12, names[selected].c_str(), ink, small, LV_TEXT_ALIGN_CENTER);
        return;
    }
    const bool details = tracker_summary() && selected >= 0;
    const bool jump = mode == 3 && !details && tracker_hit() >= 0;
    const int edge = w * 3 / 10;
    tracker_box(0, 0, edge, top - 2, fill, design->card.radius);
    tracker_text(0, top / 2, edge, tracks ? "V  Routes" : "T  Tracks", text, small, LV_TEXT_ALIGN_CENTER);
    const char* status = tracks ? lv_label_get_text(s.status_label)
                                : ::ui::i18n::tr(s.mode == TrackerPageState::Mode::Navigation ? "Navigation" : "Routes");
    tracker_text(edge, top / 2, w - edge * 2, status, ink, small, LV_TEXT_ALIGN_CENTER);
    if (selected < 0 || selected >= count)
    {
        tracker_text(4, (h + top) / 2, w - 8, lv_label_get_text(s.card_name), muted, body, LV_TEXT_ALIGN_CENTER);
        return;
    }
    tracker_box(w - edge, 0, edge, top - 2, fill, design->card.radius);
    tracker_text(w - edge, top / 2, edge, details ? "I  Back" : jump    ? "F  Type"
                                                            : mode == 1 ? "I  File"
                                                                        : "I  Info",
                 text, small, LV_TEXT_ALIGN_CENTER);
    const int height = h - top;
    if (mode == 1 || details)
    {
        const auto* location = s.card_location_model;
        const bool valid = location && location->valid;
        char position[44]{};
        if (details && valid)
            std::snprintf(position, sizeof(position), "%.5f   %.5f", location->latitude, location->longitude);
        tracker_box(1, top + 2, w - 2, height / 3 - 2, focus, design->focus.radius);
        tracker_text(9, top + height / 6, w - 18, details ? names[selected].c_str() : lv_label_get_text(s.card_name),
                     contrast, body, LV_TEXT_ALIGN_CENTER);
        tracker_text(5, top + height * 3 / 6, w - 10, details && valid ? position : lv_label_get_text(s.card_distance),
                     ink, body, LV_TEXT_ALIGN_CENTER);
        tracker_text(5, top + height * 7 / 10, w - 10, details ? lv_label_get_text(s.card_name) : lv_label_get_text(s.card_location),
                     muted, small, LV_TEXT_ALIGN_CENTER);
        tracker_text(5, top + height * 9 / 10, w - 10, lv_label_get_text(s.card_format), ink, small, LV_TEXT_ALIGN_CENTER);
        return;
    }
    const int first = tracker_page();
    const bool tiles = mode == 2;
    for (int slot = 0; slot < 4 && first + slot < count; ++slot)
    {
        const int index = first + slot;
        const auto& file = names[index];
        const int width = tiles ? w / 2 : w;
        const int x = tiles ? slot % 2 * width : 0;
        const int row = tiles ? slot / 2 : slot;
        const int size = height / (tiles ? 2 : 4);
        const int y = top + row * size;
        const auto fg = selected == index ? contrast : text;
        const bool active = tracks ? reinterpret_cast<uintptr_t>(lv_obj_get_user_data(s.card_counter)) == static_cast<uintptr_t>(index + 1)
                                   : s.active_route == file;
        tracker_box(x + 1, y + 1, width - 2, size - 2, selected == index ? focus : fill, tiles ? design->card.radius : 0);
        if (tiles)
        {
            const auto dot = file.rfind('.');
            auto extension = dot == std::string::npos ? "" : file.substr(dot + 1);
            for (auto& ch : extension) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            if (active) extension = ::ui::i18n::tr(tracks ? "Recording" : "Active");
            tracker_text(x + 7, y + size / 3, width - 14, file.substr(0, dot).c_str(), fg, body);
            tracker_text(x + 7, y + 2 * size / 3, width - 14,
                         index == selected ? lv_label_get_text(s.card_format) : extension.c_str(), fg, small);
        }
        else
        {
            const char number[] = {static_cast<char>('1' + slot), index == selected ? '>' : ' ', 0};
            tracker_text(6, y + size / 2, 26, number, fg, small);
            tracker_text(35, y + size / 2, width - (active ? 85 : 40), file.c_str(), fg, body);
            if (active) tracker_text(width - 46, y + size / 2, 40, tracks ? "REC" : LV_SYMBOL_PLAY, fg, small, LV_TEXT_ALIGN_RIGHT);
        }
    }
}

bool tracker_commands(uint32_t key)
{
    auto& s = g_tracker_state;
    const int mode = tracker_mode();
    const bool tracks = s.mode == TrackerPageState::Mode::Record;
    if (key == 't' || key == 'T' || key == 'v' || key == 'V')
    {
        const auto next = (key == 't' || key == 'T') ? TrackerPageState::Mode::Record : TrackerPageState::Mode::Route;
        if (s.mode != next)
        {
            lv_obj_remove_state(s.item_card, LV_STATE_USER_1);
            set_mode(next);
            focus_main_panel();
        }
    }
    else if (key == 'i' || key == 'I') tracker_toggle();
    else if ((key == 'f' || key == 'F') && mode == 3) tracker_change(tracker_hit());
    else if (mode == 3 && !tracker_summary() && key >= '1' && key <= '4') tracker_change(tracker_page() + key - '1');
    else if ((key == 'r' || key == 'R') && tracks) lv_group_focus_obj(s.start_stop_btn);
    else if ((key == LV_KEY_ESC || key == LV_KEY_BACKSPACE) && tracker_summary()) tracker_toggle();
    else return false;
    return true;
}

void tracker_key(lv_event_t* event)
{
    auto& s = g_tracker_state;
    if (is_any_modal_open() || s.route_preview_page) return;
    const auto key = lv_event_get_key(event);
    const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    const bool vertical = key == LV_KEY_UP || key == LV_KEY_DOWN;
    if (lv_event_get_current_target_obj(event) == s.start_stop_btn)
    {
        if (!(horizontal || vertical || key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)) return;
        lv_group_focus_obj(s.item_card);
    }
    else if (horizontal || vertical)
    {
        auto* input = lv_indev_active();
        const bool wheel = input && lv_indev_get_type(input) == LV_INDEV_TYPE_ENCODER;
        const int mode = tracker_mode();
        const int dir = key == LV_KEY_UP || key == LV_KEY_LEFT ? -1 : 1;
        if (wheel) step_item_card(dir);
        else if (horizontal && (mode == 1 || tracker_summary()))
        {
            if (tracker_summary() != (dir > 0)) tracker_toggle();
        }
        else if (mode == 2 && !tracker_summary()) tracker_change(tracker_choice() + (horizontal ? dir : 2 * dir));
        else if (horizontal && mode == 3)
        {
            const int count = static_cast<int>((s.mode == TrackerPageState::Mode::Record ? s_record_names : s_route_names).size());
            if (count) tracker_change(std::clamp(tracker_choice() + 4 * dir, 0, count - 1));
        }
        else step_item_card(dir);
    }
    else if (!tracker_commands(key)) return;
    lv_event_stop_processing(event);
    lv_event_stop_bubbling(event);
}

void tracker_press(lv_event_t* event)
{
    auto& s = g_tracker_state;
    auto* input = lv_indev_active();
    if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER || is_any_modal_open() ||
        lv_event_get_target_obj(event) != s.item_card) return;
    lv_area_t area;
    lv_point_t point;
    lv_obj_get_coords(s.item_card, &area);
    lv_indev_get_point(input, &point);
    const int w = lv_area_get_width(&area);
    const int x = point.x - area.x1;
    const int y = point.y - area.y1;
    const int top = tracker_row();
    const int mode = tracker_mode();
    if (y < top)
    {
        const int edge = w * 3 / 10;
        if (x < edge) tracker_commands(s.mode == TrackerPageState::Mode::Record ? 'v' : 't');
        else if (x >= w - edge) tracker_commands(mode == 3 && !tracker_summary() && tracker_hit() >= 0 ? 'f' : 'i');
    }
    else if (mode == 1 || tracker_summary()) tracker_toggle();
    else
    {
        const int rows = mode == 2 ? 2 : 4;
        const int size = (lv_obj_get_y(lv_obj_get_parent(s.card_previous)) - top) / rows;
        if (size > 0 && y < top + size * rows)
        {
            const int row = (y - top) / size;
            const int slot = mode == 2 ? row * 2 + (x >= w / 2) : row;
            if (tracker_page() + slot == tracker_choice()) tracker_toggle();
            else tracker_change(tracker_page() + slot);
        }
    }
    lv_event_stop_processing(event);
    lv_event_stop_bubbling(event);
}

void tracker_focus(lv_event_t* event)
{
    auto* card = lv_event_get_current_target_obj(event);
    auto* group = lv_obj_get_group(card);
    if (group && !lv_group_get_editing(group)) lv_group_set_editing(group, true);
}

void tracker_bind()
{
    auto& s = g_tracker_state;
    auto* card = s.item_card;
    lv_obj_remove_event_cb(card, item_card_view::fit);
    for (auto* label : {s.card_name, s.card_location, s.card_format, s.card_distance})
    {
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    }
    lv_obj_set_style_pad_all(s.list_panel, 0, 0);
    lv_obj_set_style_pad_all(card, 2, 0);
    lv_obj_set_style_outline_width(card, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(card, 0, LV_STATE_FOCUSED);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    ::ui::skin::mark_input_panel(card);
    lv_obj_set_style_outline_width(card, 0, LV_STATE_EDITED);
    lv_obj_add_event_cb(card, tracker_draw, LV_EVENT_DRAW_POST, nullptr);
    lv_obj_add_event_cb(card, tracker_focus, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(card, tracker_key, LV_EVENT_KEY, nullptr);
    lv_obj_add_event_cb(card, tracker_press, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(s.start_stop_btn, tracker_key, LV_EVENT_KEY, nullptr);
}

uint32_t tracker_status()
{
    // A hidden source label cannot invalidate a custom-drawn card. Compare
    // only its live projection to avoid repainting an idle display at 2 Hz.
    auto& s = g_tracker_state;
    uint32_t value = s.card_location_model && s.card_location_model->valid;
    for (auto* label : {s.card_location, s.card_distance})
        for (const char* p = lv_label_get_text(label); *p; ++p)
            value = value * 33u + static_cast<unsigned char>(*p);
    return value;
}

void tracker_timer()
{
    auto& s = g_tracker_state;
    if (is_any_modal_open() || s.route_preview_page) return;
    const bool reading = tracker_mode() == 1 || tracker_summary();
    const auto before = reading ? tracker_status() : 0u;
    update_card_location();
    if (reading && before != tracker_status()) lv_obj_invalidate(s.item_card);
    if (s.mode != TrackerPageState::Mode::Record) return;
    if (lv_obj_has_state(s.start_stop_btn, LV_STATE_USER_2) == platform::ui::tracker::is_recording()) return;
    if (lv_obj_has_state(s.start_stop_btn, LV_STATE_FOCUSED)) focus_main_panel();
    update_record_status();
    update_start_stop_button();
    refresh_record_list();
}
