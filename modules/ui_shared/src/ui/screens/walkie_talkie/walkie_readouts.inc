// Existing controls remain live, including the press-and-hold button on large
// touch displays. Only the two readouts and their VU display change on focus.
void arrange_walkie(int mode)
{
    using radio::radio_place;
    auto* stack = lv_obj_get_parent(s_freq_label);
    auto* status = lv_obj_get_parent(s_mode_label);
    auto* meter = lv_obj_get_parent(lv_obj_get_parent(s_left_fill));
    lv_obj_update_layout(stack);
    const int w = lv_obj_get_width(stack);
    const int h = lv_obj_get_height(stack);
    const int panel_h = lv_obj_get_height(s_control_panel);
    const int gap = 6;
    const int row = std::max(24, std::min(44, (h - 4 * gap) / 4));
    const bool levels = lv_obj_has_state(s_mod_label, LV_STATE_CHECKED);
    const int half = w / 2;
    const int panel_w = std::min(410, half - 2 * gap);
    const int panel_y = (h - panel_h) / 2;

    if (mode == 1)
    {
        // Inspection keeps both instruments beside the live control deck.
        const int x = half - panel_w - gap;
        const int step = row + gap;
        const int y = (h - 3 * step) / 2;
        radio_place(s_freq_label, x, y, panel_w, row);
        radio_place(s_mod_label, x, y + step, panel_w, row);
        radio_place(meter, x, y + 2 * step, panel_w, levels ? row : 8);
        radio_place(s_control_panel, half + gap, panel_y + 12, panel_w, LV_SIZE_CONTENT);
        radio_place(status, half + gap, panel_y - 16, panel_w, 24);
    }
    else if (mode == 2)
    {
        // Page between a channel masthead and a precision meter. Neither
        // selection changes the hit box of the monitor or the PTT button.
        const int deck = std::min(600, w - 2 * gap);
        const int x = (w - deck) / 2;
        const int available = h - panel_h - 4 * gap;
        const int readout = std::max(24, (available - 20) / 2);
        const int left = levels ? deck * 42 / 100 : deck * 60 / 100;
        radio_place(s_freq_label, x, gap, left - gap, readout);
        radio_place(s_mod_label, x + left, gap, deck - left, readout);
        radio_place(status, x, gap + readout, deck, 22);
        radio_place(meter, x, 2 * gap + readout + 22, deck, levels ? std::max(8, available - readout - 22) : 8);
        radio_place(s_control_panel, x, h - gap - panel_h, deck, LV_SIZE_CONTENT);
    }
    else
    {
        // The command list and status line stay in place. The level command
        // exchanges a slim baseline for a tall meter next to the readouts.
        const int deck = std::min(510, w - 2 * gap);
        const int x = (w - deck) / 2;
        const int usable = h - panel_h - 4 * gap;
        const int step = std::max(24, (usable - 22) / 2);
        const int left = deck * 55 / 100;
        radio_place(s_freq_label, x, gap, left, step);
        radio_place(s_mod_label, x, 2 * gap + step, left, step);
        radio_place(status, x + left + gap, gap, deck - left - gap, step);
        radio_place(meter, x + left + gap, 2 * gap + step, deck - left - gap, levels ? step + 12 : 6);
        radio_place(s_control_panel, x, h - gap - panel_h, deck, LV_SIZE_CONTENT);
    }

    const auto* big = w >= 470 ? &lv_font_montserrat_28 : &lv_font_montserrat_18;
    const auto* small = &lv_font_montserrat_14;
    lv_obj_set_style_text_font(s_freq_label, mode != 3 && !levels && w >= 380 ? big : small, 0);
    lv_obj_set_style_text_font(s_mod_label, levels && mode != 3 ? big : small, 0);
    lv_obj_update_layout(stack);
    for (auto* label : {s_freq_label, s_mod_label})
    {
        const auto line = lv_obj_get_style_text_font(label, LV_PART_MAIN)->line_height;
        lv_obj_set_style_pad_top(label, std::max(0, (lv_obj_get_height(label) - line) / 2), 0);
    }
}

void walkie_readout_event(lv_event_t* event)
{
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Walkie).interaction();
    if (radio::navigate_readouts(event, mode, 'f', s_freq_label, s_mod_label, s_monitor_row, root_key_event_cb))
        arrange_walkie(mode);
}
