#include "screen_app_internal.h"

#include "ui/mono/screens/screen_240x320/runtime_feature_port.h"
#if TRAIL_MATE_PHONE_UI

#include <cstdio>
#endif

namespace ui::mono::screens::screen_240x320::detail
{
namespace
{

::ui::mono::screens::screen_240x320::WalkieView s_walkie_view;

} // namespace

void render_walkie()
{
    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    s_walkie_view = {};
    if (port != nullptr)
    {
        port->readWalkie(s_walkie_view);
    }

#if TRAIL_MATE_PHONE_UI
    const auto& radio = s_walkie_view;
    set_text(s_state.subtitle, !radio.supported ? "Offline" : radio.active ? "On air"
                                                                           : "Idle");
    set_action(0, radio.active ? "STOP" : "START", Action::ToggleWalkie);
    set_action(1, radio.monitor_enabled ? "MUTE" : "MONITOR", Action::ToggleWalkieMonitor);
    set_action_visible(0, radio.supported);
    set_action_visible(1, radio.supported);
    clear_lines_from(0);
    if (!radio.supported)
    {
        set_line(0, "Voice radio unavailable");
        return;
    }
    set_section(0, "Channel");
    std::snprintf(s_state.scratch, sizeof(s_state.scratch), "%.3f MHz", static_cast<double>(radio.frequency_mhz));
    set_field(1, "Frequency", radio.frequency_mhz > 0 ? s_state.scratch : "Not set");
    set_field(2, "Monitor", radio.monitor_enabled ? "On" : "Off");
    set_section(4, "Signal");
    set_field(5, "Transmit", radio.tx ? "On" : "Off");
    std::snprintf(s_state.scratch, sizeof(s_state.scratch), "%u", static_cast<unsigned>(radio.rx_level));
    set_field(6, "RX level", s_state.scratch);
}

void add_walkie_actions()
{
    add_action("START", Action::ToggleWalkie, kMargin, kActionTop, 112);
    add_action("MONITOR", Action::ToggleWalkieMonitor, 126, kActionTop, 106);
    add_action("REFRESH", Action::Refresh, kMargin, kButtonTop, 72);
#else
    set_linef(0, "WALKIE %s",
              s_walkie_view.supported
                  ? (s_walkie_view.active ? "ACTIVE" : "READY")
                  : "UNAVAILABLE");
    set_linef(1, "MONITOR %s", s_walkie_view.monitor_enabled ? "ON" : "OFF");
    set_linef(2, "TX %s  RX %u", s_walkie_view.tx ? "ON" : "OFF",
              static_cast<unsigned>(s_walkie_view.rx_level));
    set_linef(3, "FREQ %.3fMHz", static_cast<double>(s_walkie_view.frequency_mhz));
    set_line(4, s_state.notice[0] != '\0' ? s_state.notice : "START / MONITOR CONTROLS");
    clear_lines_from(5);
}

void add_walkie_actions()
{
    add_action("START/STOP", Action::ToggleWalkie, kMargin, kActionTop, 112);
    add_action("MONITOR", Action::ToggleWalkieMonitor, 126, kActionTop, 106);
#endif
}

bool handle_walkie_action(Action action)
{
    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    if (port == nullptr)
    {
        if (action == Action::ToggleWalkie || action == Action::ToggleWalkieMonitor)
        {
            set_notice("WALKIE UNAVAILABLE");
            return true;
        }
        return false;
    }

    port->readWalkie(s_walkie_view);
    if (action == Action::ToggleWalkie)
    {
        if (!s_walkie_view.supported)
        {
            set_notice("WALKIE UNAVAILABLE");
        }
        else if (s_walkie_view.active)
        {
            port->stopWalkie();
            set_notice("WALKIE STOPPED");
        }
        else
        {
            set_notice(port->startWalkie() ? "WALKIE STARTED" : "WALKIE START FAILED");
        }
        return true;
    }
    if (action == Action::ToggleWalkieMonitor)
    {
        set_notice(s_walkie_view.supported &&
                           port->setWalkieMonitorEnabled(!s_walkie_view.monitor_enabled)
                       ? (!s_walkie_view.monitor_enabled ? "MONITOR ON" : "MONITOR OFF")
                       : "MONITOR CHANGE FAILED");
        return true;
    }
    return false;
}

} // namespace ui::mono::screens::screen_240x320::detail
