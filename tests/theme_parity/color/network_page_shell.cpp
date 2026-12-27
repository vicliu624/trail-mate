#include "../../../modules/ui_shared/src/ui/screens/network/network_page_shell.cpp"

void network_fixture()
{
    navigate_to_address(kBuiltInFavourites[0].address, true);
}

void network_directory_fixture()
{
    static constexpr const char* names[] = {
        "Summit relay", "Lakeside post", "North pass", "Ridge radio", "Juniper",
        "Valley depot", "Beacon hill", "Pine shelter", "Glacier hut", "Base camp",
        "West bridge", "Field notes", "Canyon", "East trail", "Harbor watch", "South fork"};
    static constexpr auto kinds = std::array{rtdir::AnnounceAspect::LxmfPropagation,
                                             rtdir::AnnounceAspect::NomadNetworkNode,
                                             rtdir::AnnounceAspect::CallAudio,
                                             rtdir::AnnounceAspect::NomadNetworkNode};
    g_state.directory_mode = DirectoryMode::Announces;
    g_state.announces.clear();
    g_state.addresses.clear();
    for (unsigned i = 0; i < std::size(names); ++i)
    {
        auto& row = g_state.announces.emplace_back();
        row.valid = true;
        row.aspect = kinds[i % kinds.size()];
        row.hops = 1 + i % 4;
        for (unsigned n = 0; n < sizeof(row.destination_hash); ++n)
        {
            row.destination_hash[n] = uint8_t(0x2c + 31 * i + 11 * n);
            row.identity_hash[n] = uint8_t(0xaa + 7 * i + n);
        }
        copy_text(row.display_name, sizeof(row.display_name), names[i]);
        if (i % 3 != 1) continue;
        auto& address = g_state.addresses.emplace_back();
        address.valid = address.favorite = true;
        std::memcpy(address.destination_hash, row.destination_hash, sizeof(row.destination_hash));
        std::memcpy(address.identity_hash, row.identity_hash, sizeof(row.identity_hash));
        copy_text(address.display_name, sizeof(address.display_name), names[i]);
    }
    g_state.announce_count = g_state.announces.size();
    g_state.address_count = g_state.addresses.size();
    render_directory_list();
    render_home_page();
    rebuild_focus_group(g_state.viewport);
}

void network_reader_fixture()
{
    static constexpr char article[] =
        ">North pass field notes\n"
        "07:40   Summit relay  /  2 hops\n"
        "Cloud lifted above the tree line.\n"
        "The lookout is visible from the fork.\n"
        ">>Trail report\n"
        "Follow the ridge past Juniper Creek.\n"
        "A blue marker points to the shelter.\n"
        "Keep the stone wall on your right.\n"
        ">>Water stops\n"
        "The spring runs below the footbridge.\n"
        "Lakeside post has a covered bench.\n"
        "Beyond it the trail climbs 240 m.\n"
        ">>Radio log\n"
        "08:10   North pass answered.\n"
        "08:15   The relay reached Base camp.\n"
        "08:30   Update received at Valley.\n"
        ">>Return leg\n"
        "Turn south below the old tower.\n"
        "The boardwalk ends near a stone cairn.\n"
        "Follow the arrows to the lake.\n"
        ">>Evening check\n"
        "Camp opens at 18:00 local time.\n"
        "Next bulletin at 19:30.\n";
    static_assert(sizeof(article) <= sizeof(g_state.page_body));
    stop_page_load_timer();
    push_history("home:/field-notes");
    set_current_address("home:/field-notes");
    clear_viewport();
    std::memcpy(g_state.page_body.data(), article, sizeof(article));
    render_micron_body(g_state.page_body.data(), sizeof(article) - 1, false);
    add_terminal_link("home:/favourites", "Favourites");
    rebuild_focus_group(g_state.viewport);
    lv_obj_update_layout(g_state.viewport);
    lv_obj_scroll_to_y(g_state.viewport, 0, LV_ANIM_OFF);
}

int network_probe(int field)
{
    if (!s_page_state) return -1;
    auto* focused = app_g ? lv_group_get_focused(app_g) : nullptr;
    switch (field)
    {
    case 0:
        return focused && lv_obj_get_parent(focused) == g_state.directory_list ? lv_obj_get_index(focused) : -1;
    case 1:
        return int(g_state.row_context_count);
    case 2:
        return lv_obj_get_scroll_y(g_state.directory_list);
    case 3:
        return lv_obj_get_scroll_y(g_state.viewport);
    case 4:
        return lv_obj_get_content_height(g_state.viewport);
    case 5:
        return object_visible(g_state.browser_rail);
    case 6:
        return int(g_state.history_count);
    case 7:
        return g_state.directory_mode == DirectoryMode::Favourites;
    case 8:
        return g_state.viewport_scroll_locked;
    case 9:
        return g_state.menu.is_open();
    case 10:
        return int(g_state.link_context_count);
    default:
        return -1;
    }
}
