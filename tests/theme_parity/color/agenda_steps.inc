if (route == 76)
{
    assert(agenda_probe(0) == 0 && agenda_probe(1) == 0 && agenda_probe(4) == 1);
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(agenda_probe(0) == 1 && agenda_probe(4) == 2 && image() != start);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(agenda_probe(0) == 0 && agenda_probe(4) == 1 && lv_group_get_focused(input_group()) == first);
        return;
    }
    save("start");
    key(LV_KEY_DOWN, "move");
    assert(agenda_probe(0) == 1 && agenda_probe(4) == 2);
    key(LV_KEY_RIGHT, "shift");
    if (mode == 1) assert(agenda_probe(1) == 1 && agenda_probe(3) == 0);
    if (mode == 2) assert(agenda_probe(1) == 7 && agenda_probe(4) == 12);
    if (mode == 3) assert(agenda_probe(1) == 29 && agenda_probe(4) == 15);
    auto point = agenda_tap(mode - 1);
    touch(point.x, point.y, "select");
    if (mode == 1) assert(agenda_probe(1) == 2 && agenda_probe(4) == 10);
    if (mode == 2) assert(agenda_probe(1) == 9 && agenda_probe(4) == 14);
    if (mode == 3) assert(agenda_probe(1) == -2 && agenda_probe(4) == 1);
    key('t', "today");
    assert(agenda_probe(1) == 0 && agenda_probe(4) == 1);
    const int count = agenda_probe(3);
    point = agenda_tap(0);
    touch(point.x, point.y, "more");
    assert(agenda_probe(4) == count + 1);
    key(LV_KEY_END, "last");
    const int last = agenda_probe(3);
    assert(agenda_probe(0) == last - 1 && agenda_probe(4) == count + last);
    key(mode == 3 ? '0' + last : LV_KEY_ENTER, "detail");
    assert(agenda_probe(2) == 1 && agenda_probe(5) == count + last);
    key(LV_KEY_ESC, "resume");
    assert(agenda_probe(0) == last - 1 && agenda_probe(4) == count + last);
    key('d', "date");
    assert(agenda_probe(2) == 2);
    key(LV_KEY_ESC, "cancel");
    assert(agenda_probe(2) == 0 && agenda_probe(4) == count + last);
    key(mode == 1 ? LV_KEY_LEFT : mode == 2 ? '4'
                                            : '1',
        "task");
    if (mode == 1) assert(agenda_probe(1) == -1 && agenda_probe(3) == 0);
    if (mode == 2) assert(agenda_probe(1) == 1 && agenda_probe(3) == 0);
    if (mode == 3) assert(agenda_probe(2) == 1 && agenda_probe(5) == count + 1);
    return;
}
