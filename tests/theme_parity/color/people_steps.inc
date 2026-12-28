// Continue after the original detail, actions and cancellation checks. The
// fixture changes only the underlying snapshot. All navigation uses devices.
lv_point_t contact_command_point();
int contact_probe(bool insert_newer = false);
int contact_reorder_probe(bool restore);
lv_point_t team_command_point();
void team_member_probe(bool available);

template <class Key, class Touch, class Save>
static void people_steps(int route, int mode, Key key, Touch touch, Save save)
{
    if (route == 42)
    {
        const auto count = contact_probe();
        const auto before = contact_index();
        assert(count >= 12);
        key(mode == 1 ? 'r' : mode == 2 ? '6'
                                        : 't',
            "seek");
        assert(contact_view() == 0 && contact_index() == (mode == 1 ? 0 : mode == 2 ? 5
                                                                                    : before));
        const auto point = contact_command_point();
        touch(point.x, point.y, "search");
        assert(contact_probe() == -1);
        for (const auto ch : std::string("ridge"))
        {
            native_keyboard_input(ch, 1);
            native_tick(48);
            native_keyboard_input(ch, 0);
            native_tick(48);
        }
        key(LV_KEY_ENTER, "match");
        assert(contact_probe() == 1 && contact_index() == 0);
        key('s', "refine");
        assert(contact_probe() == -1);
        native_keyboard_input('z', 1);
        native_tick(48);
        native_keyboard_input('z', 0);
        native_tick(48);
        key(LV_KEY_ENTER, "empty");
        assert(contact_probe() == 0 && contact_index() == -1);
        touch(point.x, point.y, "clear");
        assert(contact_probe() == count && contact_index() == 0);
        assert(contact_probe(true) == count + 1);
        if (mode == 1)
        {
            const auto latest = contact_reorder_probe(false);
            native_keyboard_input('r', 1);
            native_tick(48);
            native_keyboard_input('r', 0);
            settle();
            assert(contact_view() == 0);
            assert(contact_index() == latest);
            assert(contact_probe() == count + 1);
            assert(contact_reorder_probe(true) == 0);
        }
        return;
    }
    assert(route == 83 && team_route() == 83);
    const auto shortcut = mode == 1 ? 'l' : mode == 2 ? 'n'
                                                      : 'o';
    key(shortcut, "seek");
    const auto chosen = team_member_id();
    assert(chosen == (mode == 3 ? 0x308A41C8u : 0x308A41C0u));
    const auto index = team_focus();
    team_member_probe(true);
    settle();
    save("refresh");
    assert(team_focus() != index && team_member_id() == chosen);
    const auto point = team_command_point();
    touch(point.x, point.y, "retarget");
    assert(team_route() == 83 && team_member_id() == 0x308A41C6u);
    team_member_probe(false);
    settle();
    key(shortcut, "unavailable");
    assert(team_route() == 83 && team_member_id() == 0x308A41C6u);
}
