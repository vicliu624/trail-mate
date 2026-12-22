#include "esp32_lvgl_arduino_loop_runtime.h"

#include <Arduino.h>

#include "board/BoardBase.h"
#include "esp32_lvgl_arduino_agenda.h"
#include "esp32_lvgl_arduino_app_runtime_access.h"
#include "platform/esp/arduino_common/app_config_sd_tms_runtime.h"
#include "platform/esp/arduino_common/display_runtime.h"
#if defined(TRAIL_MATE_USB_HOSTLINK_AUTOSTART)
#include "platform/esp/arduino_common/hostlink/hostlink_download_mode.h"
#endif
#include "platform/esp/boards/board_runtime.h"
#include "ui/app_runtime.h"
#include "ui/loop_shell.h"
#include "ui/widgets/reticulum_call_overlay.h"
#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
#include "platform/ui/a7682e_cellular_runtime.h"
#include "platform/ui/airplane_mode.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/screen_runtime.h"
#include "ui/mono/screens/screen_240x320/cellular_page.h"
#include "ui/tdeck_pro/text_shell.h"
#include <cstring>
#endif

#ifndef MAIN_TIMING_DEBUG
#define MAIN_TIMING_DEBUG 0
#endif

namespace
{

#if MAIN_TIMING_DEBUG
uint32_t s_last_loop_ms = 0;
uint32_t s_loop_count = 0;
#endif

void log_loop_interval(uint32_t now_ms)
{
#if MAIN_TIMING_DEBUG
    if (s_last_loop_ms > 0)
    {
        const uint32_t interval = now_ms - s_last_loop_ms;
        if (interval > 50)
        {
            Serial.printf("[MAIN] loop() interval: %lu ms (count=%lu)\n", interval, s_loop_count);
        }
    }

    s_last_loop_ms = now_ms;
    s_loop_count++;
#else
    (void)now_ms;
#endif
}

} // namespace

namespace trailmate::apps::esp32_lvgl::arduino_loop_runtime
{

#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
namespace
{
void service_cellular()
{
    if (!arduino_app_runtime_access::status().app_context_bound) return;
    namespace modem = ::platform::ui::a7682e;
    namespace page = ::ui::mono::screens::screen_240x320::cellular_page;
    static modem::Status previous;
    static auto service = modem::ServiceState::Off;
    modem::tick();
    if (platform::ui::airplane_mode::pending())
    {
        // Give the UI a frame and finish the modem shutdown before the
        // board re-evaluates all radio power rails and service bindings.
        static const uint32_t requested_at = millis();
        if (millis() - requested_at >= 1500U && modem::service_state() == modem::ServiceState::Off)
            platform::ui::device::restart();
    }
    const auto& status = modem::status();
    if (service != modem::service_state() || std::memcmp(&previous, &status, sizeof(status)) != 0)
    {
        const bool incoming = status.call_state == modem::CallState::Incoming && previous.call_state != status.call_state;
        if (incoming || status.received_sms_count != previous.received_sms_count)
        {
            platform::ui::screen::wake_for_modal();
            platform::ui::device::play_message_tone();
        }
        service = modem::service_state();
        previous = status;
        page::refresh();
        ::ui::tdeck_pro::text_shell::refresh_mobile_status();
    }
    page::serviceAlerts();
}
} // namespace
#endif

void tick()
{
    ui::loop_shell::Hooks hooks{};
    hooks.now_ms = []() -> uint32_t
    { return millis(); };
    hooks.is_overlay_active = []() -> bool
    {
        return ui_is_overlay_active();
    };
    hooks.handle_power_button = []()
    {
        const auto handles = platform::esp::boards::resolveAppContextInitHandles();
        if (handles.board)
        {
            handles.board->handlePowerButton();
        }
    };
    hooks.update_runtime = []()
    { trailmate::apps::esp32_lvgl::arduino_app_runtime_access::tick(); };
    hooks.display_tick_if_due = [](uint32_t now_ms)
    {
        log_loop_interval(now_ms);
        platform::esp::arduino_common::display_runtime::tickIfDue(now_ms);
    };
    hooks.yield_now = []()
    { yield(); };
    hooks.sleep_ms = [](uint32_t ms)
    { delay(ms); };
    hooks.overlay_sleep_ms = 10;
    hooks.idle_sleep_ms = 2;
    ui::widgets::reticulum_call_overlay::tick();
    ui::loop_shell::tick(hooks);
#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
    // The shell skips update_runtime while a call dialog owns input.
    service_cellular();
#endif
    // Accepted configuration/identity commits must finish their ACK window and
    // restart even when a saver, wake gate or overlay skips normal app work.
    // This is the sole Arduino service pump; no second task or config copy.
    app::sd_tms::serviceWorkingConfig();
#if defined(TRAIL_MATE_USB_HOSTLINK_AUTOSTART)
    hostlink::download_mode::service();
#endif
    // Also runs while an overlay is active; no Agenda page is required.
    trailmate::apps::esp32_lvgl::arduino_agenda::tick();
}

} // namespace trailmate::apps::esp32_lvgl::arduino_loop_runtime
