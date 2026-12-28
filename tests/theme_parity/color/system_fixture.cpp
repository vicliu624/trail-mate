// Host-only inputs for the production splash, saver and interruption widgets.
// Each capture starts on the real launcher (native page 10) in a fresh process.
#include "platform/ui/reticulum_call_runtime.h"
#include "ui/app_runtime.h"
#include "ui/components/screen_saver_overlay.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_runtime.h"
#include "ui/support/app_panel.h"
#include "ui/theme/layout.h"
#include "ui/ui_boot.h"
#include "ui/widgets/ble_pairing_popup.h"
#include "ui/widgets/reticulum_call_overlay.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

extern "C" void native_tick(int elapsed);

// The simulator supplies the shell but has no interruption dispatcher. The
// production call widget supplies the AppScreen and creates all its children.
bool ui_present_interruption_app(AppScreen* app, lv_obj_t* parent)
{
    assert(app && parent && parent == ui_app_panel());
    ui_set_overlay_active(true);
    ui::menu_layout::setMenuVisible(false);
    ui::menu_runtime::setScene(ui::menu_runtime::Scene::App);
    lv_tileview_set_tile(main_screen, parent, LV_ANIM_OFF);
    ui_switch_to_app(app, parent);
    return ui_get_active_app() == app;
}

void ui_dismiss_interruption_app(lv_obj_t* parent)
{
    ui_exit_active_app(parent);
    ui_set_overlay_active(false);
    menu_show();
}

namespace platform::ui::reticulum_call
{
// Provide a deterministic ringing snapshot without a transport or audio
// service. Unexpected interaction must fail the capture.
void service_ui_runtime() {}
Snapshot snapshot()
{
    Snapshot value{};
    value.media_supported = true;
    value.wifi_ready = true;
    value.state = State::Incoming;
    value.incoming = true;
    value.realtime_phase = RealtimePhase::IncomingRinging;
    std::snprintf(value.peer_name, sizeof(value.peer_name), "Summit relay");
    return value;
}
uint8_t speaker_volume() { return 50; }
bool accept() { std::abort(); }
void reject() { std::abort(); }
void hangup() { std::abort(); }
bool set_duplex_mode(DuplexMode) { std::abort(); }
void set_microphone_muted(bool) { std::abort(); }
void set_ptt_pressed(bool) { std::abort(); }
void set_speaker_muted(bool) { std::abort(); }
void set_speaker_volume(uint8_t) { std::abort(); }
} // namespace platform::ui::reticulum_call

void system_fixture(int route)
{
    using ui::skin::Route;
    namespace call = ui::widgets::reticulum_call_overlay;
    namespace saver = ui::components::screen_saver_overlay;
    switch (static_cast<Route>(route))
    {
    case Route::Boot:
        ui::boot::show();
        ui::boot::set_log_line("Starting");
        native_tick(950); // Finish the production 900 ms logo fade.
        break;
    case Route::Saver:
        saver::init({[](char* out, std::size_t size)
                     { return std::snprintf(out, size, "09:41") == 5; },
                     []
                     { return 3; }});
        saver::show();
        assert(saver::is_visible());
        break;
    case Route::Pairing:
        ui::BlePairingPopup::setState(true, 123456, false, "Demo");
        assert(ui::BlePairingPopup::isVisible());
        break;
    case Route::Call:
        call::tick();
        native_tick(500); // Let the production activation guard expire.
        call::tick();
        assert(call::visible() && lv_obj_is_visible(ui_app_panel()));
        break;
    default:
        std::abort();
    }
}
