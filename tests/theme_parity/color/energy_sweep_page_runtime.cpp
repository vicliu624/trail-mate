#include "../../../modules/ui_shared/src/ui/screens/energy_sweep/energy_sweep_page_runtime.cpp"
#include <cassert>

void probe_fixture(int route)
{
    // Synthetic local observation for presentation only. Never transmit or apply.
    s_state.observation_count = 1;
    s_state.observations[0].profile.frequency_mhz = 868.125f;
    if (route == 56 && probe_detail_mode()) s_layout.detail_section = 1;
    select_observation(0);
    if (route == 57)
    {
        open_confirmation();
        assert(s_state.confirmation_open && lv_group_get_focused(::app_g) == s_ui.confirm_cancel);
    }
}

void probe_input_update()
{
    // Real append and duplicate paths. No RX loop or configuration call.
    const int index = s_state.observation_count;
    AirProfile profile{};
    profile.frequency_mhz = 868.125f + index * 0.125f;
    profile.sf = 7 + index % 5;
    platform::ui::lora::ReceivedPacket packet{};
    packet.rssi_dbm = -82 - index * 2;
    packet.snr_db = 7.5f - index;
    PacketEvidence evidence{};
    evidence.level = index % 2 ? EvidenceLevel::Confirmed : EvidenceLevel::Observed;
    record_observation(profile, packet, evidence);
    assert(s_state.observation_count == index + 1);
    const auto& selected = s_state.observations[s_state.selected_observation];
    const auto count = selected.evidence_count;
    record_observation(selected.profile, packet, evidence);
    assert(selected.evidence_count == count + 1);
    refresh_all_ui();
}

void probe_input_fixture(int route)
{
    assert(s_ui.root && !s_state.scanning && !s_state.confirmation_open && ::app_g);
    s_state.radio_error = false;
    s_radio.supported_protocol = true;
    s_radio.protocol = chat::MeshProtocol::Meshtastic;
    for (int i = 0; i < 6; ++i) probe_input_update();
    if (route == 56)
    {
        lv_obj_send_event(s_ui.result_rows[0], LV_EVENT_CLICKED, nullptr);
        assert(s_layout.detail_section == 1);
    }
}

int probe_input_state(int field)
{
    assert(!s_state.scanning && !s_state.applied);
    switch (field)
    {
    case 0:
        return s_state.selected_observation;
    case 1:
        return s_layout.detail_section;
    case 2:
        if (s_state.confirmation_open)
        {
            assert(lv_group_get_focused(::app_g) == s_ui.confirm_cancel);
            auto* panel = lv_obj_get_parent(s_ui.confirm_cancel);
            lv_area_t panel_bounds{};
            lv_obj_get_coords(panel, &panel_bounds);
            for (uint32_t i = 0; i < lv_obj_get_child_count(panel); ++i)
            {
                lv_area_t item{};
                lv_obj_get_coords(lv_obj_get_child(panel, i), &item);
                assert(item.x1 >= panel_bounds.x1 && item.y1 >= panel_bounds.y1 &&
                       item.x2 <= panel_bounds.x2 && item.y2 <= panel_bounds.y2);
            }
            char expected[24];
            snprintf(expected, sizeof(expected), "%.3f MHz", 868.125 + s_state.selected_observation * 0.125);
            assert(std::strstr(lv_label_get_text(lv_obj_get_child(panel, 1)), expected));
        }
        return s_state.confirmation_open;
    case 3:
        return s_state.visible_page_start;
    case 4:
        return probe_detail_mode();
    }
    assert(false);
    return 0;
}

lv_obj_t* probe_input_target(int slot)
{
    auto* obj = slot < 0 ? s_ui.set_button : s_ui.result_rows[slot];
    assert(obj && lv_obj_is_visible(obj) && !lv_obj_has_state(obj, LV_STATE_DISABLED));
    return obj;
}
