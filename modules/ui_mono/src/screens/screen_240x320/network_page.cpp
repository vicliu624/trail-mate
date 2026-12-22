#include "screen_app_internal.h"
#if TRAIL_MATE_PHONE_UI

#include "platform/ui/airplane_mode.h"
#include "platform/ui/wifi_runtime.h"

#include <cstdio>
#endif

namespace ui::mono::screens::screen_240x320::detail
{

const char* state_text(ui::device::CapabilityDisplayState state)
{
    switch (state)
    {
    case ui::device::CapabilityDisplayState::Off:
#if TRAIL_MATE_PHONE_UI
        return "Off";
    case ui::device::CapabilityDisplayState::Starting:
        return "Starting";
    case ui::device::CapabilityDisplayState::Ready:
        return "Ready";
    case ui::device::CapabilityDisplayState::Degraded:
        return "Limited";
    case ui::device::CapabilityDisplayState::Error:
        return "Error";
    case ui::device::CapabilityDisplayState::Simulated:
        return "Simulated";
#else
        return "OFF";
    case ui::device::CapabilityDisplayState::Starting:
        return "STARTING";
    case ui::device::CapabilityDisplayState::Ready:
        return "READY";
    case ui::device::CapabilityDisplayState::Degraded:
        return "DEGRADED";
    case ui::device::CapabilityDisplayState::Error:
        return "ERROR";
    case ui::device::CapabilityDisplayState::Simulated:
        return "SIMULATED";
#endif
    case ui::device::CapabilityDisplayState::Unsupported:
    default:
        return "--";
    }
}

void render_network()
{
    ::ui::device::DeviceStatusSnapshot device{};
    ::ui::mesh::MeshStatusSnapshot mesh{};
    (void)::ui::presentation_sources::runtime_device_status_source().buildDeviceStatusSnapshot(device);
    (void)::ui::presentation_sources::runtime_mesh_status_source().buildMeshStatusSnapshot(mesh);

#if TRAIL_MATE_PHONE_UI
    const bool flight = ::platform::ui::airplane_mode::active();
    const auto wifi = ::platform::ui::wifi::status();
    set_text(s_state.subtitle, flight ? "Airplane" : (mesh.radio_ready ? "Ready" : "Offline"));
    set_section(0, device.active_protocol.c_str());
    set_field(1, "Link", flight ? "Off" : mesh.radio_label.c_str());
    set_field(2, "LoRa", flight ? "Off" : state_text(device.lora));
    set_field(3, "Frequency", device.region.c_str());
    set_field(4, "Modem", device.modem_preset.c_str());
    set_field(5, "Wi-Fi", wifi.connected ? wifi.ssid : wifi.enabled ? "Not connected"
                                                                    : "Off");
    set_section(6, "Activity");
    std::snprintf(s_state.scratch, sizeof(s_state.scratch), "%lu", static_cast<unsigned long>(mesh.known_nodes));
    set_field(7, "Nodes", s_state.scratch);
    std::snprintf(s_state.scratch, sizeof(s_state.scratch), "%lu", static_cast<unsigned long>(mesh.unread_messages));
    set_field(8, "Unread", s_state.scratch);
    set_field(9, "Team", mesh.team_linked ? "Joined" : "None");
#else
    set_linef(0, "PROTOCOL %s", device.active_protocol.c_str());
    set_linef(1, "REGION %s", device.region.c_str());
    set_linef(2, "MODEM %s", device.modem_preset.c_str());
    set_linef(3, "LORA %s", state_text(device.lora));
    set_linef(4, "RADIO %s", mesh.radio_label.c_str());
    set_linef(5, "NODES %lu", static_cast<unsigned long>(mesh.known_nodes));
    set_linef(6, "UNREAD %lu", static_cast<unsigned long>(mesh.unread_messages));
    set_linef(7, "TEAM %s", mesh.team_linked ? "LINKED" : "--");
    set_line(8, s_state.notice[0] != '\0' ? s_state.notice : mesh.status_line.c_str());
    clear_lines_from(9);
#endif
}

void add_network_actions()
{
    add_action("REFRESH", Action::Refresh, kMargin, kActionTop, 86);
}

} // namespace ui::mono::screens::screen_240x320::detail
