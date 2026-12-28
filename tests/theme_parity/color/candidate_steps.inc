#include "ui/widgets/text_candidate_data.h"
#include <algorithm>

// Each probe starts with the real Symbols toolbar button already activated.
template <class Key, class Touch>
static void candidate_steps(int mode, lv_obj_t* textarea, Key key, Touch touch)
{
    namespace data = ui::widgets::text_candidates;
    constexpr auto symbols = data::CandidateSet::Symbols;
    const std::string draft = lv_textarea_get_text(textarea);
    const auto initial = lv_textarea_get_cursor_pos(textarea);
    assert(initial > 0 && initial == draft.size()); // The fixture starts with an ASCII draft.
    const std::size_t columns = lv_display_get_horizontal_resolution(nullptr) >= 420 ? 8 : 6;
    const std::size_t capacity = mode == 1 ? columns : mode == 2 ? columns * 4
                                                                 : 9;
    const auto focus = []()
    { return lv_group_get_focused(input_group()); };
    const auto tap = [&](const char* caption, const char* frame)
    {
        auto* button = owner(lv_screen_active(), caption);
        assert(button && lv_obj_is_visible(button));
        lv_area_t box{};
        lv_obj_get_coords(button, &box);
        touch((box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2, frame);
    };
    const auto check_page = [&](std::size_t offset, std::size_t selected)
    {
        auto* group = input_group();
        const auto count = std::min(capacity, data::count(symbols) - offset);
        assert(group && lv_group_get_obj_count(group) == count && selected < count);
        for (std::size_t i = 0; i < count; ++i)
        {
            auto* item = lv_group_get_obj_by_index(group, i);
            assert(item && lv_obj_is_visible(item));
            assert(owner(item, data::at(symbols, offset + i)) == item);
            if (i == selected) assert(focus() == item);
        }
    };
    check_page(0, 0);
    key(mode == 3 ? LV_KEY_DOWN : LV_KEY_RIGHT, "move");
    check_page(0, 1);
    key(mode == 1 ? LV_KEY_DOWN : mode == 2 ? 'n'
                                            : LV_KEY_RIGHT,
        "jump");
    const std::size_t column = mode == 2 ? 1 : 0;
    check_page(capacity, column);

    // Exercise every intermediate group using real keypad events, keeping
    // only the last frame so that the two radios and T-Deck share a manifest.
    const auto last = (data::count(symbols) - 1) / capacity;
    for (std::size_t page = 2; page <= last; ++page)
    {
        native_keyboard_input('n', 1);
        native_tick(48);
        native_keyboard_input('n', 0);
        native_tick(48);
        check_page(page * capacity, column);
    }
    key(mode == 3 ? '9' : 'n', "last"); // The last numbered page has only one item.
    check_page(last * capacity, column);
    key(LV_KEY_ESC, "cancel");
    assert(focus() == textarea && draft == lv_textarea_get_text(textarea));
    assert(lv_textarea_get_cursor_pos(textarea) == initial);

    key(LV_KEY_LEFT, "cursor");
    const auto cursor = lv_textarea_get_cursor_pos(textarea);
    assert(cursor + 1 == initial);
    tap("Sym", "reopen");
    check_page(0, 0);
    tap("Next", "next");
    check_page(capacity, 0);
    key(mode == 3 ? '2' : LV_KEY_ENTER, "select");
    const auto* symbol = data::at(symbols, capacity + (mode == 3 ? 1 : 0));
    auto expected = draft;
    expected.insert(cursor, symbol);
    assert(focus() == textarea && expected == lv_textarea_get_text(textarea));
    assert(lv_textarea_get_cursor_pos(textarea) == cursor + 1);

    tap("Emoji", "emoji");
    assert(owner(focus(), data::emoji_at(0, 0)) == focus());
    key('c', "categories");
    assert(lv_group_get_obj_count(input_group()) == data::emoji_category_count());
    for (std::size_t i = 0; i < data::emoji_category_count(); ++i)
    {
        auto* item = lv_group_get_obj_by_index(input_group(), i);
        assert(item && owner(item, data::emoji_category_at(i)->title) == item);
        if (mode == 3)
        {
            const char digit[] = {static_cast<char>('1' + i), '\0'};
            assert(owner(item, digit) == item);
        }
    }
    // Jump a strip of categories, move one column in the matrix, or choose
    // Radio by number while a different category is focused.
    key(mode == 2 ? LV_KEY_RIGHT : LV_KEY_DOWN, "group");
    const int strip = lv_display_get_horizontal_resolution(nullptr) / 96;
    const int selected = mode == 1 ? strip : (mode == 2 ? 1 : 3);
    assert(focus() && lv_obj_is_visible(focus()));
    assert(owner(focus(), data::emoji_category_at(selected)->title) == focus());
    key(mode == 3 ? '2' : LV_KEY_ENTER, "choose");
    const auto* emoji = data::emoji_at(mode == 3 ? 1 : selected, 0);
    assert(owner(focus(), emoji) == focus() && expected == lv_textarea_get_text(textarea));
    tap(emoji, "insert");
    expected.insert(cursor + std::strlen(symbol), emoji);
    assert(focus() == textarea && expected == lv_textarea_get_text(textarea));
    const auto after = lv_textarea_get_cursor_pos(textarea);
    tap("Sym", "again");
    tap("Close", "close");
    assert(focus() == textarea && expected == lv_textarea_get_text(textarea));
    assert(lv_textarea_get_cursor_pos(textarea) == after);
}
