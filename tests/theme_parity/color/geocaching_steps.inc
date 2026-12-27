if (route == 78)
{
    geocaching_check(0);
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(geocaching_slot(mode == 1 ? 3 : 1) && image() != start);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        geocaching_check(0);
        assert(lv_group_get_focused(input_group()) == first);
        return;
    }
    save("start");
    key(LV_KEY_DOWN, "move");
    geocaching_check(mode == 2 ? 2 : 1);
    auto tap = [&](int target, const char* name)
    {
        const auto spot = geocaching_tap(target);
        touch(spot.x, spot.y, name);
    };
    if (mode == 2) tap(3, "task");
    else key(mode == 1 ? 'c' : '5', "task");
    geocaching_check(mode == 2 ? 3 : 1, true, mode != 2);
    key(LV_KEY_ESC, "resume");
    geocaching_check(mode == 2 ? 3 : 1);
    if (mode == 3) key('7', "next");
    else tap(-1, "next");
    const unsigned next_index = mode == 2 ? 7 : mode == 3 ? 9
                                                          : 2;
    geocaching_check(next_index);
    key(mode == 3 ? '4' : LV_KEY_ENTER, "detail");
    geocaching_check(next_index, true);
    key(LV_KEY_ESC, "return");
    geocaching_check(next_index);
    key(mode == 3 ? '6' : LV_KEY_END, "last");
    geocaching_check(mode == 3 ? 0 : 9);
    tap(0, "select");
    geocaching_check(mode == 2 ? 8 : mode == 3 ? 0
                                               : 9,
                     true);
    key(LV_KEY_ESC, "back");
    geocaching_check(mode == 2 ? 8 : mode == 3 ? 0
                                               : 9);
    if (mode == 3) key('2', "saved");
    else tap(-2, "saved");
    geocaching_check(0, false, false, true);
    if (mode == 3) key('1', "discover");
    else tap(-3, "discover");
    geocaching_check(0);
    return;
}
