// The existing option buttons and click payloads stay bound to their source
// values. Browsing (including a numeric shortcut) only changes focus.
static void draw_option_key(lv_event_t* event, lv_obj_t* row, int number);

static void choice_move(lv_obj_t* list, int index)
{
    if (!g_state.modal_group || index < 0 || index >= static_cast<int>(s_option_click_count)) return;
    auto* target = lv_obj_get_child(list, index);
    if (target && lv_obj_get_group(target) == g_state.modal_group) lv_group_focus_obj(target);
}

static void choice_key(lv_event_t* event)
{
    auto* row = lv_event_get_current_target_obj(event);
    const auto key = lv_event_get_key(event);
    const auto binding = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    const auto mode = binding & 3;
    const int current = lv_obj_get_index(row);
    int next = current;
    if (key == LV_KEY_HOME) next = 0;
    else if (key == LV_KEY_END) next = static_cast<int>(s_option_click_count) - 1;
    else if (mode == 3 && key >= '1' && key <= '9') next = key - '1';
    else if (mode == 1 && (key == 's' || key == 'S'))
    {
        auto* list = lv_obj_get_parent(row);
        for (size_t i = 0; i < s_option_click_count; ++i)
            if (lv_obj_has_state(lv_obj_get_child(list, i), LV_STATE_USER_1)) next = static_cast<int>(i);
    }
    else if (mode == 2 && (key == '[' || key == ']'))
    {
        const int start = (current / 4 + (key == ']' ? 1 : -1)) * 4;
        const int total = static_cast<int>(s_option_click_count);
        if (start >= 0 && start < total) next = std::min(start + current % 4, total - 1);
    }
    else if ((binding >> 2) == 2 && (key == LV_KEY_UP || key == LV_KEY_DOWN))
    {
        next += key == LV_KEY_UP ? -2 : 2;
        if (next < 0 || next >= static_cast<int>(s_option_click_count)) return;
    }
    else return;
    lv_event_stop_processing(event);
    lv_event_stop_bubbling(event);
    choice_move(lv_obj_get_parent(row), next);
}

static void choice_pressed(lv_event_t* event)
{
    auto* device = lv_indev_active();
    if (!device || lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER || !s_option_click_count) return;
    auto* caption = lv_event_get_current_target_obj(event);
    auto* row = static_cast<lv_obj_t*>(lv_obj_get_user_data(caption));
    if (!row) return;
    lv_area_t area{};
    lv_point_t point{};
    lv_obj_get_coords(caption, &area);
    lv_indev_get_point(device, &point);
    const int step = static_cast<int>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    const int index = lv_obj_get_index(row);
    const int from = (index / step + (point.x > (area.x1 + area.x2) / 2 ? 1 : -1)) * step;
    const int total = static_cast<int>(s_option_click_count);
    if (from >= 0 && from < total) choice_move(lv_obj_get_parent(row), std::min(from + index % step, total - 1));
}

static void choice_focus(lv_obj_t* row, uintptr_t binding)
{
    const auto mode = binding & 3;
    const auto view = binding >> 2;
    auto* list = lv_obj_get_parent(row);
    auto* caption = static_cast<lv_obj_t*>(lv_obj_get_user_data(list));
    const int step = mode == 2 ? 4 : 1;
    const int index = lv_obj_get_index(row);
    const int pages = (static_cast<int>(s_option_click_count) + step - 1) / step;
    lv_obj_set_user_data(caption, row);
    const char* hint = mode == 1 && view != 1 ? "  [S]" : "";
    lv_label_set_text_fmt(caption, "<    %d / %d%s%s    >", index / step + 1, pages,
                          lv_obj_has_state(row, LV_STATE_USER_1) ? "  *" : "", hint);
    lv_obj_update_layout(list);
    if (view == 3) lv_obj_scroll_to_view(row, LV_ANIM_OFF);
    else if (view == 1)
    {
        // Show the neighbors of the pending choice while the saved value
        // remains pinned. A wrapped label can leave room for fewer rows.
        const int pitch = lv_obj_get_height(row) + lv_obj_get_style_pad_row(list, LV_PART_MAIN);
        const int previous = index > 0 && pitch * 2 <= lv_obj_get_height(list) ? 1 : 0;
        lv_obj_scroll_to_y(list, lv_obj_get_y(lv_obj_get_child(list, index - previous)), LV_ANIM_OFF);
    }
    else lv_obj_scroll_to_y(list, lv_obj_get_y(lv_obj_get_child(list, index / 4 * 4)), LV_ANIM_OFF);
}

static void choice_event(lv_event_t* event)
{
    auto* row = lv_event_get_current_target_obj(event);
    const auto binding = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_FOCUSED) choice_focus(row, binding);
    else if (code == LV_EVENT_KEY) choice_key(event);
    else if ((binding & 3) == 3 && code == LV_EVENT_DRAW_POST) draw_option_key(event, row, lv_obj_get_index(row) + 1);
}

static void choice_header(lv_event_t* event)
{
    auto* selected = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    if (selected && lv_obj_get_group(selected) == g_state.modal_group) lv_group_focus_obj(selected);
}

static void configure_choices(lv_obj_t* list, lv_obj_t* back, ::ui::skin::Layout plan)
{
    auto* panel = lv_obj_get_parent(list);
    const auto mode = plan.interaction();
    // Width 1 preserves the original pairing. Store both choices in the
    // existing callback argument, never in process-wide modal state.
    const auto view = plan.width > 1 ? plan.width - 1 : mode;
    const uintptr_t binding = mode | (view << 2);
    const bool tiles = view == 2;
    const int dock = ::ui::page_profile::resolve_control_button_height();
    const int gap = std::min<int>(plan.gap(), 8);
    lv_obj_update_layout(panel);
    const int w = lv_obj_get_content_width(panel);
    int h = lv_obj_get_content_height(panel) - dock - gap;
    const int dock_y = plan.reverse() ? 0 : h + gap;
    lv_obj_set_parent(back, panel);
    lv_obj_set_size(back, w / 3, dock);
    lv_obj_set_pos(back, 0, dock_y);
    auto* caption = lv_label_create(panel);
    style::apply_label_primary(caption);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    const int line = lv_font_get_line_height(lv_obj_get_style_text_font(caption, LV_PART_MAIN));
    lv_obj_set_style_pad_top(caption, std::max(0, (dock - line) / 2), 0);
    lv_obj_set_size(caption, w - w / 3, dock);
    lv_obj_set_pos(caption, w / 3, dock_y);
    lv_obj_add_flag(caption, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(caption, choice_pressed, LV_EVENT_CLICKED, reinterpret_cast<void*>(mode == 2 ? 4 : 1));
    lv_obj_set_user_data(list, caption);
    int top = plan.reverse() ? dock + gap : 0;
    if (view == 1)
    {
        // Tapping the saved value returns to it without applying a change.
        auto* header = lv_label_create(panel);
        style::apply_label_primary(header);
        lv_obj_set_width(header, LV_PCT(100));
        lv_obj_set_style_text_align(header, LV_TEXT_ALIGN_CENTER, 0);
        const char* name = ::ui::i18n::tr(dynamic_options().option_clicks[0].item->label);
        ::ui::i18n::set_label_text_raw(header, name);
        for (size_t i = 0; i < s_option_click_count; ++i)
        {
            auto* row = lv_obj_get_child(list, i);
            if (!lv_obj_has_state(row, LV_STATE_CHECKED)) continue;
            auto* label = lv_obj_get_child_by_type(row, 0, &lv_label_class);
            lv_label_set_text_fmt(header, "%s\n%s  %s", name, mode == 1 ? "[S]" : "*", lv_label_get_text(label));
            lv_obj_set_style_text_font(header, lv_obj_get_style_text_font(label, LV_PART_MAIN), 0);
            lv_obj_add_flag(header, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(header, choice_header, LV_EVENT_CLICKED, row);
            break;
        }
        lv_obj_update_layout(header);
        const int band = std::min<int>(h / 2, lv_obj_get_height(header) + 12);
        lv_obj_set_height(header, band);
        lv_obj_set_style_pad_top(header, 6, 0);
        lv_obj_set_y(header, top);
        top += band;
        h -= band;
    }
    lv_obj_set_height(list, h);
    lv_obj_set_y(list, top);
    lv_obj_set_style_pad_column(list, gap, 0);
    const int pitch_gap = view == 3 ? 1 : gap;
    lv_obj_set_style_pad_row(list, pitch_gap, 0);
    if (tiles) lv_obj_set_flex_flow(list, LV_FLEX_FLOW_ROW_WRAP);
    if (view != 3)
    {
        lv_obj_clear_flag(list, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    }

    const int tile_h = (h - gap) / 2;
    for (size_t i = 0; i < s_option_click_count; ++i)
    {
        auto* row = lv_obj_get_child(list, i);
        auto* label = lv_obj_get_child_by_type(row, 0, &lv_label_class);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        // Only explicitly selected Wi-Fi tiles start the signal on its own
        // line. Keep the suffix intact even if the SSID contains parentheses.
        const auto* item = dynamic_options().option_clicks[i].item;
        if (plan.width == 3 && item_id(*item) == settings::ui::SettingId::WifiNetwork)
        {
            const auto* text = item->options[i].label;
            const auto* signal = std::strrchr(text, '(');
            if (signal && signal > text && signal[-1] == ' ' && std::strstr(signal, " dBm"))
                lv_label_set_text_fmt(label, "%.*s\n%s", int(signal - text - 1), text, signal);
        }
        // The renderer maps CHECKED to the same fill as FOCUSED. These
        // buttons are not toggles, so mark the committed value separately.
        if (lv_obj_has_state(row, LV_STATE_CHECKED))
        {
            lv_obj_remove_state(row, LV_STATE_CHECKED);
            lv_obj_add_state(row, LV_STATE_USER_1);
            lv_label_ins_text(label, 0, "*  ");
        }
        lv_obj_set_style_pad_all(row, 3, 0);
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_set_style_text_align(label, view == 3 || mode == 3 ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
        if (mode == 3) lv_obj_set_style_pad_left(row, 24, 0);
        if (tiles)
        {
            lv_obj_set_size(row, (w - gap) / 2, tile_h);
            // The final page may contain just one row of cards.
            if ((i + 1 == s_option_click_count) && (i % 4 < 2))
                lv_obj_set_style_margin_bottom(row, h - tile_h, 0);
        }
        lv_obj_remove_event_cb(row, option_modal_focused_cb);
        lv_obj_remove_event_cb(row, on_modal_key);
        lv_obj_add_event_cb(row, choice_event, LV_EVENT_ALL, reinterpret_cast<void*>(binding));
        lv_obj_add_event_cb(row, on_modal_key, LV_EVENT_KEY, nullptr);
    }
    lv_obj_update_layout(list);
    if (!tiles)
    {
        int minimum = view == 1 ? dock : std::max(25, dock - 5);
        for (size_t i = 0; i < s_option_click_count; ++i)
            minimum = std::max<int>(minimum, lv_obj_get_height(lv_obj_get_child_by_type(lv_obj_get_child(list, i), 0, &lv_label_class)) + 8);
        int rows = std::max(1, (h + pitch_gap) / (minimum + pitch_gap));
        if (view == 1) rows = std::min(rows, 3);
        const int base = (h + pitch_gap) / rows - pitch_gap;
        const int extra = (h + pitch_gap) % rows;
        for (size_t i = 0; i < s_option_click_count; ++i)
            lv_obj_set_height(lv_obj_get_child(list, i), base + (static_cast<int>(i) % rows < extra));
        lv_obj_update_layout(list);
    }
    // The first item may already have received group focus during creation.
    auto* first = lv_group_get_focused(g_state.modal_group);
    if (first && lv_obj_get_parent(first) == list) choice_focus(first, binding);
}
