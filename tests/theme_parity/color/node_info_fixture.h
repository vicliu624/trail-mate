#pragma once
#include "sys/clock.h"
#include "ui/screens/node_info/node_info_page_components.h"

static bool node_info_left;

static void node_info_return(void*)
{
    node_info_left = true;
    // Contacts can destroy the map synchronously from the back callback.
    node_info::ui::destroy();
}

static void node_info_data(bool available)
{
    chat::contacts::PeerDirectoryItem node{};
    node.node_id = 0x4732ab94;
    node.display_name = "Summit relay";
    node.protocol = chat::contacts::NodeProtocolType::Meshtastic;
    node.channel = 3;
    node.hops_away = 2;
    const auto now = sys::epoch_seconds_now();
    node.last_seen = now > 3600 ? now - 135 : 0;
    node.has_rssi = node.has_snr = available;
    node.rssi = -83;
    node.snr = 5.5f;
    // Leave stale fields behind when validity is withdrawn. The production
    // page must not display a fix, an altitude or a radio sample from them.
    node.position.valid = available;
    node.position.latitude_i = 312254000;
    node.position.longitude_i = 1214837000;
    node.position.has_altitude = true;
    node.position.altitude = 127;
    node.position.timestamp = now > 3600 ? now - 315 : 0;
    node_info::ui::set_node_info(node);
}

static void node_info_fixture()
{
    preview_exit_page();
    node_info_left = false;
    node_info::ui::create(lv_screen_active());
    node_info_data(true);
    auto* group = lv_group_create();
    set_default_group(group);
    node_info::ui::bind_input_group(group, {node_info_return, nullptr});
}

static void node_info_clear_markers()
{
    const auto& node = node_info::ui::widgets();
    assert(lv_obj_is_visible(node.distance_label) && lv_obj_is_visible(node.marker_self_ring));
    lv_area_t bounds;
    lv_obj_get_coords(node.distance_label, &bounds);
    lv_area_t ring;
    lv_obj_get_coords(node.marker_self_ring, &ring);
    for (auto* other : {node.marker_self_ring, node.marker_node_ring, node.info_panel, node.id_label, node.lon_label,
                        node.lat_label, node.zoom_status_label, node.layer_btn, node.zoom_in_btn, node.zoom_out_btn})
    {
        lv_area_t area;
        lv_obj_get_coords(other, &area);
        assert(bounds.x1 > area.x2 || bounds.x2 < area.x1 || bounds.y1 > area.y2 || bounds.y2 < area.y1);
        if (other != node.marker_self_ring && other != node.marker_node_ring)
            assert(ring.x1 > area.x2 || ring.x2 < area.x1 || ring.y1 > area.y2 || ring.y2 < area.y1);
    }
}

// Called only after both native comparison files have been written.
static void node_info_native_check()
{
    const auto& node = node_info::ui::widgets();
    assert(node.root && !ui::skin::layout(Route::Node).interaction());
    auto* group = lv_group_create();
    set_default_group(group);
    node_info::ui::bind_input_group(group, {node_info_return, nullptr});
    settle();
    assert(lv_group_get_focused(group) == node.back_btn);
    const std::string zoom = lv_label_get_text(node.zoom_status_label);
    const int zoom_key = lv_obj_has_state(node.zoom_in_btn, LV_STATE_DISABLED) ? '-' : '+';
    const int keys[] = {'l', LV_KEY_ESC, zoom_key};
    for (int code : keys)
    {
        native_keyboard_input(code, 1);
        native_tick(48);
        native_keyboard_input(code, 0);
        settle();
        assert(!node_info_left && input_group());
        if (code == 'l') assert(input_group() != group);
        else assert(input_group() == group && lv_group_get_focused(group) == node.layer_btn);
    }
    assert(lv_obj_is_visible(node.zoom_status_label) && zoom != lv_label_get_text(node.zoom_status_label));
    native_keyboard_input(LV_KEY_ESC, 1);
    native_tick(48);
    native_keyboard_input(LV_KEY_ESC, 0);
    settle();
    assert(node_info_left && !node_info::ui::widgets().root);
}
