if (route == 75)
{
    const auto& node = node_info::ui::widgets();
    auto* group = input_group();
    assert(first == node.id_label && !node_info_left);
    node_info_clear_markers();
    assert(lv_obj_is_visible(node.marker_node_ring) && !lv_obj_is_visible(node.no_position_label));
    assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), "ID !4732AB94"));
    const auto* second = mode == 1 ? "LAT 31.22540" : "RSSI -83 dBm";
    if (wheel)
    {
        save("entry");
        for (int delta : {1, -1})
        {
            native_encoder_input(delta, 0);
            settle();
            assert(lv_group_get_focused(group) == (delta > 0 ? node.lon_label : first));
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
            save(delta > 0 ? "wheel" : "restore");
            assert(!node_info_left && input_group() == group && !native_input_editing());
            assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), delta > 0 ? second : "ID !4732AB94"));
            if (delta > 0) assert(image() != start);
        }
        return;
    }
    save("start");
    key(mode == 1 ? 'p' : mode == 2 ? LV_KEY_RIGHT
                                    : '2',
        "move");
    assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), second));
    key(mode == 1 ? 'i' : mode == 2 ? LV_KEY_LEFT
                                    : '1',
        "return");
    assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), "ID !4732AB94"));
    lv_area_t bounds;
    lv_obj_get_coords(mode == 1 ? node.lon_label : mode == 2 ? node.id_label
                                                             : node.lat_label,
                      &bounds);
    touch((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2, "touch");
    assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), "LAT 31.22540"));
    assert(!std::strcmp(lv_label_get_text(node.info_labels[1]), "LON 121.48370"));
    assert(!std::strcmp(lv_label_get_text(node.info_labels[2]), "ALT 127 m"));
    const std::string zoom = lv_label_get_text(node.zoom_status_label);
    key(lv_obj_has_state(node.zoom_in_btn, LV_STATE_DISABLED) ? '-' : '+', "zoom");
    assert(lv_obj_is_visible(node.zoom_status_label) && zoom != lv_label_get_text(node.zoom_status_label));
    node_info_clear_markers();
    key('l', "layer");
    assert(input_group() && input_group() != group && !node_info_left);
    key(LV_KEY_ESC, "closed");
    assert(input_group() == group && lv_group_get_focused(group) == node.layer_btn && !node_info_left);
    node_info_clear_markers();
    node_info_data(false);
    settle();
    key('+', "missing");
    assert(lv_obj_is_visible(node.no_position_label) && !lv_obj_is_visible(node.marker_node_ring));
    assert(!lv_obj_is_visible(node.zoom_status_label) && !lv_obj_is_visible(node.distance_label));
    assert(lv_obj_has_state(node.zoom_in_btn, LV_STATE_DISABLED) && lv_obj_has_state(node.zoom_out_btn, LV_STATE_DISABLED));
    assert(!std::strcmp(lv_label_get_text(node.info_labels[0]), "LAT --"));
    assert(!std::strcmp(lv_label_get_text(node.info_labels[2]), "ALT --"));
    native_keyboard_input(LV_KEY_LEFT, 1);
    native_tick(48);
    native_keyboard_input(LV_KEY_LEFT, 0);
    settle();
    assert(!std::strcmp(lv_label_get_text(node.info_labels[mode == 1 ? 2 : 0]), "RSSI --"));
    native_keyboard_input(LV_KEY_ESC, 1);
    native_tick(48);
    native_keyboard_input(LV_KEY_ESC, 0);
    settle();
    assert(node_info_left);
    return;
}
