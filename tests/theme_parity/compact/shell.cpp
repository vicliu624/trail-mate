// Use the production widgets, including their image tags and layout reads.
// Hardware, call state and localization services provide deterministic inputs.
#include "parity.h"
#include "platform/ui/screen_runtime.h"
#include "ui/components/screen_saver_overlay.h"
#include "ui/ui_boot.h"
#include "ui/watch_face.h"
#include "ui/widgets/ble_pairing_popup.h"
#include "ui/widgets/foreground_operation_overlay.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui/widgets/system_notification.h"
#include "ui/widgets/text_candidate_picker.h"
#include "ui/widgets/toast/toast_widget.h"
#include "ui_lvgl_ux_packs/common/input_layout.h"
#include "ui_lvgl_ux_packs/packs/deck_touch_ux_pack.h"
#include "widgets/reticulum_call_overlay.cpp"
#include <cassert>

lv_obj_t* main_screen = nullptr;
bool ui_present_interruption_app(AppScreen*, lv_obj_t*) { return false; }
void ui_dismiss_interruption_app(lv_obj_t*) {}
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }
uint32_t sys::millis_now() { return lv_tick_get(); }
bool ui::feedback::show_notice(const char*, uint32_t) { return false; }

namespace ui::fonts
{
LocalizedFontBinding* localized_font_binding_storage() { return nullptr; }
std::size_t localized_font_binding_storage_size() { return 0; }
} // namespace ui::fonts
namespace ui::i18n
{
const lv_font_t* active_ui_font_fallback() { return nullptr; }
const lv_font_t* active_content_font_fallback() { return nullptr; }
bool ensure_content_font_for_text(const char*) { return false; }
void log_direct_text_route(const char*, const void*, const char*) {}
void set_label_text_raw(lv_obj_t* label, const char* text) { lv_label_set_text(label, text); }
void set_label_text_fmt(lv_obj_t* label, const char* fmt, ...)
{
    char text[128]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    lv_label_set_text(label, text);
}
} // namespace ui::i18n
namespace platform::ui::screen
{
void disable_sleep() {}
void enable_sleep() {}
ResumeMethod resume_method()
{
#if defined(ARDUINO_T_WATCH_S3)
    return ResumeMethod::SwipeUp;
#else
    return ResumeMethod::SpaceKey;
#endif
}
} // namespace platform::ui::screen
namespace platform::ui::reticulum_call
{
bool accept() { return true; }
void hangup() {}
void reject() {}
void service_ui_runtime() {}
bool set_duplex_mode(DuplexMode) { return false; }
void set_microphone_muted(bool) {}
void set_ptt_pressed(bool) {}
void set_speaker_muted(bool) {}
void set_speaker_volume(uint8_t) {}
uint8_t speaker_volume() { return 50; }
Snapshot current_call{};
Snapshot snapshot() { return current_call; }
} // namespace platform::ui::reticulum_call

static void advance(uint32_t delta)
{
    lv_tick_inc(delta);
    lv_timer_handler();
}

static void calls()
{
    namespace call = platform::ui::reticulum_call;
    using namespace ui::widgets::reticulum_call_overlay;
    using Phase = call::RealtimePhase;
    auto* screen = lv_screen_active();
    enter_page(screen);
    auto render = [](Phase phase, const char* name)
    {
        call::current_call.realtime_phase = phase;
        update_page(call::snapshot());
        parity::frame("Call", name);
    };
    render(Phase::IncomingIdentifying, "identifying");
    render(Phase::IncomingRinging, "ringing");
    advance(500);
    render(Phase::IncomingRinging, "answer");
    render(Phase::AcceptedStarting, "connecting");
    render(Phase::ActiveCall, "active");
    render(Phase::ClosingCall, "closing");
    exit_page(screen);
}

static void operations()
{
    namespace fg = ui::widgets::foreground_operation;
    auto post = [](fg::Slot slot, fg::Priority priority, int progress, const char* title, const char* route)
    {
        fg::publish(fg::make_snapshot(slot, fg::Policy::Overlay, priority, title, "In progress", progress));
        parity::frame(route, "running");
    };
    post(fg::Slot::SettingsAction, fg::Priority::Background, -1, "Read settings", "Busy");
    post(fg::Slot::SettingsAction, fg::Priority::Background, 25, "Save settings", "Progress");
    post(fg::Slot::ReticulumPing, fg::Priority::Foreground, 50, "Reticulum ping", "Ping");
    fg::clear(fg::Slot::ReticulumPing);
    fg::clear(fg::Slot::SettingsAction);
}

static void inputs()
{
    ui_lvgl_ux::DeckTouchUxPack pack;
    ui_lvgl_ux::configureInputLayout(pack.profile());
    auto* screen = lv_screen_active();
    auto* field = lv_textarea_create(screen);
    lv_textarea_set_text(field, "");
    using namespace ui::widgets;
    using Set = text_candidates::CandidateSet;
    for (auto set : {Set::Symbols, Set::Emoji})
    {
        open_text_candidate_picker(field, set);
        auto* picker = lv_obj_get_child(screen, -1);
        assert(picker != field);
        parity::frame("Candidates", set == Set::Symbols ? "symbols" : "emoji");
        auto* header = lv_obj_get_child(picker, 0);
        lv_obj_send_event(lv_obj_get_child(header, -1), LV_EVENT_CLICKED, nullptr);
        advance(100);
        assert(!lv_obj_is_valid(picker));
    }
    lv_textarea_set_password_mode(field, true);
    lv_textarea_set_max_length(field, 5);
    lv_textarea_set_text(field, "abc");
    ImeWidget owner;
    owner.init(screen, field);
    parity::frame("Input", "ime");
    lv_obj_send_event(field, LV_EVENT_CLICKED, nullptr);
    parity::frame("Secret", "password");
    owner.detach();
}

int main(int argc, char** argv)
{
    assert(argc == 3);
    parity::display(std::atoi(argv[1]), std::atoi(argv[2]));
    ui::boot::show();
    ui::boot::set_log_line("Starting");
    advance(950);
    parity::frame("Boot", "starting");
    ui::boot::mark_ready();
    advance(1000);
    namespace saver = ui::components::screen_saver_overlay;
    saver::init({});
    saver::show();
    parity::frame("Saver", "idle");
    saver::hide();
#if defined(ARDUINO_T_WATCH_S3)
    watch_face_create(lv_screen_active());
    watch_face_set_time(11, 22, 12, 21, "Mon", 80);
    watch_face_show(true);
    parity::frame("WatchFace", "clock");
    watch_face_set_time(23, 59, 12, 31, "Thu", 5);
    parity::frame("WatchFace", "low-battery");
    watch_face_show(false);
#endif
    for (bool fixed : {false, true})
    {
        ui::BlePairingPopup::setState(true, 1234, fixed, "Mate");
        parity::frame("Pairing", fixed ? "fixed" : "temporary");
        ui::BlePairingPopup::hide();
    }
    ui::SystemNotification::init();
    ui::SystemNotification::show("Offline");
    advance(500);
    parity::frame("Feedback", "notification");
    ui::SystemNotification::hide();
    advance(500);
    using ui::widgets::Toast;
    for (auto type : {Toast::Type::Info, Toast::Type::Success, Toast::Type::Error})
    {
        Toast::show(lv_screen_active(), "Track log", type);
        advance(500);
        parity::frame("Toast", type == Toast::Type::Info ? "info" : type == Toast::Type::Success ? "success"
                                                                                                 : "error");
        Toast::hide();
    }
    operations();
    calls();
    inputs();
    lv_deinit();
}
