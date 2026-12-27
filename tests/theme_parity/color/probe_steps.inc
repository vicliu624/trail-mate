if (route == 55 || route == 56)
{
    const bool detail = route == 56;
    auto* group = input_group();
    assert(first == probe_input_target(detail ? 4 : 0));
    assert(!probe_input_state(0) && !probe_input_state(2));
    const auto tap_result = [&](int slot)
    {
        lv_area_t area{};
        lv_obj_get_coords(probe_input_target(slot), &area);
        const int x = (area.x1 + area.x2) / 2;
        const int y = (area.y1 + area.y2) / 2;
        native_pointer(x, y, 1);
        native_tick(60);
        native_pointer(x, y, 0);
        settle();
    };
    const auto tap = [&](int slot, const char* name)
    {
        lv_area_t area{};
        lv_obj_get_coords(probe_input_target(slot), &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, name);
    };
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(lv_group_get_focused(group) == probe_input_target(detail ? 5 : 1));
        assert(image() != start && !probe_input_state(2));
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(lv_group_get_focused(group) == first && !native_input_editing());
        assert(!probe_input_state(0) && !probe_input_state(2));
        native_encoder_input(1, 0);
        settle();
        const auto press = []()
        {
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
        };
        press();
        if (!detail)
        {
            assert(probe_input_state(0) == 1 && !!probe_input_state(1) == !!probe_input_state(4));
        }
        else if (mode == 1)
        {
            assert(probe_input_state(0) == 1 && lv_group_get_focused(group) == probe_input_target(5));
            press();
            assert(probe_input_state(0) == 2 && lv_group_get_focused(group) == probe_input_target(5));
        }
        else
            assert(probe_input_state(1) == 2 && !probe_input_state(0));
        assert(!probe_input_state(2));
        return;
    }

    save("start");
    if (detail)
    {
        key(mode == 3 ? '2' : LV_KEY_RIGHT, "move");
        assert(probe_input_state(0) == (mode == 1 ? 1 : 0));
        assert(probe_input_state(1) == (mode == 1 ? 1 : 2));
    }
    else
    {
        key(mode == 1 ? LV_KEY_DOWN : mode == 2 ? LV_KEY_RIGHT
                                                : '6',
            "move");
        assert(probe_input_state(0) == (mode == 1 ? 1 : mode == 2 ? 4
                                                                  : 5));
    }
    const int selected = probe_input_state(0);
    auto* focused = lv_group_get_focused(group);
    probe_input_update();
    settle();
    save("refresh");
    assert(probe_input_state(0) == selected && focused == lv_group_get_focused(group));
    if (detail)
    {
        tap(4, "touch");
        assert(!probe_input_state(0) && probe_input_state(1) == 1);
        if (mode == 3)
        {
            key('3', "review");
            assert(lv_group_get_focused(group) == probe_input_target(-1));
            assert(!probe_input_state(2));
            key(LV_KEY_ENTER, "confirm");
        }
        else
        {
            key(LV_KEY_RIGHT, "review");
            tap(-1, "confirm");
        }
    }
    else
    {
        tap(mode == 1 ? 5 : 4, "touch");
        const int moved = mode == 1 ? 4 : mode == 2 ? 0
                                                    : 1;
        assert(probe_input_state(0) == moved);
        key(LV_KEY_ENTER, "review");
        assert(probe_input_state(0) == moved && !!probe_input_state(1) == !!probe_input_state(4) && !probe_input_state(2));
        tap(-1, "confirm");
    }
    assert(probe_input_state(2));
    const int target = probe_input_state(0);
    probe_input_update();
    settle();
    save("update");
    assert(probe_input_state(2) && probe_input_state(0) == target);
    key(LV_KEY_ESC, "return");
    assert(!probe_input_state(2) && !!probe_input_state(1) == !!probe_input_state(4) && probe_input_state(0) == target);
    if (probe_input_state(4))
    {
        native_keyboard_input(LV_KEY_ESC, 1);
        native_tick(48);
        native_keyboard_input(LV_KEY_ESC, 0);
        settle();
    }
    assert(!probe_input_state(1) && probe_input_state(0) == target && native_page_value() == original);
    assert(lv_group_get_focused(group) == probe_input_target(target - probe_input_state(3)));
    if (!detail && mode == 1)
    {
        const int first_index = probe_input_state(3);
        assert(first_index != target);
        tap_result(0);
        assert(probe_input_state(0) == first_index && !probe_input_state(1) && !probe_input_state(2));
        tap_result(0);
        assert(probe_input_state(0) == first_index && !!probe_input_state(1) == !!probe_input_state(4) && !probe_input_state(2));
    }
    return;
}
