#include "ui/widgets/text_candidate_data.h"

// The host opens the IME on an ASCII draft with its caret inside the first
// sentence. Keep the same frame names across all three interaction modes.
template <class Key, class Touch>
static void ime_steps(int mode, lv_obj_t* draft, Key key, Touch touch)
{
    namespace data = ui::widgets::text_candidates;
    const std::string before = lv_textarea_get_text(draft);
    const auto cursor = lv_textarea_get_cursor_pos(draft);
    const auto page = native_page_value();
    assert(before == "Meet at the trailhead" && cursor == 5);
    const auto focus = []
    { return lv_group_get_focused(input_group()); };
    const auto unchanged = [&]
    {
        assert(native_page_value() == page && lv_obj_is_visible(draft));
        assert(before == lv_textarea_get_text(draft) && cursor == lv_textarea_get_cursor_pos(draft));
    };
    const auto editing = [&](const char* caption)
    {
        unchanged();
        assert(focus() == draft);
        auto* button = owner(lv_screen_active(), caption);
        assert(button && lv_obj_is_visible(button));
        return button;
    };
    const auto matrix = [&](unsigned selected)
    {
        unchanged();
        auto* widget = focus();
        assert(widget && lv_obj_check_type(widget, &lv_buttonmatrix_class));
        assert(lv_obj_is_visible(widget) && lv_buttonmatrix_get_selected_button(widget) == selected);
        return widget;
    };
    const auto tap_mode = [&](const char* caption, const char* frame)
    {
        lv_area_t area{};
        lv_obj_get_coords(editing(caption), &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, frame);
        matrix(!std::strcmp(caption, "EN") ? 0 : 1);
    };
    const auto tap_cell = [&](unsigned id, const char* caption, const char* frame)
    {
        auto* widget = focus();
        assert(widget && lv_obj_check_type(widget, &lv_buttonmatrix_class));
        const char* label = lv_buttonmatrix_get_button_text(widget, id);
        assert(label && std::strstr(label, caption));
        // All tools in one row share a width. Count the real rows and cells,
        // including the optional script selector, instead of assuming pixels.
        const auto* map = lv_buttonmatrix_get_map(widget);
        unsigned rows = 1, row = 0, column = 0, columns = 0, index = 0;
        for (unsigned i = 0; map[i][0]; ++i)
        {
            if (!std::strcmp(map[i], "\n"))
            {
                ++rows;
                if (index <= id) columns = 0;
                continue;
            }
            if (index == id)
            {
                row = rows - 1;
                column = columns;
            }
            if (index <= id || row == rows - 1) ++columns;
            ++index;
        }
        assert(id < index && column < columns);
        lv_area_t box{};
        lv_obj_get_content_coords(widget, &box);
        const int x = box.x1 + lv_area_get_width(&box) * (2 * column + 1) / (2 * columns);
        const int y = box.y1 + lv_area_get_height(&box) * (2 * row + 1) / (2 * rows);
        touch(x, y, frame);
    };

    matrix(0);
    key(mode == 2 ? LV_KEY_DOWN : LV_KEY_RIGHT, "move");
    matrix(mode == 2 ? 2 : 1);
    key(LV_KEY_ESC, "cancel");
    editing("EN");
    click("EN");
    settle();
    matrix(0);
    // The shortcuts must work even when a different item has focus.
    key(LV_KEY_RIGHT, "choose");
    matrix(1);
    key(mode == 3 ? '2' : LV_KEY_ENTER, "number");
    editing("123");
    click("123");
    settle();
    matrix(1);
    key(mode == 3 ? LV_KEY_RIGHT : LV_KEY_LEFT, "back");
    matrix(mode == 3 ? 2 : 0);
    key(mode == 3 ? '1' : LV_KEY_ENTER, "english");
    editing("EN");

    tap_mode("EN", "touch-open");
    tap_cell(1, "123", "touch-number");
    tap_mode("123", "touch-reopen");
    tap_cell(0, "EN", "touch-english");
    tap_mode("EN", "dismiss-open");
    lv_area_t menu{};
    lv_obj_get_coords(matrix(0), &menu);
    assert(menu.y1 > 1);
    touch((menu.x1 + menu.x2) / 2, menu.y1 / 2, "outside");
    editing("EN");

    tap_mode("EN", "symbol-open");
    if (mode == 3) key('3', "symbols");
    else tap_cell(2, "Sym", "symbols");
    unchanged();
    auto* symbol = focus();
    assert(symbol && owner(symbol, data::at(data::CandidateSet::Symbols, 0)) == symbol);
    key(LV_KEY_ESC, "resume");
    editing("EN");

    // Once closed, a numeric shortcut is just a typed character again.
    native_keyboard_input('3', 1);
    native_keyboard_input('3', 0);
    settle();
    auto expected = before;
    expected.insert(cursor, "3");
    assert(focus() == draft && expected == lv_textarea_get_text(draft));
    assert(lv_textarea_get_cursor_pos(draft) == cursor + 1);
    native_keyboard_input(LV_KEY_BACKSPACE, 1);
    native_keyboard_input(LV_KEY_BACKSPACE, 0);
    settle();
    editing("EN");
}
