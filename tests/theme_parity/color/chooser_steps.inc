if (route == 10 || route == 67 || route == 68)
{
    const auto* item = ui::skin::preview();
    const auto expected = *item;
    const auto unchanged = [&]()
    {
        assert(item->selected == expected.selected && item->valid && !item->confirming);
        assert(!std::strcmp(item->next, expected.next));
        assert(!std::strcmp(item->active, expected.active));
        assert(!std::strcmp(item->release, expected.release));
    };
    const auto focused = []()
    { return lv_group_get_focused(input_group()); };
    assert(first == chooser_button(false, route == 10));
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        assert(focused() == chooser_button(true, route == 10));
        save("wheel");
        native_encoder_input(-1, 0);
        settle();
        assert(focused() == first && !native_input_editing());
        save("restore");
        const auto press = []()
        {
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
        };
        if (route != 10)
        {
            native_encoder_input(1, 0);
            settle();
            press();
        }
        assert(focused() == chooser_button(false, true));
        press();
        assert(focused() == chooser_button(false, false));
        ui::skin::browse(2);
        unchanged();
        return;
    }

    const auto request = [&](const char* name)
    {
        chooser_focus_primary();
        auto* control = chooser_button(true, false);
        assert(focused() == control);
        lv_area_t area{};
        lv_obj_get_coords(control, &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, name);
        assert(focused() == chooser_button(false, true));
        unchanged();
    };
    save("start");
    key(mode == 1 ? 'i' : mode == 2 ? LV_KEY_RIGHT
                                    : '2',
        "move");
    assert(image() != start);
    assert(focused() == chooser_button(mode == 3, route == 10));
    unchanged();
    key(mode == 1 ? 'i' : mode == 2 ? LV_KEY_LEFT
                                    : '1',
        "return");
    assert(focused() == first);
    if (mode != 3)
    {
        auto* summary = chooser_summary();
        const auto entry = std::string(lv_label_get_text(summary));
        // Touch both halves independently. A left turn from card 1 must
        // wrap to the layout data, without inviting a write.
        for (int side : {1, 3})
        {
            lv_area_t bounds{};
            lv_obj_get_coords(summary, &bounds);
            const int x = bounds.x1 + (bounds.x2 - bounds.x1) * side / 4;
            const int y = (bounds.y1 + bounds.y2) / 2;
            native_pointer(x, y, 1);
            native_tick(60);
            native_pointer(x, y, 0);
            settle();
            const auto* text = lv_label_get_text(summary);
            assert((text == entry) == (side == 3));
            if (mode == 2 && side == 1)
                assert(std::strstr(text, "3/3") && std::strstr(text, "routes"));
            unchanged();
        }
    }
    if (route != 10 && !ui::skin::layout(Route::ThemeActivate).interaction())
    {
        // Isolated preview or restore. Navigation alone must not write.
        // The ordinary Use theme/Use Default button commits directly, and
        // the resulting sibling page must use native focus traversal.
        const int select = mode == 1 ? 'a' : mode == 2 ? LV_KEY_DOWN
                                                       : '2';
        key(select, "focus");
        assert(focused() == chooser_button(true, false));
        key(mode == 3 ? '1' : LV_KEY_UP, "back");
        assert(focused() == first);
        ui::skin::browse(2);
        unchanged();
        key(select, "select");
        auto* button = chooser_button(true, false);
        assert(focused() == button);
        lv_area_t bounds{};
        lv_obj_get_coords(button, &bounds);
        touch((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2, "commit");
        assert(focused() == chooser_button(false, false));
        ui::skin::browse(2);
        assert(item->selected != expected.selected && ui::skin::next_console() == item->selected);
        assert(std::strcmp(item->next, expected.next) && !std::strcmp(item->active, expected.active));
        assert(!ui::skin::layout(item->selected ? Route::Restore : Route::Preview).interaction());
        chooser_focus_primary();
        key(LV_KEY_ENTER, "resume");
        assert(focused() == chooser_button(false, false));
        ui::skin::browse(2);
        unchanged();
        return;
    }
    if (route != 10) request("review");
    else
    {
        key(LV_KEY_ENTER, "cancel");
        assert(focused() == chooser_button(false, false));
        unchanged();
        chooser_focus_primary();
        chooser_input(LV_KEY_ENTER);
    }
    key(LV_KEY_ESC, "back");
    assert(focused() == chooser_button(false, false));
    // Re-read the real media. Merely checking a cached preview would miss
    // accidental writes on navigation, tap, cancel and Escape.
    ui::skin::browse(2);
    unchanged();
    request("again");
    const auto choice = ui::skin::layout(Route::ThemeActivate).interaction();
    key(choice == 1 ? 'a' : choice == 2 ? LV_KEY_DOWN
                                        : '2',
        "select");
    assert(focused() == chooser_button(true, true));
    unchanged();
    key(LV_KEY_ENTER, "commit");
    assert(focused() == chooser_button(false, false));
    ui::skin::browse(2);
    assert(item->selected == !expected.selected && ui::skin::next_console() == item->selected);
    assert(!std::strcmp(item->active, expected.active) && std::strcmp(item->next, expected.next));
    assert(!std::strcmp(item->release, expected.release));

    // Changing the active slot from Menu must require a second approval.
    const auto before = *item;
    chooser_input('m');
    chooser_input(LV_KEY_ENTER);
    assert(focused() == chooser_button(false, true));
    chooser_input(LV_KEY_ENTER);
    ui::skin::browse(2);
    assert(item->selected == before.selected && !std::strcmp(item->next, before.next));
    chooser_input('m');
    chooser_input(LV_KEY_ENTER);
    chooser_input(LV_KEY_DOWN);
    assert(focused() == chooser_button(true, true));
    chooser_input(LV_KEY_ENTER);
    ui::skin::browse(2);
    assert(item->selected && ui::skin::next_alternate());
    assert(!std::strcmp(item->release, expected.release) && !std::strcmp(item->active, expected.active));

    // Withdraw the card with confirmation already focused. Deliver the
    // queued click before the 250 ms poll gets a chance to replace it.
    chooser_focus_primary();
    chooser_input(LV_KEY_ENTER);
    chooser_input(LV_KEY_DOWN);
    auto* commit = chooser_button(true, true);
    assert(focused() == commit);
    insert_card(false);
    lv_obj_send_event(commit, LV_EVENT_CLICKED, nullptr);
    assert(!item->valid);
    insert_card(true);
    ui::skin::browse(0);
    assert(item->selected && ui::skin::next_alternate());
    assert(!std::strcmp(item->release, expected.release));
    return;
}
