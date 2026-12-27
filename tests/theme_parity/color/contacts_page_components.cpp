#include "../../../modules/ui_shared/src/ui/screens/contacts/contacts_page_components.cpp"
#include <cassert>

void configure_contacts()
{
    // The simulator defaults to LXMF. Numeric node IDs belong to Meshtastic.
    auto edit = app::configFacade().beginConfigEdit();
    assert(edit);
    edit.config().mesh_protocol = chat::MeshProtocol::Meshtastic;
    edit.commit({});
}

void populate_contacts()
{
    auto& state = g_contacts_state;
    assert(state.contact_service && state.root);
    auto& service = *state.contact_service;
    if (app::configFacade().readConfig().mesh_protocol != chat::MeshProtocol::Meshtastic) configure_contacts();
    service.setActiveProtocol(chat::MeshProtocol::Meshtastic);
    const char* names[] = {"Ridge", "Juniper", "Brook", "Aster", "Scout", "Echo", "Atlas", "Willow", "Terra", "Cedar", "Rowan", "Iris"};
    const auto now = sys::epoch_seconds_now();
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    {
        const auto id = 0x41520010u + i;
        const auto seen = now - 173 * i;
        char call[6];
        std::snprintf(call, sizeof(call), "TM%02u", i + 1);
        service.updateNodeInfo(id, call, names[i], 11.5f - 1.5f * i, -82.f - i, seen);
        const bool added = service.addContact(id, names[i]);
        assert(added);
        chat::contacts::NodePosition pos{};
        pos.valid = true;
        pos.latitude_i = 312316000 + static_cast<int>(i) * 1500;
        pos.longitude_i = 1214741000 + static_cast<int>(i) * 1100;
        pos.timestamp = seen;
        service.updateNodePosition(id, pos);
    }
    refresh_contacts_data();
    // The simulator already contains two peers. Normal refresh follows their
    // identity through the reorder; start this fixture at the first new row.
    state.card_index = 0;
    hydrate_node_card();
    refresh_ui();
    contacts_focus_to_list();
    assert(node_card_count() >= 12 && state.card_peer_valid);
}

int contact_index()
{
    return g_contacts_state.card_peer_valid ? static_cast<int>(g_contacts_state.card_index) : -1;
}

int contact_view()
{
    if (g_contacts_state.action_menu_modal) return 4;
    if (g_contacts_state.node_info_root) return 3;
    if (directory_ui::inspecting()) return directory_ui::second() ? 2 : 1;
    return 0;
}

lv_point_t contact_command_point()
{
    lv_area_t bounds{};
    lv_obj_get_coords(g_contacts_state.node_card, &bounds);
    return {bounds.x1 + lv_area_get_width(&bounds) / 6, bounds.y1 + directory_ui::command_height() / 2};
}

int contact_probe(bool insert_newer)
{
    auto& s = g_contacts_state;
    if (::ui::components::floating_search_box::is_open(s.search_box)) return -1;
    if (insert_newer)
    {
        // A new contact sorts before Ridge, including within the same second.
        // The refreshed selection must follow the original peer, not row zero.
        assert(s.card_peer_valid && s.card_peer.node_id == 0x41520010u);
        constexpr auto id = 0x300400A1u;
        s.contact_service->updateNodeInfo(id, "NEW", "Marsh", 7.5f, -88.f, sys::epoch_seconds_now());
        const bool added = s.contact_service->addContact(id, "Marsh");
        assert(added);
        refresh_contacts_data();
        refresh_ui();
        assert(s.card_index > 0 && s.card_peer.node_id == 0x41520010u);
        const auto slot = static_cast<int>(s.card_index) - directory_ui::start();
        assert(std::strcmp(lv_label_get_text(directory_ui::slot(slot)), "Ridge") == 0);
    }
    if (s.card_entries.empty())
    {
        assert(!s.card_peer_valid && !s.action_menu_modal);
        return 0;
    }
    assert(s.card_peer_valid && s.card_index < s.card_entries.size());
    assert(s.card_entries[s.card_index].node_id == s.card_peer.node_id);
    if (s.card_entries.size() == 1)
    {
        assert(s.card_peer.node_id == 0x41520010u);
        assert(std::strcmp(lv_label_get_text(s.card_name), "Ridge") == 0);
    }
    return static_cast<int>(s.card_entries.size());
}

int contact_reorder_probe(bool restore)
{
    auto& s = g_contacts_state;
    if (restore)
    {
        assert(s.card_peer_valid && s.card_peer.node_id == 0x300400A1u);
        refresh_contacts_data();
        refresh_ui();
        assert(s.card_peer_valid && s.card_peer.node_id == 0x300400A1u);
        return contact_index();
    }
    assert(s.card_peer.node_id == 0x41520010u && s.card_entries.front().node_id == 0x300400A1u);
    // Start a fresh two-second refresh interval. A background re-read during
    // settle() would replace our out-of-order snapshot with the sorted one.
    if (s.refresh_timer) lv_timer_reset(s.refresh_timer);
    const auto now = sys::epoch_seconds_now();
    // Force the newest valid timestamp to the last page, with both a
    // missing and a future time earlier in the list. Keep the cursor intact.
    for (auto& entry : s.card_entries)
        if (entry.last_seen >= now) entry.last_seen = now - 1;
    s.card_entries[0].last_seen = now;
    s.card_entries[2].last_seen = now + 60;
    s.card_entries[3].last_seen = 0;
    std::swap(s.card_entries.front(), s.card_entries.back());
    ++s.contacts_data_revision;
    refresh_ui();
    assert(s.card_entries.back().node_id == 0x300400A1u);
    return static_cast<int>(s.card_entries.size() - 1);
}

void contact_fixture()
{
    chat::contacts::PeerDirectoryItem peer{};
    peer.node_id = 654;
    peer.display_name = "Ridge";
    peer.hops_away = 2;
    open_reticulum_node_info_screen(peer, g_contacts_state.root);
}
