// The three labels over the native map double as navigation. All readings
// stay in the existing four-line panel. Changing a reading never reapplies
// the map model, recentres a drag or submits a tile request.
lv_obj_t* node_summary_button(int index)
{
    return index == 0 ? s_widgets.id_label : index == 1 ? s_widgets.lon_label
                                                        : s_widgets.lat_label;
}

void node_summary_line(lv_obj_t* obj, const char* text, int x, int y, int width, int height)
{
    if (text) set_label_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    const int line = lv_font_get_line_height(lv_obj_get_style_text_font(obj, LV_PART_MAIN));
    lv_obj_set_style_pad_top(obj, std::max(0, (height - line) / 2), 0);
}

void node_summary_fields(int mode)
{
    const auto& node = s_state.node;
    auto& rows = s_widgets.info_labels;
    const bool inspect = mode == 1;
    const int page = inspect && s_state.summary_page ? 2 : s_state.summary_page;
    char text[48];
    if (page == 2)
    {
        const auto point = node_point_from_info(node);
        if (point.valid) format_coord_label("LAT", point.lat, text, sizeof(text));
        set_label_text(rows[0], point.valid ? text : "LAT --");
        if (point.valid) format_coord_label("LON", point.lon, text, sizeof(text));
        set_label_text(rows[1], point.valid ? text : "LON --");
        const bool altitude = point.valid && node.position.has_altitude;
        if (altitude) std::snprintf(text, sizeof(text), "ALT %ld m", static_cast<long>(node.position.altitude));
        set_label_text(rows[2], altitude ? text : "ALT --");
        format_age_short(point.valid ? node.position.timestamp : 0, text, sizeof(text), "Fix age");
        set_label_text(rows[3], text);
        return;
    }
    if (page == 0)
    {
        format_node_id(node.node_id, text, sizeof(text));
        set_label_text(rows[0], text);
        set_label_text(rows[1], protocol_name(node.protocol));
    }
    if (inspect || page == 1)
    {
        const int base = inspect ? 2 : 0;
        const bool rssi = node.has_rssi && std::isfinite(node.rssi) && build_rssi_line(node, text, sizeof(text));
        set_label_text(rows[base], rssi ? text : "RSSI --");
        const bool snr = node.has_snr && std::isfinite(node.snr) && build_snr_line(node, text, sizeof(text));
        set_label_text(rows[base + 1], snr ? text : "SNR --");
        if (inspect) return;
    }
    if (page == 1)
    {
        if (node.hops_away != 0xff) std::snprintf(text, sizeof(text), "Hops %u", static_cast<unsigned>(node.hops_away));
        set_label_text(rows[2], node.hops_away != 0xff ? text : "Hops --");
    }
    else
    {
        format_age_short(node.last_seen, text, sizeof(text));
        set_label_text(rows[2], text);
    }
    if (node.channel != 0xff) std::snprintf(text, sizeof(text), "Channel %u", static_cast<unsigned>(node.channel));
    set_label_text(rows[3], node.channel != 0xff ? text : "Channel --");
}

void node_summary_position(const ::ui::skin::Layout& plan, const ViewMetrics& m)
{
    const auto& d = *::ui::skin::design();
    const int mode = plan.interaction();
    const int page = s_state.summary_page;
    const int gap = m.pad;
    const int span = m.height - 2 * gap;
    const int col = m.right_col_w;
    const bool reverse = plan.reverse();
    const bool pages = mode == 2;
    const int item = mode == 3 ? clamp_coord((span - 82) / 3, 24, 36) : m.zoom_size;
    const int row = pages ? 22 : mode == 1 ? clamp_coord((span - item - 8) / 5, 18, 30)
                                           : (span - 3 * item - 8) / 4;
    const int panel_w = pages ? m.width - 2 * gap : col;
    const int panel_h = (pages ? 2 : 4) * row + 4;
    const int x = mode == 1 ? m.right_x : gap;
    const int block = mode == 3 ? 3 * item + panel_h + 4 : item + 2 + panel_h + (pages ? 0 : row);
    const int y = reverse ? m.height - gap - block : gap;
    const int panel_y = mode == 3 ? y + (page + (reverse ? 0 : 1)) * item + 2 : y + item + 2;
    auto* panel = s_widgets.info_panel;
    lv_obj_set_pos(panel, x, panel_y);
    lv_obj_set_size(panel, panel_w, panel_h);
    set_hidden(panel, false);
    node_summary_fields(mode);
    for (int i = 0; i < 4; ++i)
    {
        auto* line = s_widgets.info_labels[i];
        const int width = pages ? panel_w / 2 : panel_w;
        const int offset = pages ? (i % 2) * width : 0;
        node_summary_line(line, nullptr, offset + 6, 2 + row * (pages ? i / 2 : i), width - 12, row);
    }

    char label[36];
    if (mode == 1)
    {
        const int half = (col - 2) / 2;
        node_summary_line(s_widgets.id_label, "I   ID", x, y, half, item);
        node_summary_line(s_widgets.lon_label, "P   GPS", x + half + 2, y, half, item);
        if (page == 0) format_age_short(s_state.node.last_seen, label, sizeof(label));
        else format_node_id(s_state.node.node_id, label, sizeof(label));
        node_summary_line(s_widgets.lat_label, label, x, panel_y + panel_h, col, row);
    }
    else if (pages)
    {
        const int arrow = m.layer_w;
        node_summary_line(s_widgets.id_label, LV_SYMBOL_LEFT, x, y, arrow, item);
        node_summary_line(s_widgets.lon_label, LV_SYMBOL_RIGHT, x + panel_w - arrow, y, arrow, item);
        std::snprintf(label, sizeof(label), "%s   %d / 3", page == 0 ? "Identity" : page == 1 ? "Radio"
                                                                                              : "Position",
                      page + 1);
        node_summary_line(s_widgets.lat_label, label, x + arrow, y, panel_w - 2 * arrow, item);
    }
    else
    {
        for (int i = 0; i < 3; ++i)
        {
            const int offset = reverse ? (i >= page ? panel_h + 4 : 0) : (i > page ? panel_h + 4 : 0);
            const char* caption = i == 0 ? "1    Identity" : i == 1 ? "2    Radio"
                                                                    : "3    Position";
            node_summary_line(node_summary_button(i), caption, x, y + i * item + offset, col, item - 2);
        }
    }
    for (int i = 0; i < 3; ++i)
    {
        auto* control = node_summary_button(i);
        const auto& role = i == 2 && mode != 3 ? d.bar : !pages && i == page ? d.focus
                                                                             : d.card;
        lv_obj_set_style_bg_color(control, ::ui::skin::pigment(role.fill), 0);
        lv_obj_set_style_text_color(control, ::ui::skin::pigment(role.ink), 0);
    }

    // Keep the layer picker and both zoom actions outside the reading.
    const int tools = 2 * m.zoom_size + m.layer_w + 8;
    const int left = m.focus_x - tools / 2 + (pages ? 36 : 0);
    const int top = reverse ? gap : m.height - gap - m.zoom_size;
    lv_obj_set_pos(s_widgets.layer_btn, left, top);
    lv_obj_set_size(s_widgets.layer_btn, m.layer_w, m.zoom_size);
    lv_obj_center(s_widgets.layer_label);
    for (auto* button : {s_widgets.zoom_out_btn, s_widgets.zoom_in_btn})
    {
        lv_obj_set_size(button, m.zoom_size, m.zoom_size);
        lv_obj_set_pos(button, left + m.layer_w + 4 + (button == s_widgets.zoom_in_btn ? m.zoom_size + 4 : 0), top);
    }
    lv_obj_center(s_widgets.zoom_in_label);
    lv_obj_center(s_widgets.zoom_out_label);
    node_summary_line(s_widgets.zoom_status_label, nullptr, pages ? left - 72 : m.focus_x - 34,
                      pages ? top : reverse ? m.height - gap - 22
                                            : gap,
                      68, pages ? m.zoom_size : 22);
    lv_obj_set_width(s_widgets.no_position_label, pages ? panel_w : m.width - col - 2 * gap);
    lv_obj_align(s_widgets.no_position_label, LV_ALIGN_CENTER, m.focus_x - m.width / 2, m.focus_y - m.height / 2);
}

void node_summary_focus(int index)
{
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Node);
    if (!s_state.has_node || !plan.interaction()) return;
    if (plan.interaction() != 2 && s_state.summary_page == index) return;
    s_state.summary_page = plan.interaction() == 2 ? (s_state.summary_page + (index == 0 ? 2 : 1)) % 3 : index;
    node_summary_position(plan, view_metrics());
}

bool node_summary_key(uint32_t key)
{
    const int mode = ::ui::skin::layout(::ui::skin::Route::Node).interaction();
    if (!mode || !s_state.has_node) return false;
    int index = -1;
    if (key == LV_KEY_LEFT || key == LV_KEY_RIGHT)
    {
        const int count = mode == 1 ? 2 : 3;
        if (mode == 2) index = key == LV_KEY_RIGHT;
        else index = (s_state.summary_page + count + (key == LV_KEY_RIGHT ? 1 : -1)) % count;
    }
    else if (mode == 1 && (key == 'i' || key == 'I')) index = 0;
    else if (mode == 1 && (key == 'p' || key == 'P')) index = 1;
    else if (mode == 3 && key >= '1' && key <= '3') index = key - '1';
    if (index < 0) return false;
    lv_group_focus_obj(node_summary_button(index));
    node_summary_focus(index);
    return true;
}

void node_summary_clicked(lv_event_t* event)
{
    const int index = static_cast<int>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    node_summary_focus(index);
}

void node_summary_setup()
{
    const auto& d = *::ui::skin::design();
    const int mode = ::ui::skin::layout(::ui::skin::Route::Node).interaction();
    // A frameless card recipe must not erase either location ring or replace
    // the two semantic markers with identical paper-colored dots.
    for (auto* marker : {s_widgets.marker_node_ring, s_widgets.marker_node_dot, s_widgets.marker_self_ring,
                         s_widgets.marker_self_dot, s_widgets.connection_line})
    {
        ::ui::skin::mark_data_color(marker);
        lv_obj_clear_flag(marker, LV_OBJ_FLAG_CLICKABLE);
    }
    for (auto* button : {s_widgets.zoom_in_btn, s_widgets.zoom_out_btn})
        lv_obj_set_style_opa(button, LV_OPA_40, LV_STATE_DISABLED);
    auto* panel = s_widgets.info_panel;
    ::ui::skin::mark_data_color(panel);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(panel, ::ui::skin::pigment(d.panel.fill), 0);
    lv_obj_set_style_radius(panel, 0, 0);
    lv_obj_set_parent(s_widgets.zoom_status_label, s_widgets.map_stage);
    for (auto* obj : {s_widgets.zoom_status_label, s_widgets.no_position_label, s_widgets.distance_label})
    {
        ::ui::skin::mark_data_color(obj);
        lv_obj_set_style_bg_color(obj, ::ui::skin::pigment(d.bar.fill), 0);
        lv_obj_set_style_text_color(obj, ::ui::skin::pigment(d.bar.ink), 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
        lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    }
    for (auto* line : s_widgets.info_labels)
    {
        ::ui::skin::mark_data_color(line);
        lv_obj_set_style_text_align(line, mode == 2 ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_color(line, ::ui::skin::pigment(d.panel.ink), 0);
        lv_obj_set_style_text_font(line, mode == 3 ? font_montserrat_12_safe() : font_montserrat_14_safe(), 0);
        set_hidden(line, false);
    }
    for (int i = 0; i < 3; ++i)
    {
        auto* button = node_summary_button(i);
        ::ui::skin::mark_data_color(button);
        lv_label_set_long_mode(button, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(button, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(button, font_montserrat_14_safe(), 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        set_hidden(button, false);
        if (mode != 3 && i == 2) continue;
        // A scrollable label would enter encoder edit mode on first press.
        lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_set_style_bg_color(button, ::ui::skin::pigment(d.focus.fill), LV_STATE_FOCUSED);
        lv_obj_set_style_text_color(button, ::ui::skin::pigment(d.focus.ink), LV_STATE_FOCUSED);
        auto* index = reinterpret_cast<void*>(static_cast<uintptr_t>(i));
        lv_obj_add_event_cb(button, on_node_info_input_key, LV_EVENT_KEY, nullptr);
        lv_obj_add_event_cb(button, node_summary_clicked, LV_EVENT_CLICKED, index);
        if (mode == 1) lv_obj_add_event_cb(button, node_summary_clicked, LV_EVENT_FOCUSED, index);
    }
}
