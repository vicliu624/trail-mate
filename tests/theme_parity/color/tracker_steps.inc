// Included by page_input once the native keyboard, wheel and pointer are ready.
if (route == 51)
{
    tracker_fixture();
    settle();
    assert(tracker_probe() == 0 && tracker_probe(4) && native_input_editing());
    if (wheel)
    {
        const auto initial = tracker_data();
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(tracker_probe() == 1 && tracker_data() != initial);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(tracker_probe() == 0 && tracker_data() == initial && tracker_probe(4));
        assert(tracker_probe(5) == 0 && tracker_probe(6) == 0 && native_input_editing());
        return;
    }
    save("start");
    key(LV_KEY_DOWN, "move");
    assert(tracker_probe() == (mode == 2 ? 2 : 1));
    key(mode == 3 ? 'f' : 'i', "view");
    if (mode == 3) assert(tracker_data() == "Summit.csv");
    else assert(tracker_probe(1));
    auto point = tracker_point(mode == 3 ? 3 : 2);
    touch(point.x, point.y, "tap");
    assert(!tracker_probe(1) && !tracker_probe(3));
    assert(tracker_probe() == mode);
    const auto selected = tracker_data();
    key(LV_KEY_ENTER, "actions");
    assert(tracker_probe(3));
    key(LV_KEY_ESC, "return");
    assert(!tracker_probe(3) && tracker_probe(4) && tracker_data() == selected);
    key('r', "arm");
    assert(tracker_probe(2) && !tracker_probe(7) && !tracker_probe(5) && !tracker_probe(6));
    key(LV_KEY_ENTER, "recording");
    assert(tracker_probe(7) && tracker_probe(5) == 1 && !tracker_probe(6));
    assert(tracker_data() == selected && tracker_probe(4) && tracker_probe(9) == 9);
    key('r', "stop-arm");
    assert(tracker_probe(2) && tracker_probe(7) && !tracker_probe(6));
    point = tracker_point(0);
    touch(point.x, point.y, "stopped");
    assert(!tracker_probe(7) && tracker_probe(4) && tracker_probe(5) == 1 && tracker_probe(6) == 1);
    point = tracker_point(1);
    touch(point.x, point.y, "routes");
    assert(tracker_probe(8));
    key('t', "tracks");
    assert(!tracker_probe(8) && tracker_data() == selected && tracker_probe(4));
    assert(tracker_probe(5) == 1 && tracker_probe(6) == 1 && tracker_probe(9) == 9);
    return;
}
