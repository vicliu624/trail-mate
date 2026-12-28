// Included in page_input after the keyboard, pointer and frame helpers.
if (route == 73)
{
    const auto calculator_label = [](const char* text)
    {
        auto* control = owner(lv_screen_active(), text);
        assert(control && lv_obj_is_visible(control));
        return control;
    };
    const auto calculator_send = [](int code)
    {
        native_keyboard_input(code, 1);
        native_tick(48);
        native_keyboard_input(code, 0);
        settle();
    };
    const auto calculator_text = [&](const char* text)
    {
        while (*text) calculator_send(*text++);
    };
    const auto calculator_tap = [&](lv_obj_t* control, const char* frame)
    {
        lv_area_t area{};
        lv_obj_get_coords(control, &area);
        lv_point_t point{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
        assert(lv_obj_hit_test(control, &point));
        if (frame) touch(point.x, point.y, frame);
        else
        {
            native_pointer(point.x, point.y, 1);
            native_tick(60);
            native_pointer(point.x, point.y, 0);
            settle();
        }
    };
    auto* screen = calculator_label("0|");
    assert(first == calculator_label("7"));
    if (wheel)
    {
        const auto calculator_pressed = []()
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
        assert(image() != start && lv_group_get_focused(input_group()) == calculator_label("8"));
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(lv_group_get_focused(input_group()) == first);
        calculator_pressed();
        assert(calculator_label("7|") == screen);
        if (mode == 3) calculator_text("+1=9");
        // Reach the screen action by actual detents, in either panel order.
        for (int i = 0; i < 33 && lv_group_get_focused(input_group()) != screen; ++i)
        {
            native_encoder_input(-1, 0);
            settle();
        }
        assert(lv_group_get_focused(input_group()) == screen);
        calculator_pressed();
        if (mode == 1) assert(calculator_label("7 =") == screen);
        if (mode == 2) assert(calculator_label("TOOLS") == screen);
        if (mode == 3) assert(calculator_label("7+1|") == screen);
        assert(native_page_value() == original);
        return;
    }

    save("start");
    calculator_text("12+");
    calculator_tap(calculator_label("3"), "move");
    assert(calculator_label("12+3|") == screen);
    if (mode == 1)
    {
        assert(calculator_label("Preview    =   15") == screen);
        calculator_tap(screen, "action");
        assert(calculator_label("15") == screen);
        // Reading ANS during a preview must not replace the stored answer.
        calculator_text("a+2");
        assert(calculator_label("Preview    =   17") == screen);
        calculator_send(LV_KEY_BACKSPACE);
        calculator_send('2');
        assert(calculator_label("Preview    =   17") == screen);
        key(LV_KEY_ENTER, "result");
        assert(calculator_label("17") == screen);
        calculator_text("a+1");
        key('v', "continue");
        assert(calculator_label("18") == screen);
    }
    else if (mode == 2)
    {
        auto* digit = calculator_label("7");
        auto* slot = calculator_label("cos");
        calculator_tap(screen, "action");
        assert(calculator_label("%") == slot && calculator_label("7") == digit);
        calculator_tap(calculator_label("|<"), nullptr);
        assert(calculator_label("|12+3") == screen);
        calculator_tap(calculator_label(">|"), nullptr);
        assert(calculator_label("12+3|") == screen);
        calculator_tap(slot, nullptr);
        assert(calculator_label("12+3%|") == screen);
        key(LV_KEY_ENTER, "result");
        assert(calculator_label("12.03") == screen);
        calculator_tap(calculator_label("CE"), nullptr);
        calculator_tap(calculator_label("ANS"), nullptr);
        assert(calculator_label("ans|") == screen);
        calculator_send('=');
        assert(calculator_label("12.03") == screen);
        key('b', "continue");
        assert(calculator_label("cos") == slot && calculator_label("7") == digit);
    }
    else
    {
        calculator_text("=9");
        assert(calculator_label("9|") == screen && calculator_label("LAST   12+3 =") == screen);
        calculator_tap(screen, "action");
        assert(calculator_label("12+3|") == screen);
        calculator_send('4');
        key(LV_KEY_ENTER, "result");
        assert(calculator_label("46") == screen);
        calculator_send('0');
        key(LV_KEY_UP, "continue");
        assert(calculator_label("12+34|") == screen);
    }
    calculator_tap(calculator_label("AC"), "clear");
    assert(calculator_label("0|") == screen);
    if (mode == 3)
    {
        calculator_send(LV_KEY_UP);
        assert(calculator_label("LAST   --") == screen && calculator_label("0|") == screen);
    }
    calculator_text("1/0");
    if (mode == 1)
    {
        calculator_tap(screen, nullptr);
        assert(calculator_label("1/0|") == screen);
    }
    key('=', "error");
    assert(calculator_label("ERROR") == screen && calculator_label("SYNTAX OR MATH ERROR") == screen);
    calculator_tap(calculator_label("AC"), "restore");
    assert(calculator_label("0|") == screen && native_page_value() == original);
    return;
}
