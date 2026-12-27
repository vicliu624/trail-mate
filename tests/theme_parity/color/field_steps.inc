if (route == 41 || route == 59 || route == 61)
{
    using settings::ui::g_state;
    assert(first && first == g_state.modal_textarea && g_state.modal_group == input_group());
    const auto* item = g_state.editing_item;
    const auto count = lv_group_get_obj_count(input_group());
    auto* commit = lv_group_get_obj_by_index(input_group(), count - 2);
    auto* cancel = lv_group_get_obj_by_index(input_group(), count - 1);
    auto* actions = lv_obj_get_parent(commit);
    auto* title = lv_obj_get_child(lv_obj_get_parent(actions), 0);
    assert(lv_obj_get_parent(cancel) == actions && lv_obj_is_visible(commit) && lv_obj_is_visible(cancel));
    assert(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(actions)) == static_cast<unsigned>(mode));
    const auto position = lv_textarea_get_cursor_pos(first);
    const auto focused = [&]()
    { return lv_group_get_focused(input_group()); };
    const auto command_hints = [&](bool visible)
    {
        if (mode != 3) return;
        assert((lv_label_get_text(title)[0] == '0') == visible);
        assert((lv_label_get_text(lv_obj_get_child(commit, 0))[0] == '1') == visible);
        assert((lv_label_get_text(lv_obj_get_child(cancel, 0))[0] == '2') == visible);
    };
    command_hints(false);
    const auto protected_field = [&]()
    {
        if (route != 41) return;
        assert(lv_textarea_get_password_mode(first) && !lv_textarea_get_password_show_time(first));
        assert(!std::strpbrk(lv_label_get_text(lv_textarea_get_label(first)), "x1"));
        const char* snapshot = native_snapshot();
        assert(!std::strstr(snapshot, item->text_value));
        assert(!std::strstr(snapshot, lv_textarea_get_text(first)));
        assert(!std::strstr(snapshot, lv_label_get_text(lv_textarea_get_label(first))));
    };
    protected_field();
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        protected_field();
        save("wheel");
        assert(focused() != first && image() != start);
        native_encoder_input(-1, 0);
        settle();
        protected_field();
        save("restore");
        assert(focused() == first && lv_textarea_get_cursor_pos(first) == position);
        return;
    }

    lv_area_t field{}, action{}, other{};
    lv_obj_get_coords(first, &field);
    lv_obj_get_coords(commit, &action);
    lv_obj_get_coords(cancel, &other);
    if (mode == 1) assert(field.x2 < action.x1 && action.y2 < other.y1);
    if (mode == 2) assert(action.x2 < other.x1 && action.y1 == other.y1);
    if (mode == 3) assert(action.y2 < other.y1 && action.x1 == other.x1);
    save("start");
    if (mode == 2)
    {
        settings_tap(title, touch, "move", 1);
        assert(focused() == first && lv_textarea_get_cursor_pos(first) == (route == 41 ? 0u : 5u));
        key(LV_KEY_DOWN, "return");
    }
    else
    {
        key(LV_KEY_UP, "move");
        assert(focused() == (mode == 1 ? commit : cancel));
        key(mode == 1 ? LV_KEY_LEFT : '0', "return");
    }
    assert(focused() == first && lv_textarea_get_cursor_pos(first) == position);
    key('1', "type");
    protected_field();
    assert(focused() == first && lv_textarea_get_cursor_pos(first) == position + 1);
    key(LV_KEY_DOWN, "actions");
    command_hints(true);
    assert(focused() == (mode == 3 ? commit : cancel));
    key(mode == 1 ? LV_KEY_UP : mode == 2 ? LV_KEY_LEFT
                                          : '2',
        "focus");
    assert(focused() == (mode == 3 ? cancel : commit));
    settings_tap(first, touch, "resume");
    assert(focused() == first);
    command_hints(false);
    protected_field();
    settings_tap(cancel, touch, "cancel");
    assert(!g_state.modal_root && !g_state.modal_group && native_page_value() == original);
    assert(!std::strcmp(item->text_value, route == 41 ? "xxxxxxxx" : "Moss Ridge"));

    // Reopen with a disposable backing buffer. Check the real length limit
    // and callback without writing extra frames or touching a preference.
    field_fixture(route);
    settle();
    const auto field_keypress = [&](int code)
    {
        native_keyboard_input(code, 1);
        native_tick(48);
        native_keyboard_input(code, 0);
        settle();
    };
    field_keypress('1');
    if (route == 59)
    {
        field_keypress('2');
        assert(!std::strcmp(lv_textarea_get_text(g_state.modal_textarea), "Moss Ridge1"));
        field_keypress(LV_KEY_BACKSPACE);
        field_keypress('3');
        field_keypress(mode == 1 ? LV_KEY_UP : LV_KEY_DOWN);
        if (mode == 2) field_keypress(LV_KEY_LEFT);
        assert(focused() == lv_group_get_obj_by_index(input_group(), lv_group_get_obj_count(input_group()) - 2));
        field_keypress(LV_KEY_ENTER);
        assert(!std::strcmp(item->text_value, "Moss Ridge3"));
    }
    else
    {
        if (route == 61)
        {
            // Fill the disposable SSID to 32 characters. A hidden scrollbar
            // must not prevent the viewport from tracking the caret.
            auto* field_obj = g_state.modal_textarea;
            for (int i = 11; i < 32; ++i)
            {
                native_keyboard_input('W', 1);
                native_keyboard_input('W', 0);
            }
            field_keypress(LV_KEY_HOME);
            assert(lv_textarea_get_cursor_pos(field_obj) == 0 && lv_obj_get_scroll_x(field_obj) == 0);
            field_keypress(LV_KEY_END);
            assert(lv_textarea_get_cursor_pos(field_obj) == 32 && lv_obj_get_scroll_x(field_obj) > 0);
        }
        field_keypress(LV_KEY_ESC);
        assert(!std::strcmp(item->text_value, route == 41 ? "xxxxxxxx" : "Moss Ridge"));
    }
    assert(!g_state.modal_root && !g_state.modal_group && native_page_value() == original);
    return;
}
