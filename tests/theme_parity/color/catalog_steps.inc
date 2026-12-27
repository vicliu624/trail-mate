// Exercise the actual page controls and use fixture probes only for inspection.
lv_obj_t* package_task_probe(int mode, int expected, bool active);
lv_obj_t* directory_task_probe(int mode, int expected, bool active);

static void catalog_visible_rows(int mode)
{
    if (mode != 1) return;
    auto* selected = lv_group_get_focused(input_group());
    auto* panel = lv_obj_get_parent(selected);
    lv_area_t viewport{};
    lv_obj_get_content_coords(lv_obj_get_parent(panel), &viewport);
    unsigned visible = 0;
    for (unsigned i = 0; i < lv_obj_get_child_count(panel); ++i)
    {
        auto* row = lv_obj_get_child(panel, i);
        lv_area_t bounds{};
        lv_obj_get_coords(row, &bounds);
        if (bounds.y2 < viewport.y1 || bounds.y1 > viewport.y2) continue;
        assert(bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2);
        assert(lv_obj_has_flag(lv_obj_get_child(row, -1), LV_OBJ_FLAG_HIDDEN) == (row != selected));
        ++visible;
    }
    assert(visible >= 2);
}

template <class Key, class Touch>
static void catalog_steps(int route, int mode, Key key, Touch touch)
{
    assert((route == 8 || route == 53) && mode >= 1 && mode <= 3);
    const auto tap = [&](lv_obj_t* control, const char* step)
    {
        lv_area_t area{};
        lv_obj_get_coords(control, &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, step);
    };
    if (route == 8)
    {
        catalog_visible_rows(mode);
        const auto command = mode == 1 ? 'r' : mode == 2 ? 'k'
                                                         : 's';
        key(command, "task");
        catalog_visible_rows(mode);
        tap(package_task_probe(mode, mode == 3 ? 1 : 2, true), "again");
        catalog_visible_rows(mode);
        package_task_probe(mode, mode == 1 ? 4 : mode == 2 ? 2
                                                           : 1,
                           false);
        key(command, "repeat");
        catalog_visible_rows(mode);
        package_task_probe(mode, mode == 1 ? 5 : mode == 2 ? 2
                                                           : 1,
                           true);
        key(LV_KEY_DOWN, "scan");
        catalog_visible_rows(mode);
        const int selected = mode == 1 ? 6 : mode == 2 ? 8
                                                       : 2;
        package_task_probe(mode, selected, true);
        key(LV_KEY_ENTER, "checked");
        assert(extension_probe() == -2);
        key(LV_KEY_ESC, "resume");
        assert(extension_probe(true) == selected);
        // K keeps only the three input packages. S must still compare the
        // current item against Japanese (+200 KB), not against itself.
        package_task_probe(mode, selected, true);
        catalog_visible_rows(mode);
        return;
    }

    key(mode == 1 ? 'w' : mode == 2 ? 'g'
                                    : 'x',
        "task");
    directory_task_probe(mode, mode == 1 ? 3 : mode == 2 ? 2
                                                         : 1,
                         true);
    key(LV_KEY_DOWN, "scan");
    tap(directory_task_probe(mode, mode == 1 ? 4 : mode == 2 ? 10
                                                             : 2,
                             true),
        "reset");
    directory_task_probe(mode, mode == 1 ? 1 : mode == 2 ? 10
                                                         : 2,
                         false);
}
