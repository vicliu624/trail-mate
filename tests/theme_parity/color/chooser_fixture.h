#pragma once

lv_obj_t* chooser_button(bool primary, bool decision);
lv_obj_t* chooser_summary();

static void chooser_input(int code)
{
    native_keyboard_input(code, 1);
    native_tick(48);
    native_keyboard_input(code, 0);
    settle();
}

static void chooser_focus_primary()
{
    // Ordinary LVGL keypad navigation uses NEXT. The opt-in review pages
    // explicitly handle DOWN, including when only their sibling is native.
    const auto route = ui::skin::preview()->selected ? Route::Restore : Route::Preview;
    chooser_input(ui::skin::layout(route).interaction() ? LV_KEY_DOWN : LV_KEY_NEXT);
    assert(chooser_button(true, false) == lv_group_get_focused(input_group()));
}

static void chooser_fixture(int route)
{
    // Boot in the authored slot, then schedule factory on this card for
    // preview and activation. Preserve the actual active A/B labels.
    if (route != 68) schedule_preview();
    extensions_fixture(route);
    settle();
    assert(chooser_button(false, false) == lv_group_get_focused(input_group()));
    if (route == 10)
    {
        chooser_focus_primary();
        chooser_input(LV_KEY_ENTER);
        assert(chooser_button(false, true) == lv_group_get_focused(input_group()));
    }
}
