#include "ui/localization.h"
#include "ui/screens/settings/settings_state.h"

// Drive the existing menu and controls, never replace the firmware's category
// table. Protocol and board capability determine which categories are present.
static int settings_index()
{
    const auto& state = settings::ui::g_state;
    auto* focused = lv_group_get_focused(input_group());
    for (size_t i = 0; i < state.item_count; ++i)
    {
        if (state.item_widgets[i].btn != focused) continue;
        assert(lv_obj_is_visible(focused));
        return static_cast<int>(i);
    }
    return -1;
}

template <class Touch>
static void settings_tap(lv_obj_t* obj, Touch touch, const char* frame, int quarter = 2)
{
    assert(obj && lv_obj_is_visible(obj));
    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    lv_point_t point{area.x1 + lv_area_get_width(&area) * quarter / 4, (area.y1 + area.y2) / 2};
    assert(lv_obj_hit_test(obj, &point));
    touch(point.x, point.y, frame);
}

template <class Key, class Touch>
static void settings_option_steps(int mode, Key key, Touch touch)
{
    const auto& state = settings::ui::g_state;
    key('m', "catalog");
    int next = 1;
    while (next < static_cast<int>(state.filter_count) &&
           lv_obj_has_flag(state.filter_buttons[next], LV_OBJ_FLAG_HIDDEN)) ++next;
    assert(next < static_cast<int>(state.filter_count));
    settings_tap(state.filter_buttons[next], touch, "category");
    assert(state.current_category == next && !lv_obj_is_visible(state.filter_panel));
    key(LV_KEY_HOME, "origin");
    assert(settings_index() == 0);
    auto* status = static_cast<lv_obj_t*>(lv_obj_get_user_data(state.list_panel));
    if (mode == 1)
    {
        auto* row = state.item_widgets[0].btn;
        const int height = lv_obj_get_height(row);
        key(' ', "action");
        assert(settings_index() == 0 && lv_obj_has_state(row, LV_STATE_USER_2));
        assert(lv_obj_get_height(row) < height);
        lv_area_t viewport{}, bounds{};
        lv_obj_get_content_coords(state.list_panel, &viewport);
        for (size_t i = 0; i < state.item_count; ++i)
        {
            lv_obj_get_coords(state.item_widgets[i].btn, &bounds);
            assert(bounds.y1 > viewport.y2 || (bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2));
        }
        settings_tap(status, touch, "restore");
        assert(!lv_obj_has_state(row, LV_STATE_USER_2) && lv_obj_get_height(row) == height);
    }
    else if (mode == 2)
    {
        key(']', "action");
        assert(settings_index() >= 2 && !(settings_index() % 2));
        settings_tap(status, touch, "restore", 1);
    }
    else
    {
        key('3', "action");
        assert(settings_index() == 2 && !state.modal_root);
        key('1', "restore");
    }
    assert(settings_index() == 0 && !state.modal_root);
}

template <class Key, class Touch>
static void settings_filter_steps(int mode, Key key, Touch touch)
{
    const auto& state = settings::ui::g_state;
    assert(state.current_category == 0 && !lv_obj_is_visible(state.filter_panel));
    key(LV_KEY_DOWN, "option");
    const int index = settings_index();
    assert(index > 0);
    const auto* identity = state.item_widgets[index].def;
    key('m', "catalog");
    assert(lv_obj_is_visible(state.filter_panel) && lv_group_get_focused(input_group()) == state.filter_buttons[0]);
    if (mode == 3)
    {
        auto* caption = lv_obj_get_child(lv_obj_get_parent(state.filter_panel), 0);
        assert(lv_obj_check_type(caption, &lv_label_class) && !lv_obj_has_flag(caption, LV_OBJ_FLAG_CLICKABLE));
        assert(std::strstr(lv_label_get_text(caption), ::ui::i18n::tr(identity->label)));
        assert(lv_obj_get_width(caption) + lv_obj_get_width(state.filter_panel) == lv_obj_get_width(state.content));
    }
    key(mode == 2 ? LV_KEY_DOWN : LV_KEY_RIGHT, "move");
    auto* focused = lv_group_get_focused(input_group());
    int selected = -1;
    unsigned ordinal = 0;
    for (size_t i = 0; i < state.filter_count; ++i)
    {
        if (lv_obj_has_flag(state.filter_buttons[i], LV_OBJ_FLAG_HIDDEN)) continue;
        ++ordinal;
        if (state.filter_buttons[i] != focused) continue;
        selected = static_cast<int>(i);
        break;
    }
    assert(selected > 0 && ordinal == (mode == 2 ? 3u : 2u));
    assert(state.current_category == (mode == 1 ? selected : 0));
    key(mode == 3 ? '2' : LV_KEY_ENTER, "choose");
    assert(!lv_obj_is_visible(state.filter_panel) && state.current_category == selected && settings_index() >= 0);
    key('m', "reopen");
    assert(lv_group_get_focused(input_group()) == state.filter_buttons[selected]);
    settings_tap(state.filter_buttons[0], touch, "restore");
    assert(state.current_category == 0 && settings_index() >= 0);
    if (mode == 2) assert(state.item_widgets[settings_index()].def == identity);
    key('m', "again");
    key(LV_KEY_RIGHT, "preview");
    assert(mode == 1 ? state.current_category != 0 : state.current_category == 0);
    key(LV_KEY_ESC, "close");
    assert(!lv_obj_is_visible(state.filter_panel) && state.current_category == 0 && !state.modal_root);
    assert(settings_index() >= 0);
    if (mode <= 2) assert(state.item_widgets[settings_index()].def == identity);
}
