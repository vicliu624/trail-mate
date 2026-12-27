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

void contact_fixture()
{
    chat::contacts::PeerDirectoryItem peer{};
    peer.node_id = 654;
    peer.display_name = "Ridge";
    peer.hops_away = 2;
    open_reticulum_node_info_screen(peer, g_contacts_state.root);
}
