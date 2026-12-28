if (route == 69)
{
    auto* status = usb_input_control(0);
    auto* guide = usb_input_control(1);
    assert(first == status && original == 2);
    const auto check = [&](lv_obj_t* focus, const char* message, bool active)
    {
        assert(native_page_value() == original && lv_group_get_focused(input_group()) == focus);
        assert(usb_input_control(0) == status && usb_input_control(1) == guide);
        assert(lv_obj_get_style_outline_width(focus, LV_PART_MAIN) == 2);
        assert(std::strstr(lv_label_get_text(status), message));
        const auto* hint = lv_label_get_text(guide);
        const auto* back = std::strstr(hint, "Press Back to exit USB mode");
        const auto* eject = std::strstr(hint, "Eject on computer first");
        const auto* finish = std::strstr(hint, "Finish any transfers");
        assert(back && (active ? eject && eject < back : !eject));
        assert((active && focus == guide) ? finish && finish < eject : !finish);
        assert(!!std::strstr(hint, "USB Idle") == !active);
        lv_area_t bounds{}, left{}, right{};
        lv_obj_get_content_coords(lv_obj_get_parent(status), &bounds);
        lv_obj_get_coords(status, &left);
        lv_obj_get_coords(guide, &right);
        for (const auto& row : {left, right})
        {
            assert(row.x1 >= bounds.x1 && row.x2 <= bounds.x2);
            assert(row.y1 >= bounds.y1 && row.y2 <= bounds.y2);
        }
        assert(mode == 1 ? left.x2 < right.x1 : left.y2 < right.y1);
    };
    check(status, "USB Active", true);
    if (wheel)
    {
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        check(guide, "USB Active", true);
        assert(image() != start);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        check(status, "USB Active", true);
        native_encoder_input(1, 0);
        native_encoder_input(1, 0);
        settle();
        assert(lv_group_get_focused(input_group()) == usb_input_control(2));
        native_encoder_input(0, 1);
        native_tick(48);
        native_encoder_input(0, 0);
        settle();
        assert(native_page_value() == 10);
        usb_input_update(0);
        return;
    }
    save("start");
    key(mode == 1 ? 'i' : mode == 2 ? ']'
                                    : '2',
        "move");
    check(guide, "USB Active", true);
    assert(image() != start);
    key(mode == 1 ? 'i' : mode == 2 ? '['
                                    : '1',
        "return");
    check(status, "USB Active", true);
    lv_area_t hit{};
    lv_obj_get_coords(guide, &hit);
    touch((hit.x1 + hit.x2) / 2, (hit.y1 + hit.y2) / 2, "touch");
    check(guide, "USB Active", true);
    usb_input_update(1);
    settle();
    save("refresh");
    check(guide, "Waiting for host...", true);
    usb_input_update(2);
    settle();
    save("error");
    check(guide, "SD busy", false);
    usb_input_update(3);
    settle();
    save("recover");
    check(guide, "USB host connected", true);
    if (mode == 2)
    {
        usb_input_update(4);
        settle();
        settle();
        save("exit");
    }
    else
        key(mode == 1 ? LV_KEY_ESC : LV_KEY_BACKSPACE, "exit");
    assert(native_page_value() == 10);
    usb_input_update(0);
    return;
}
