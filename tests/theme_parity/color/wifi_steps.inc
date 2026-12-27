if (route == 58 || route == 60)
{
    using settings::ui::g_settings;
    using settings::ui::g_state;
    assert(first && g_state.modal_group == input_group());
    auto* list = lv_obj_get_parent(first);
    auto* caption = static_cast<lv_obj_t*>(lv_obj_get_user_data(list));
    const auto plan = ui::skin::layout(Route(route));
    const auto view = plan.width > 1 ? plan.width - 1 : mode;
    auto* second = lv_obj_get_child(list, 1);
    assert((lv_obj_get_y(first) == lv_obj_get_y(second)) == (view == 2));
    assert((lv_obj_get_x(first) < lv_obj_get_x(second)) == (view == 2));
    assert(lv_obj_has_flag(list, LV_OBJ_FLAG_SCROLLABLE) == (view == 3));
    assert((lv_obj_get_style_pad_left(first, LV_PART_MAIN) >= 24) == (mode == 3));
    if (view == 1)
    {
        auto* header = lv_obj_get_child(lv_obj_get_parent(list), -1);
        assert(lv_obj_has_flag(header, LV_OBJ_FLAG_CLICKABLE));
        assert(bool(std::strstr(lv_label_get_text(header), "[S]")) == (mode == 1));
    }
    const auto selected = [&](int index)
    {
        auto* row = lv_obj_get_child(list, index);
        assert(row && lv_group_get_focused(input_group()) == row);
        lv_area_t bounds{}, viewport{};
        lv_obj_get_coords(row, &bounds);
        lv_obj_get_content_coords(list, &viewport);
        assert(bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2);
        assert(bounds.x1 >= viewport.x1 && bounds.x2 <= viewport.x2);
        assert(lv_obj_has_state(row, LV_STATE_USER_1) == (index == 2));
        assert(!lv_obj_has_state(row, LV_STATE_CHECKED));
        auto* label = lv_obj_get_child(row, 0);
        assert((lv_label_get_text(label)[0] == '*') == (index == 2));
        if (route == 60 && plan.width == 3) assert(std::strstr(lv_label_get_text(label), "\n(-"));
        lv_area_t text{};
        lv_obj_get_coords(label, &text);
        assert(text.y1 >= bounds.y1 && text.y2 <= bounds.y2);
        assert(route == 58 ? g_settings.gps_init_baud == 38400 : g_settings.wifi_network_index == 2);
    };
    selected(0);
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        selected(1);
        assert(image() != start);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        selected(0);
        return;
    }
    save("start");
    key(mode == 1 ? 's' : mode == 2 ? ']'
                                    : '4',
        "move");
    selected(mode == 1 ? 2 : mode == 2 ? 4
                                       : 3);
    key(mode == 1 ? LV_KEY_HOME : mode == 2 ? '['
                                            : '1',
        "return");
    selected(0);
    settings_tap(caption, touch, "touch", 3);
    selected(mode == 2 ? 4 : 1);
    key(LV_KEY_END, "last");
    selected(route == 58 ? 6 : 5);
    key(LV_KEY_ESC, "closed");
    assert(!g_state.modal_root && !g_state.modal_group);
    assert(route == 58 ? g_settings.gps_init_baud == 38400 : g_settings.wifi_network_index == 2);
    if (route == 60)
    {
        settings_choices_fixture(60);
        settle();
        key(LV_KEY_END, "reopen");
        auto* focused = lv_group_get_focused(input_group());
        assert(std::strstr(lv_label_get_text(lv_obj_get_child(focused, 0)), "research 02"));
        settings_tap(focused, touch, "select");
        assert(!g_state.modal_root && g_settings.wifi_network_index == 5);
        return;
    }
    settings_choices_fixture(0);
    settle();
    save("gps");
    auto* panel = lv_obj_get_child(g_state.modal_root, 0);
    auto* title = lv_obj_get_child(panel, 0);
    auto* details = lv_obj_get_child(panel, ui::skin::layout(Route::SettingsDetail).reverse() ? 2 : 1);
    assert(std::strstr(lv_label_get_text(details), "Code:"));
    key(mode == 3 ? '8' : LV_KEY_RIGHT, "detail");
    const auto* reading = mode == 1 ? ">  Supported:" : mode == 2 ? "Fix:"
                                                                  : ">8  Poll:";
    assert(std::strstr(lv_label_get_text(details), reading));
    key(LV_KEY_ENTER, "refresh");
    assert(g_state.modal_root && std::strstr(lv_label_get_text(details), reading));
    settings_tap(title, touch, "restore", 1);
    assert(std::strstr(lv_label_get_text(details), mode == 3 ? ">7  Last RX:" : "Code:"));
    key(LV_KEY_ESC, "exit");
    assert(!g_state.modal_root && !g_state.modal_group);
    return;
}
