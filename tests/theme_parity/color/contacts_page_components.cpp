#include "../../../modules/ui_shared/src/ui/screens/contacts/contacts_page_components.cpp"

void contact_fixture()
{
    chat::contacts::PeerDirectoryItem peer{};
    peer.node_id = 654;
    peer.display_name = "Ridge";
    peer.hops_away = 2;
    open_reticulum_node_info_screen(peer, g_contacts_state.root);
}
