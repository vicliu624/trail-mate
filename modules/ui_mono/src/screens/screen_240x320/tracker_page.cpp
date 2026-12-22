#include "screen_app_internal.h"

#include "ui/mono/screens/screen_240x320/runtime_feature_port.h"

namespace ui::mono::screens::screen_240x320::detail
{
namespace
{

::ui::mono::screens::screen_240x320::TrackerView s_tracker_view;

} // namespace

void render_tracker()
{
    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    s_tracker_view = {};
    if (port != nullptr)
    {
        port->readTracker(s_tracker_view);
    }

#if TRAIL_MATE_PHONE_UI
    const auto& track = s_tracker_view;
    set_text(s_state.subtitle, !track.supported ? "Offline" : track.recording ? "Recording"
                                                                              : "Idle");
    set_action(0, track.recording ? "STOP" : "START", Action::ToggleTracker);
    set_action_visible(0, track.supported);
    clear_lines_from(0);
    if (!track.supported)
    {
        set_line(0, "Recording unavailable");
        return;
    }
    set_section(0, "Track log");
    set_field(1, "Formats", "GPX / CSV / BIN");
    set_line(2, track.recording ? "Recording your route" : "Ready for a new track");
    set_section(4, "File");
    set_multiline(5, 5, track.has_path ? track.path : "No track open");
}

void add_tracker_actions()
{
    add_action("START", Action::ToggleTracker, kMargin, kActionTop, 112);
#else
    set_linef(0, "TRACKER %s", s_tracker_view.supported ? "READY" : "UNAVAILABLE");
    set_linef(1, "RECORDING %s", s_tracker_view.recording ? "ON" : "OFF");
    set_line(2, "FORMAT GPX / CSV / BIN");
    set_linef(3, "PATH %s", s_tracker_view.has_path ? s_tracker_view.path : "--");
    set_line(4, s_state.notice[0] != '\0' ? s_state.notice : "SELECT TO START OR STOP");
    clear_lines_from(5);
}

void add_tracker_actions()
{
    add_action("START/STOP", Action::ToggleTracker, kMargin, kActionTop, 112);
#endif
}

bool handle_tracker_action(Action action)
{
    if (action != Action::ToggleTracker)
    {
        return false;
    }

    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    if (port == nullptr)
    {
#if TRAIL_MATE_PHONE_UI
        set_notice("Recording unavailable");
#else
        set_notice("TRACKER UNAVAILABLE");
#endif
    }
    else
    {
        port->readTracker(s_tracker_view);
        if (!s_tracker_view.supported)
        {
#if TRAIL_MATE_PHONE_UI
            set_notice("Recording unavailable");
        }
        else if (s_tracker_view.recording)
        {
            port->stopTracker();
            set_notice("Recording stopped");
        }
        else
        {
            set_notice(port->startTracker() ? "Recording started" : "Could not start recording");
#else
            set_notice("TRACKER UNAVAILABLE");
        }
        else if (s_tracker_view.recording)
        {
            port->stopTracker();
            set_notice("TRACK RECORDING STOPPED");
        }
        else
        {
            set_notice(port->startTracker() ? "TRACK RECORDING STARTED"
                                            : "TRACKER START FAILED");
#endif
        }
    }
    return true;
}

} // namespace ui::mono::screens::screen_240x320::detail
