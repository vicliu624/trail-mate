// Retain the image descriptor and the twelve existing signal segments. Moving
// between receive views never copies the decoded pixels or touches the decoder.
void show_sstv_meter()
{
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Sstv).interaction();
    if (!mode || s_last_state == platform::ui::sstv::State::Error) return;
    lv_label_set_text_fmt(s_ui.label_ready, "%c  VU   %d/%d", mode == 1 ? 'V' : mode == 2 ? '>'
                                                                                          : '2',
                          std::max(0, s_last_meter_active), kMeterSegments);
}

void arrange_sstv(int mode)
{
    using radio::radio_place;
    const int w = s_layout.screen_w;
    const int h = s_layout.main_h;
    const bool levels = lv_obj_has_state(s_ui.label_ready, LV_STATE_CHECKED);
    const int gap = s_layout.large_touch ? 12 : 6;
    const int button = s_layout.large_touch ? 50 : std::min(32, std::max(22, (h - 54) / 4));
    const int progress = s_layout.large_touch ? 10 : 5;
    const int baseline = h - progress - 2 * gap;
    const int row = baseline - button;
    const int tool = s_layout.large_touch ? 128 : mode == 3 ? 68
                                                            : 52;

    if (mode == 3)
    {
        // A command strip below the received picture, with a single status
        // line and a vertical signal scale beside the picture.
        const int strip = w - tool - 4 * gap;
        const int width = strip * 55 / 100;
        const int side = levels ? w / 4 : std::max(24, w / 14);
        const int picture = row - 3 * gap - 20;
        radio_place(s_ui.img_box, gap, gap, w - 3 * gap - side, picture);
        radio_place(s_ui.meter_box, w - gap - side, gap, side, picture);
        radio_place(s_ui.label_state_sub, gap, row - gap - 20, w - 2 * gap, 20);
        radio_place(s_ui.label_mode, gap, row, width, button);
        radio_place(s_ui.label_ready, width + 2 * gap, row, strip - width, button);
        radio_place(s_ui.btn_rx, w - gap - tool, row, tool, button);
        radio_place(s_ui.progress, gap, h - gap - progress, w - 2 * gap, progress);
    }
    else
    {
        // Inspect widens the signal pane in place. Pages pins the image on
        // the right, and switches the left pane from status to the VU scale.
        const bool pages = mode == 2;
        const int width = std::max(150, pages ? w * 42 / 100 : levels ? w * 60 / 100
                                                                      : w / 3);
        const int x = pages ? gap : w - gap - width;
        const int y = gap + button + gap;
        const int line = 2 * lv_obj_get_style_text_font(s_ui.label_state_sub, LV_PART_MAIN)->line_height;
        const int meter_y = pages && levels ? y : y + line + gap;
        const int meter_h = std::max(12, row - gap - y - line - gap);
        const int scale = levels ? meter_h : std::min(meter_h, 16);
        radio_place(s_ui.img_box, pages ? width + 2 * gap : gap, gap, w - 3 * gap - width, h - 2 * gap);
        radio_place(s_ui.label_mode, x, gap, width, button);
        radio_place(s_ui.label_state_sub, x, pages && levels ? meter_y + scale + gap : y, width, line);
        radio_place(s_ui.meter_box, x, meter_y, width, scale);
        radio_place(s_ui.label_ready, x, row, width - tool - gap, button);
        radio_place(s_ui.btn_rx, x + width - tool, row, tool, button);
        radio_place(s_ui.progress, x, h - gap - progress, width, progress);
    }

    for (auto* label : {s_ui.label_mode, s_ui.label_ready})
        lv_obj_set_style_pad_top(label, std::max(0, (button - lv_obj_get_style_text_font(label, LV_PART_MAIN)->line_height) / 2), 0);

    lv_obj_update_layout(s_ui.meter_box);
    const int mw = lv_obj_get_content_width(s_ui.meter_box);
    const int mh = lv_obj_get_content_height(s_ui.meter_box);
    for (int i = 0; i < kMeterSegments; ++i)
    {
        if (mode == 3)
        {
            const int y = (kMeterSegments - i - 1) * mh / kMeterSegments;
            radio_place(s_ui.meter_segments[i], 1, y, mw - 2, std::max(1, mh / kMeterSegments - 1));
        }
        else
        {
            const int x = i * mw / kMeterSegments;
            radio_place(s_ui.meter_segments[i], x, 1, std::max(1, mw / kMeterSegments - 2), mh - 2);
        }
    }
}

void sstv_readout_event(lv_event_t* event)
{
    auto* object = lv_event_get_current_target_obj(event);
    if (object == s_ui.img_box || object == s_ui.meter_box)
    {
        auto* item = object == s_ui.img_box ? s_ui.label_mode : s_ui.label_ready;
        lv_obj_send_event(item, LV_EVENT_CLICKED, nullptr);
        return;
    }
    const auto mode = ::ui::skin::layout(::ui::skin::Route::Sstv).interaction();
    if (radio::navigate_readouts(event, mode, 'i', s_ui.label_mode, s_ui.label_ready, s_ui.btn_rx, root_key_event_cb))
        arrange_sstv(mode);
}
