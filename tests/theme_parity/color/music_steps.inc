if (route == 77)
{
    using ui::music_page::View;
    auto* page = ui::music_page::state();
    assert(page && page->view == View::Playing && page->snapshot.current.id == 1);
    const auto& snap = page->snapshot;
    assert(snap.playback == music::Playback::Playing && snap.current.duration_ms == 214000);
    const auto music_button = [](const char* name)
    {
        auto* control = owner(lv_screen_active(), name);
        assert(control && lv_obj_is_visible(control));
        return control;
    };
    const auto music_focused = []()
    { return lv_group_get_focused(input_group()); };
    const auto music_tap = [&](lv_obj_t* control, const char* frame)
    {
        lv_area_t area{};
        lv_obj_get_coords(control, &area);
        lv_point_t point{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
        assert(lv_obj_hit_test(control, &point));
        touch(point.x, point.y, frame);
    };
    const auto music_check_seek = [&](uint32_t target)
    {
        assert(page->request.action == music::Action::Seek && page->request.value == static_cast<int32_t>(target));
        assert(snap.position_ms >= target && snap.position_ms <= target + 1000);
        assert(page->progress && lv_slider_get_value(page->progress) ==
                                     static_cast<int64_t>(snap.position_ms) * 1000 / snap.current.duration_ms);
    };
    const char* entry = mode == 1 ? "Pause" : mode == 2 ? "Shelf"
                                                        : "2: 50%";
    assert(first == music_button(entry));
    if (wheel)
    {
        const auto music_press = []()
        {
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
        };
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(music_focused() == music_button(mode == 1 ? "+10s" : mode == 2 ? LV_SYMBOL_PREV
                                                                              : "3: 75%"));
        assert(snap.current.id == 1 && snap.playback == music::Playback::Playing);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(music_focused() == first);
        music_press();
        if (mode == 1)
        {
            assert(snap.playback == music::Playback::Paused && music_focused() == first);
            music_press();
            assert(snap.playback == music::Playback::Playing && music_focused() == first);
        }
        else if (mode == 2)
        {
            assert(page->view == View::Shelf && page->selected == 1);
            native_encoder_input(1, 0);
            settle();
            assert(page->selected == 2 && snap.current.id == 1);
            music_press();
            assert(page->view == View::Playing && snap.current.id == 2 && music_focused() == music_button(entry));
        }
        else music_check_seek(snap.current.duration_ms / 2);
        assert(native_page_value() == original);
        return;
    }
    save("start");
    if (mode == 2)
    {
        key('q', "move");
        assert(page->view == View::Shelf && page->selected == 1 && snap.offset == 0);
        key(LV_KEY_RIGHT, "action");
        assert(snap.current.id == 1 && snap.offset == page->visible_rows);
        const auto target = snap.rows[0].id;
        assert(target > 1 && page->selected == target);
        music_tap(music_focused(), "result");
        assert(page->view == View::Playing && snap.current.id == target && page->request.action == music::Action::Play);
        assert(music_focused() == music_button(entry));
    }
    else
    {
        auto target = mode == 1 ? snap.position_ms + 10000 : snap.current.duration_ms / 4;
        key(mode == 1 ? ']' : '1', "move");
        music_check_seek(target);
        assert(music_focused() == music_button(mode == 1 ? "+10s" : "1: 25%"));
        auto* control = music_button(mode == 1 ? "-10s" : "3: 75%");
        target = mode == 1 ? snap.position_ms - 10000 : snap.current.duration_ms * 3 / 4;
        music_tap(control, "action");
        music_check_seek(target);
        assert(music_focused() == control);
        key('d', "result");
        assert(snap.current.id == 2 && music_focused() == control);
    }
    const auto playing_id = snap.current.id;
    auto* focused = music_focused();
    key(' ', "continue");
    assert(snap.playback == music::Playback::Paused && snap.current.id == playing_id && music_focused() == focused);
    const auto frozen = snap.position_ms;
    key('b', "library");
    assert(page->view == View::Library && snap.current.id == playing_id && snap.position_ms == frozen);
    music_tap(music_button("Playing"), "return");
    assert(page->view == View::Playing && snap.current.id == playing_id && snap.position_ms == frozen);
    assert(music_focused() == music_button(mode == 1 ? "Play" : entry));
    key(' ', "restore");
    assert(snap.playback == music::Playback::Playing && snap.current.id == playing_id && snap.position_ms >= frozen);
    assert(music_focused() == music_button(entry) && native_page_value() == original);
    return;
}
