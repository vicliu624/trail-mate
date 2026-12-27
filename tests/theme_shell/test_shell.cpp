// Exercise the real widget trees. Only hardware and application services
// are replaced. The call interruption owns private LVGL focus guards.
#include "platform/ui/screen_runtime.h"
#include "ui/components/screen_saver_overlay.h"
#include "ui/ui_boot.h"
#include "ui/watch_face.h"
#include "ui/widgets/ble_pairing_popup.h"
#include "ui/widgets/busy_overlay.h"
#include "ui/widgets/foreground_operation_overlay.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui/widgets/system_notification.h"
#include "ui/widgets/text_candidate_picker.h"
#include "ui_lvgl_ux_packs/common/input_layout.h"
#include "ui_lvgl_ux_packs/packs/deck_touch_ux_pack.h"
#include "widgets/reticulum_call_overlay.cpp"
#include <cassert>

using ui::skin::Layout;
using ui::skin::Route;

namespace
{
Layout plan;
unsigned sleep_locks;
unsigned accepted;
uint16_t pixels[800 * 40];

lv_image_dsc_t image(uint16_t w, uint16_t h)
{
    static const uint8_t data[243 * 160 * 2]{};
    lv_image_dsc_t result{};
    result.header.magic = LV_IMAGE_HEADER_MAGIC;
    result.header.cf = LV_COLOR_FORMAT_RGB565;
    result.header.w = w;
    result.header.h = h;
    result.header.stride = 2 * w;
    result.data_size = result.header.stride * h;
    result.data = data;
    return result;
}
} // namespace

extern "C" const lv_image_dsc_t logo = image(243, 160);
extern "C" const lv_image_dsc_t alert = image(22, 22);
lv_obj_t* main_screen = nullptr;
bool ui_present_interruption_app(AppScreen*, lv_obj_t*) { return false; }
void ui_dismiss_interruption_app(lv_obj_t*) {}
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }
uint32_t sys::millis_now() { return lv_tick_get(); }
bool ui::feedback::show_notice(const char*, uint32_t) { return false; }
namespace ui::skin
{
Layout layout(Route route)
{
    if (plan.native()) return {};
    // Make the shared progress panel prove that it selected the right slot.
    switch (route)
    {
    case Route::Busy:
        return Layout::flow(2, !plan.reverse());
    case Route::Progress:
        return Layout::flow(4, plan.reverse());
    case Route::Ping:
        return Layout::flow(6, !plan.reverse());
    default:
        return plan;
    }
}
} // namespace ui::skin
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
void disable_sleep() { ++sleep_locks; }
void enable_sleep()
{
    assert(sleep_locks);
    --sleep_locks;
}
ResumeMethod resume_method() { return ResumeMethod::SpaceKey; }
} // namespace platform::ui::screen
namespace platform::ui::reticulum_call
{
bool accept()
{
    ++accepted;
    return true;
}
void hangup() { assert(false); }
void reject() { assert(false); }
void service_ui_runtime() {}
bool set_duplex_mode(DuplexMode) { return false; }
void set_microphone_muted(bool) {}
void set_ptt_pressed(bool) {}
void set_speaker_muted(bool) {}
void set_speaker_volume(uint8_t) {}
uint8_t speaker_volume() { return 50; }
Snapshot snapshot()
{
    Snapshot snap{};
    snap.realtime_phase = RealtimePhase::IncomingRinging;
    return snap;
}
} // namespace platform::ui::reticulum_call

namespace
{
lv_obj_t* find(lv_obj_t* obj, const lv_obj_class_t* type, const char* text = nullptr)
{
    if (lv_obj_check_type(obj, type) && (!text || !std::strcmp(text, lv_label_get_text(obj)))) return obj;
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i)
        if (auto* child = find(lv_obj_get_child(obj, i), type, text)) return child;
    return nullptr;
}
lv_obj_t* label(lv_obj_t* obj, const char* text)
{
    auto* item = find(obj, &lv_label_class, text);
    if (!item) std::fprintf(stderr, "Missing label %s\n", text);
    assert(item);
    return item;
}
lv_area_t area(lv_obj_t* obj)
{
    assert(obj);
    lv_obj_update_layout(obj);
    lv_area_t box{};
    lv_obj_get_coords(obj, &box);
    return box;
}
void visible(lv_obj_t* obj)
{
    const auto box = area(obj);
    if (box.y1 < 0 || box.y2 >= lv_display_get_vertical_resolution(nullptr))
        std::fprintf(stderr, "Vertical bounds [%d,%d]\n", box.y1, box.y2);
    assert(!lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN));
    assert(box.y1 >= 0 && box.y2 < lv_display_get_vertical_resolution(nullptr));
    if (box.x1 < 0 || box.x2 >= lv_display_get_horizontal_resolution(nullptr))
        std::fprintf(stderr, "Horizontal bounds [%d,%d] for %s\n", box.x1, box.x2, lv_obj_check_type(obj, &lv_label_class) ? lv_label_get_text(obj) : "control");
    assert(box.x1 >= 0 && box.x2 < lv_display_get_horizontal_resolution(nullptr));
}
void ordered(lv_obj_t* a, lv_obj_t* b, bool reversed)
{
    if (reversed) std::swap(a, b);
    assert(area(a).y2 < area(b).y1);
}
void frame()
{
    lv_refr_now(lv_display_get_default());
}
void boot()
{
    ui::boot::show();
    ui::boot::set_log_line("Starting");
    frame();
    auto* log = label(lv_layer_top(), "Starting");
    auto* splash = find(lv_layer_top(), &lv_image_class);
    // The native title uses the LVGL theme's inherited panel padding.
    // Check the visible glyphs without changing its factory geometry.
    if (plan.native())
    {
        lv_point_t glyphs{};
        lv_text_get_size(&glyphs, "Starting", lv_obj_get_style_text_font(log, LV_PART_MAIN), 0, 0, 320, LV_TEXT_FLAG_NONE);
        assert(area(log).x1 >= 0 && area(log).x1 + glyphs.x <= 320 && area(log).y2 < 240);
    }
    else visible(log);
    ordered(splash, log, plan.reverse());
    const auto saved = plan;
    plan = Layout::flow(8, true);
    lv_obj_send_event(splash, LV_EVENT_REFRESH, nullptr);
    ordered(splash, log, true);
    plan = {};
    lv_obj_send_event(splash, LV_EVENT_REFRESH, nullptr);
    ordered(splash, log, false);
    plan = saved;
    ui::boot::mark_ready();
    lv_tick_inc(1000);
    lv_timer_handler();
    assert(lv_obj_get_child_count(lv_layer_top()) == 0);
}
void saver()
{
    namespace saver = ui::components::screen_saver_overlay;
    saver::init({});
    saver::show();
    frame();
    auto* screen = lv_screen_active();
    auto* clock = label(screen, "--:--");
    auto* hint = label(screen, "Press SPACE to resume");
    ordered(clock, hint, plan.reverse());
    visible(clock);
    visible(hint);
    saver::hide();
    assert(!saver::is_visible());
    const auto saved = plan;
    plan = {};
    saver::show();
    ordered(clock, hint, false);
    saver::hide();
    plan = saved;
}
void watch()
{
    auto* screen = lv_screen_active();
    watch_face_create(screen);
    watch_face_set_time(11, 22, 12, 21, "Mon", 80);
    frame();
    auto* id = label(screen, "ID: -");
    auto* date = label(screen, "12.21 Mon");
    visible(id);
    visible(date);
    ordered(id, label(screen, "11"), plan.reverse());
    ordered(label(screen, "22"), date, plan.reverse());
    watch_face_show(false);
    const auto saved = plan;
    plan = {};
    watch_face_show(true);
    ordered(id, date, false);
    watch_face_show(false);
    plan = saved;
}
void pairing()
{
    ui::BlePairingPopup::setState(true, 1234, true, "Mate");
    frame();
    auto* top = lv_layer_top();
    auto* pin = label(top, "001 234");
    auto* device = label(top, "Device: Mate");
    visible(pin);
    visible(device);
    ordered(label(top, "Fixed PIN"), pin, false);
    ordered(pin, device, plan.reverse());
    ui::BlePairingPopup::hide();
    assert(!ui::BlePairingPopup::isVisible());
}
void feedback()
{
    const auto saved = plan;
    plan = {};
    ui::SystemNotification::init();
    plan = saved;
    ui::SystemNotification::show("Offline");
    lv_tick_inc(500);
    lv_timer_handler();
    frame();
    auto* msg = label(lv_layer_top(), "Offline");
    auto* icon = find(lv_obj_get_parent(msg), &lv_image_class);
    const auto left = area(plan.reverse() ? msg : icon);
    const auto right = area(plan.reverse() ? icon : msg);
    assert(left.x2 < right.x1);
    if (!plan.native()) assert(right.x1 - left.x2 - 1 == plan.gap());
    ui::SystemNotification::hide();
}
void operations()
{
    namespace fg = ui::widgets::foreground_operation;
    auto check = [](Route route)
    {
        frame();
        const auto choice = ui::skin::layout(route);
        auto* top = lv_layer_top();
        auto* bar = find(top, &lv_bar_class);
        auto* title = label(top, "Task");
        auto* detail = label(top, "Status");
        ordered(title, bar, choice.reverse());
        ordered(title, detail, choice.reverse() && route == Route::InstallProgress);
        if (!choice.native()) assert(lv_obj_get_style_pad_row(lv_obj_get_parent(bar), LV_PART_MAIN) == choice.gap());
        visible(bar);
        assert(sleep_locks == 1);
    };
    auto send = [](fg::Slot slot, fg::Priority p, int value)
    {
        fg::publish(fg::make_snapshot(slot, fg::Policy::Overlay, p, "Task", "Status", value));
    };
    send(fg::Slot::SettingsAction, fg::Priority::Background, -1);
    check(Route::Busy);
    send(fg::Slot::SettingsAction, fg::Priority::Background, 25);
    check(Route::Progress);
    send(fg::Slot::ReticulumPing, fg::Priority::Foreground, 50);
    check(Route::Ping);
    send(fg::Slot::PackageInstall, fg::Priority::Blocking, 75);
    check(Route::InstallProgress);
    fg::clear(fg::Slot::PackageInstall);
    check(Route::Ping);
    fg::clear(fg::Slot::ReticulumPing);
    check(Route::Progress);
    assert(lv_bar_get_value(find(lv_layer_top(), &lv_bar_class)) == 25);
    fg::clear(fg::Slot::SettingsAction);
    assert(!ui::widgets::busy_overlay::visible() && sleep_locks == 0);
}
void interrupt()
{
    using namespace ui::widgets::reticulum_call_overlay;
    auto* screen = lv_screen_active();
    enter_page(screen);
    update_page(call::snapshot());
    frame();
    ordered(s_page.peer, s_page.status, plan.reverse());
    visible(s_page.answer_btn);
    visible(s_page.decline_btn);
    assert(area(s_page.answer_btn).x2 < area(s_page.decline_btn).x1);
    assert(lv_group_get_focused(s_page.group) == s_page.root);
    lv_obj_send_event(s_page.answer_btn, LV_EVENT_CLICKED, nullptr);
    assert(!accepted);
    lv_tick_inc(500);
    update_page(call::snapshot());
    assert(lv_group_get_focused(s_page.group) == s_page.answer_btn);
    lv_obj_send_event(s_page.answer_btn, LV_EVENT_CLICKED, nullptr);
    assert(accepted == 1);
    exit_page(screen);
}
void candidates(lv_obj_t* field)
{
    using namespace ui::widgets;
    auto* old = lv_group_get_default();
    open_text_candidate_picker(field, text_candidates::CandidateSet::Symbols);
    frame();
    auto* picker = lv_obj_get_child(lv_screen_active(), -1);
    auto* header = lv_obj_get_child(picker, 0);
    auto* grid = lv_obj_get_child(picker, 1);
    auto* footer = lv_obj_get_child(picker, 2);
    ordered(header, grid, plan.reverse());
    ordered(header, footer, false);
    ordered(grid, footer, false);
    visible(footer);
    lv_obj_send_event(lv_obj_get_child(header, -1), LV_EVENT_CLICKED, nullptr);
    assert(lv_group_get_default() == old);
    lv_timer_handler();
    assert(!lv_obj_is_valid(picker));
}
void input()
{
    ui_lvgl_ux::DeckTouchUxPack pack;
    ui_lvgl_ux::configureInputLayout(pack.profile());
    auto* screen = lv_screen_active();
    auto* field = lv_textarea_create(screen);
    lv_textarea_set_text(field, "");
    candidates(field);
    lv_textarea_set_password_mode(field, true);
    lv_textarea_set_max_length(field, 5);
    lv_textarea_set_text(field, "abc");
    ui::widgets::ImeWidget owner;
    owner.init(screen, field);
    auto* summary = lv_obj_get_child(owner.container(), -1);
    assert((area(owner.toggle_btn()).x1 > area(summary).x1) == plan.reverse());
    for (bool apply : {false, true})
    {
        lv_obj_send_event(field, LV_EVENT_CLICKED, nullptr);
        frame();
        auto* root = lv_obj_get_child(lv_layer_top(), -1);
        auto* draft = find(root, &lv_textarea_class);
        auto* ok = lv_obj_get_parent(label(root, "OK"));
        auto* cancel = lv_obj_get_parent(label(root, "Cancel"));
        auto* keys = find(root, &lv_buttonmatrix_class);
        auto* toggle = label(root, "EN");
        assert(lv_textarea_get_password_mode(draft));
        assert(lv_textarea_get_max_length(draft) == 5);
        assert(area(cancel).x2 < area(ok).x1);
        ordered(ok, draft, plan.reverse());
        ordered(toggle, keys, plan.reverse());
        visible(ok);
        visible(keys);
        visible(toggle);
        uint32_t key = 0;
        lv_obj_send_event(keys, LV_EVENT_VALUE_CHANGED, &key);
        lv_obj_send_event(apply ? ok : cancel, LV_EVENT_CLICKED, nullptr);
        assert(std::strcmp(lv_textarea_get_text(field), apply ? "abcq" : "abc") == 0);
        assert(!lv_obj_is_valid(root));
    }
    owner.detach();
}
} // namespace
int main(int argc, char** argv)
{
    assert(argc == 2);
    if (!std::strcmp(argv[1], "forward")) plan = Layout::flow(0, false);
    else if (!std::strcmp(argv[1], "reverse")) plan = Layout::flow(8, true);
    else assert(!std::strcmp(argv[1], "native"));
    lv_init();
    auto* display = lv_display_create(320, 240);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels, nullptr, sizeof(pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    boot();
    saver();
    lv_display_set_resolution(display, 240, 240);
    watch();
    pairing();
    feedback();
    operations();
    lv_display_set_resolution(display, 320, 240);
    interrupt();
    input();
    lv_deinit();
}
