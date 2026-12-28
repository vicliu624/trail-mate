if (route == 71 || route == 72)
{
    const bool voice = route == 71;
    const auto controls = voice ? walkie_controls : sstv_controls;
    const auto view = controls();
    auto* group = input_group();
    const int meter_width = lv_obj_get_width(view.meter);
    const int meter_height = lv_obj_get_height(view.meter);
    const int picture_width = voice ? 0 : lv_obj_get_width(view.picture);
    const auto radio_verify = [&](lv_obj_t* expected, bool levels, bool active)
    {
        assert(native_page_value() == original && group == input_group() && !native_input_editing());
        assert(lv_group_get_focused(group) == expected && controls().active == active);
        assert(lv_obj_has_state(view.level, LV_STATE_CHECKED) == levels);
        assert(lv_obj_has_state(view.primary, LV_STATE_CHECKED) != levels);
        assert(lv_obj_is_visible(view.meter) && lv_obj_is_visible(view.action));
        assert(!lv_obj_has_state(view.action, LV_STATE_DISABLED));
        const bool resized = lv_obj_get_width(view.meter) != meter_width || lv_obj_get_height(view.meter) != meter_height;
        assert(resized == levels);
        if (!voice)
        {
            assert(lv_obj_is_visible(view.picture));
            assert((lv_obj_get_width(view.picture) != picture_width) == (levels && mode != 2));
        }
    };
    const auto radio_touch = [&](lv_obj_t* obj, const char* name)
    {
        lv_area_t area;
        lv_obj_get_coords(obj, &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, name);
    };
    radio_verify(view.primary, false, false);
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(image() != start);
        radio_verify(view.level, true, false);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        radio_verify(first, false, false);
        return;
    }

    save("start");
    key(mode == 1 ? 'v' : mode == 2 ? LV_KEY_RIGHT
                                    : '2',
        "move");
    assert(image() != start);
    radio_verify(view.level, true, false);
    key(mode == 1 ? (voice ? 'f' : 'i') : mode == 2 ? LV_KEY_LEFT
                                                    : '1',
        "return");
    radio_verify(view.primary, false, false);
    radio_touch(voice ? view.level : view.meter, "touch");
    radio_verify(view.level, true, false);
    key(mode == 3 ? '3' : LV_KEY_NEXT, "control");
    radio_verify(view.action, true, false);
    if (voice)
    {
        // The simulator owns the hardware PTT path. Readouts cannot key it.
        native_key_state(' ', 1);
        settle();
        save("active");
        radio_verify(view.action, true, true);
        native_key_state(' ', 0);
        settle();
        save("restore");
    }
    else
    {
        // preview_sstv advances on sys::millis_now(), independently of LVGL.
        // Freeze the RX click, then advance 6.6 s into its 12 s sample frame.
        sys::set_millis_provider([]() -> uint32_t
                                 { return 1000; });
        lv_area_t area;
        lv_obj_get_coords(view.action, &area);
        const int x = (area.x1 + area.x2) / 2;
        const int y = (area.y1 + area.y2) / 2;
        native_pointer(x, y, 1);
        native_tick(60);
        native_pointer(x, y, 0);
        settle();
        sys::set_millis_provider([]() -> uint32_t
                                 { return 7600; });
        settle();
        save("active");
        radio_verify(view.action, true, true);
        radio_touch(view.action, "restore");
        sys::set_millis_provider(nullptr);
    }
    radio_verify(view.action, true, false);
    native_keyboard_input(LV_KEY_PREV, 1);
    native_tick(48);
    native_keyboard_input(LV_KEY_PREV, 0);
    settle();
    radio_verify(view.level, true, false);
    key(LV_KEY_ESC, "back");
    radio_verify(first, false, false);
    return;
}
