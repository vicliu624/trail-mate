// The probe owns eight buttons already. Reuse 0..3 for visible observations,
// 4..5 for navigation and 6 for read-only detail. Indices in the observation
// array are append-only, including during review and confirmation.
void select_observation(int index);
void refresh_rows();

void probe_caption(lv_obj_t* label, const char* text, int y, int width)
{
    if (!text)
    {
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(label, 5, y);
    lv_obj_set_width(label, width - 10);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    if (std::strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}

void probe_card(int slot, int x, int y, int width, int height,
                const char* title, const char* second = nullptr, const char* third = nullptr, const char* fourth = nullptr)
{
    auto* row = s_ui.result_rows[slot];
    ::ui::skin::mark_card(row);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, width, height);
    const int lines = fourth ? 4 : third ? 3
                               : second  ? 2
                                         : 1;
    const int line = lv_font_get_line_height(&lv_font_montserrat_12);
    const int top = std::max(0, (height - line * lines - 2) / 2);
    probe_caption(s_ui.result_primary[slot], title, top, width);
    probe_caption(s_ui.result_secondary[slot], second, top + line, width);
    probe_caption(s_ui.result_state[slot], third, top + 2 * line, width);
    probe_caption(s_ui.result_count[slot], fourth, top + 3 * line, width);
}

void probe_overview(int mode, int width, int height)
{
    const int capacity = visible_result_capacity();
    const int start = s_state.visible_page_start;
    const int count = s_state.observation_count;
    const int visible = std::min(count - start, capacity);
    const int half = (width - 4) / 2;
    const bool paged = count > capacity;
    const int rows = height - (paged ? 25 : 0);
    const int y = 24;
    for (int i = 0; i < visible; ++i)
    {
        const int index = start + i;
        const auto& o = s_state.observations[index];
        char title[56], params[40], signal[40];
        const char* tag = protocol_tag(s_radio.protocol);
        const auto mhz = static_cast<double>(o.profile.frequency_mhz);
        const auto hits = static_cast<unsigned long>(o.evidence_count);
        format_profile_params(o.profile, params, sizeof(params));
        snprintf(signal, sizeof(signal), "%.0f dBm   %.1f dB", static_cast<double>(o.last_rssi_dbm), static_cast<double>(o.last_snr_db));
        if (mode == 1)
        {
            const int selected = s_state.selected_observation - start;
            // A fully spaced Pager leaves 88 px. Two 19 px rows leave
            // three complete text lines in the selected result.
            const int gap = std::max(19, std::min(rows / 4, (rows - 55) / 2));
            const int expand = rows - 3 * gap;
            snprintf(title, sizeof(title), "%s %.3f MHz   %s   x%lu", tag, mhz, evidence_state(o.level), hits);
            probe_card(i, 0, y + i * gap + (i > selected ? expand : 0), width, gap - 2 + (i == selected ? expand : 0),
                       title, i == selected ? params : nullptr, i == selected ? signal : nullptr);
        }
        else if (mode == 2)
        {
            if (hits < 1000000 || half > 180)
                snprintf(title, sizeof(title), "%s %.3f   x%lu", tag, mhz, hits);
            else
                snprintf(title, sizeof(title), "%s %.3f   x%luM+", tag, mhz, hits / 1000000);
            probe_card(i, i % 2 * (half + 4), y + i / 2 * (rows / 2), half, rows / 2 - 2,
                       title, params, rows >= 98 ? evidence_state(o.level) : nullptr);
        }
        else
        {
            snprintf(title, sizeof(title), "%d   %s %.3f   %.0f dBm   %s", index + 1, tag, mhz,
                     static_cast<double>(o.last_rssi_dbm), evidence_state(o.level));
            probe_card(i, 0, y + i * (rows / 4), width, rows / 4 - 2, title);
        }
    }
    if (paged)
    {
        char prev[32], next[32];
        snprintf(prev, sizeof(prev), "<  Prev    %d/%d", start / capacity + 1, (count + capacity - 1) / capacity);
        snprintf(next, sizeof(next), "%d-%d    Next  >", start + 1, start + visible);
        probe_card(4, 0, y + rows + 1, half, 22, prev);
        probe_card(5, half + 4, y + rows + 1, half, 22, next);
    }
}

void probe_detail(int mode, int width, int height)
{
    const int index = s_state.selected_observation;
    const auto& o = s_state.observations[index];
    const int half = (width - 4) / 2;
    char title[48], params[40], signal[48], status[40];
    snprintf(title, sizeof(title), "%s %.3f MHz   %d/%d", protocol_tag(s_radio.protocol),
             static_cast<double>(o.profile.frequency_mhz), index + 1, s_state.observation_count);
    format_profile_params(o.profile, params, sizeof(params));
    snprintf(signal, sizeof(signal), "RSSI %.0f dBm   SNR %.1f dB", static_cast<double>(o.last_rssi_dbm), static_cast<double>(o.last_snr_db));
    snprintf(status, sizeof(status), "%s   x%lu", evidence_state(o.level), static_cast<unsigned long>(o.evidence_count));
    auto* card = s_ui.result_rows[6];
    lv_obj_remove_flag(card, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE));
    if (mode == 1)
    {
        probe_card(6, 0, 24, width, height - 29, title, params, signal, status);
        probe_card(4, 0, 24 + height - 25, half, 25, "<  Previous");
        probe_card(5, half + 4, 24 + height - 25, half, 25, "Next  >");
        return;
    }
    const bool pages = mode == 2;
    const int w = pages ? half : width / 3;
    const int h = pages ? 25 : (height - 4) / 2;
    probe_card(4, 0, 24, w, h, pages ? "<  Profile" : "1   Profile");
    probe_card(5, pages ? w + 4 : 0, pages ? 24 : 28 + h, w, h, pages ? "Evidence  >" : "2   Signal");
    const bool evidence = s_layout.detail_section == 2;
    probe_card(6, pages ? 0 : w + 4, pages ? 53 : 24, pages ? width : width - w - 4,
               pages ? height - 29 : height, title, evidence ? signal : params, status);
}

bool probe_show_rows()
{
    const int mode = s_layout.detail_section ? probe_detail_mode() : probe_overview_mode();
    if (!mode || !s_state.observation_count) return false;
    if (!s_layout.rows_dirty) return true;
    s_layout.rows_dirty = false;
    lv_obj_add_flag(s_ui.empty_label, LV_OBJ_FLAG_HIDDEN);
    // Hiding a focused LVGL object advances its group. A signal update
    // must not simulate a turn of the wheel or move the selected target.
    const int capacity = visible_result_capacity();
    for (int i = 0; i < kMaxObservations; ++i)
    {
        const bool visible = s_layout.detail_section
                                 ? i >= 4 && i <= 6
                                 : (i < capacity && i + s_state.visible_page_start < s_state.observation_count) ||
                                       ((i == 4 || i == 5) && s_state.observation_count > capacity);
        if (!visible) lv_obj_add_flag(s_ui.result_rows[i], LV_OBJ_FLAG_HIDDEN);
    }
    const int height = s_layout.work_bottom - s_layout.work_top - (s_layout.compact ? 45 : 55);
    if (s_layout.detail_section)
        probe_detail(mode, s_layout.content_w, height);
    else
        probe_overview(mode, s_layout.content_w, height);
    const char* action = s_layout.detail_section && mode == 3 ? "3 Review" : "R Review";
    lv_label_set_text(s_ui.set_label, !s_layout.detail_section && probe_detail_mode() ? "Details" : action);
    return true;
}

bool probe_restore_group()
{
    if (!interactive_probe() || !s_state.observation_count || s_state.iq_view) return false;
    // Without a custom overview keep native row placement and capacity.
    // The hidden flags have to be current before populating the focus group.
    if (!probe_show_rows())
    {
        refresh_rows();
        lv_label_set_text(s_ui.set_label, "Details");
    }
    auto* previous = lv_group_get_focused(::app_g);
    lv_group_remove_all_objs(::app_g);
    if (s_ui.top_bar.back_btn) lv_group_add_obj(::app_g, s_ui.top_bar.back_btn);
    for (int slot = 0; slot < 6; ++slot)
    {
        if (!lv_obj_has_flag(s_ui.result_rows[slot], LV_OBJ_FLAG_HIDDEN))
            lv_group_add_obj(::app_g, s_ui.result_rows[slot]);
    }
    lv_group_add_obj(::app_g, s_ui.set_button);
    lv_group_add_obj(::app_g, s_ui.stop_button);
    if (s_ui.iq_button) lv_group_add_obj(::app_g, s_ui.iq_button);
    const int selected = s_layout.detail_section ? 3 + s_layout.detail_section : s_state.selected_observation - s_state.visible_page_start;
    const bool keep_control = previous && lv_obj_get_group(previous) == ::app_g &&
                              previous != s_ui.top_bar.back_btn && !lv_obj_has_state(previous, LV_STATE_DISABLED);
    lv_group_focus_obj(keep_control ? previous : s_ui.result_rows[selected]);
    set_default_group(::app_g);
    lv_group_set_editing(::app_g, false);
    return true;
}

void probe_view(int index, uint8_t section)
{
    // Moving within one sheet or comparing observations only changes the
    // contents and focus. Retain LVGL's group entries while its members match.
    const int capacity = visible_result_capacity();
    const bool same_group = section ? s_layout.detail_section != 0
                                    : !s_layout.detail_section &&
                                          clamp_observation_index(index) / capacity == s_state.visible_page_start / capacity;
    if (::app_g && !same_group) lv_group_remove_all_objs(::app_g);
    s_layout.detail_section = section;
    select_observation(index);
    if (!same_group)
        restore_page_focus();
    else if (::app_g)
        lv_group_focus_obj(s_ui.result_rows[section ? 3 + section : s_state.selected_observation - s_state.visible_page_start]);
}

bool probe_activate(int slot)
{
    if (!interactive_probe()) return false;
    if (s_state.confirmation_open || s_state.iq_view || !s_state.observation_count) return true;
    const int index = s_state.selected_observation;
    if (slot == 4 || slot == 5)
    {
        const int step = slot == 4 ? -1 : 1;
        if (s_layout.detail_section)
        {
            if (probe_detail_mode() == 1)
            {
                probe_view((index + step + s_state.observation_count) % s_state.observation_count, 1);
                if (::app_g) lv_group_focus_obj(s_ui.result_rows[slot]);
            }
            else
                probe_view(index, slot - 3);
        }
        else
        {
            const int capacity = visible_result_capacity();
            const int pages = (s_state.observation_count + capacity - 1) / capacity;
            const int page = (index / capacity + step + pages) % pages;
            probe_view(page * capacity + index % capacity, 0);
        }
    }
    else if (!s_layout.detail_section && slot < visible_result_capacity())
    {
        const int target = s_state.visible_page_start + slot;
        auto* input = lv_indev_active();
        // A tap on a collapsed item first reveals its measurements in
        // place. A second tap opens the independent detail reader.
        const bool expand = probe_overview_mode() == 1 && index != target && input &&
                            lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER;
        probe_view(target, !expand && probe_detail_mode() ? 1 : 0);
    }
    return true;
}

bool probe_move(uint32_t key)
{
    if (!interactive_probe() || s_state.iq_view || !s_state.observation_count) return false;
    const int selected = s_state.selected_observation;
    const bool left = key == LV_KEY_LEFT;
    const bool right = key == LV_KEY_RIGHT;
    if (key == 'r' || key == 'R')
    {
        if (::app_g && !lv_obj_has_state(s_ui.set_button, LV_STATE_DISABLED)) lv_group_focus_obj(s_ui.set_button);
        return true;
    }
    if (s_layout.detail_section)
    {
        if (left || right || key == LV_KEY_UP || key == LV_KEY_DOWN)
            return probe_activate(left || key == LV_KEY_UP ? 4 : 5);
        if (probe_detail_mode() != 3) return false;
        if (key == '1' || key == '2') return probe_activate(key == '1' ? 4 : 5);
        if (key != '3') return false;
        if (::app_g && !lv_obj_has_state(s_ui.set_button, LV_STATE_DISABLED)) lv_group_focus_obj(s_ui.set_button);
        return true;
    }
    const int mode = probe_overview_mode();
    if (mode && (left || right)) return probe_activate(left ? 4 : 5);
    if (mode == 3 && key >= '1' && key <= '8')
    {
        if (static_cast<int>(key - '1') < s_state.observation_count) probe_view(key - '1', 0);
        return true;
    }
    if (key != LV_KEY_UP && key != LV_KEY_DOWN) return false;
    probe_view(selected + (key == LV_KEY_UP ? -1 : 1), 0);
    return true;
}

void probe_row_focus(lv_event_t* event)
{
    auto* input = lv_indev_active();
    if (s_layout.detail_section || s_state.confirmation_open || s_state.iq_view || !input || lv_indev_get_type(input) != LV_INDEV_TYPE_ENCODER) return;
    const int slot = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (slot >= visible_result_capacity()) return;
    const int index = s_state.visible_page_start + slot;
    if (index != s_state.selected_observation && index < s_state.observation_count) select_observation(index);
}
