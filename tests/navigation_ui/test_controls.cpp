#include "ui/components/dialog_frame.h"
#include "ui/page/page_profile.h"
#include "ui/support/native_navigation_controls.h"
#include "ui/widgets/top_bar.h"
#include <cassert>
#include <cstring>
#include <vector>
static bool fail_queue = false;
static unsigned queued = 0;
static lv_result_t queue_async(lv_async_cb_t callback, void* context)
{
    ++queued;
    return fail_queue ? LV_RESULT_INVALID : lv_async_call(callback, context);
}
#define lv_async_call queue_async
#include "ui/support/deferred_ui_call.h"
#undef lv_async_call

namespace gps_fixture
{
lv_obj_t *s_root = nullptr, *s_map_help_modal = nullptr, *s_map_help_previous_focus = nullptr, *s_map_help_btn = nullptr;
lv_group_t* app_g = nullptr;
ui::widgets::TopBar s_top_bar{};
void open_map_help_modal();
ui::support::DeferredUiCall<open_map_help_modal> s_map_help_open;
bool is_help_key(uint32_t key) { return key == 'h'; }
void consume_key_event(lv_event_t* event) { lv_event_stop_processing(event); }
lv_obj_t *s_map_center_btn = nullptr, *s_map_zoom_label = nullptr;
#include "gps_tools.inc"
MapTools tools = MapTools::Default;
MapTools map_tools() { return tools; }
void add_map_controls_to_group(lv_group_t* group)
{
    if (map_tools_foldable(map_tools()) && !map_tools_open())
        lv_group_add_obj(group, lv_obj_get_parent(s_map_zoom_label));
    else
        lv_group_add_obj(group, s_map_help_btn);
}
#if !LV_FONT_MONTSERRAT_10
#define lv_font_montserrat_10 lv_font_montserrat_12
#endif
#include "gps_help.inc"
} // namespace gps_fixture
namespace ui::i18n
{
const char* tr(const char* key) { return key; }
void set_label_text(lv_obj_t* object, const char* text) { lv_label_set_text(object, text); }
void set_content_label_text_raw(lv_obj_t* object, const char* text) { lv_label_set_text(object, text); }
} // namespace ui::i18n
namespace ui::page_profile
{
const PageLayoutProfile& current()
{
    static PageLayoutProfile profile;
    profile.large_touch_hitbox = true;
    return profile;
}
} // namespace ui::page_profile
namespace node_fixture
{
using ui::i18n::set_label_text;
constexpr unsigned kHexAmber = 0xEBA341, kHexAmberDark = 0xC98118, kHexLine = 0xE7C98F;
const auto kColorButtonBg = lv_color_hex(0xFAF0D8), kColorTextPrimary = lv_color_hex(0x6B4A1E);
void apply_layer_button_style(lv_obj_t*, lv_obj_t*, bool) {}
void on_layer_popup_key(lv_event_t*) {}
namespace map_viewport
{
struct
{
    unsigned map_source = 0;
    bool contour_enabled = false;
} layer;
auto current_layer_state() { return layer; }
const char* layer_contour_status_key(bool enabled) { return enabled ? "Contour: ON" : "Contour: OFF"; }
std::string layer_base_summary_text(unsigned source) { return std::to_string(source); }
} // namespace map_viewport
#include "node_layers.inc"
} // namespace node_fixture

static lv_obj_t* button(lv_obj_t* parent)
{
    auto* object = lv_btn_create(parent);
    lv_obj_set_size(object, LV_PCT(100), 52);
    lv_obj_set_user_data(object, lv_label_create(object));
    return object;
}
int main()
{
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, static_cast<uint32_t>(pixels.size() * 2), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    const auto frame = ui::components::dialog_frame::create(lv_screen_active(), {"Navigation", 304, 224});
    auto* group = lv_group_create();
    ui::support::NativeNavigationControls controls;
    controls.status = lv_label_create(frame.body);
    controls.close = frame.close;
    controls.replan = button(frame.body);
    controls.reload = button(frame.body);
    controls.automatic = lv_checkbox_create(frame.body);
    auto* stop = controls.createStop(frame.panel, "Stop navigation", nullptr, nullptr, true);
    auto* replan_caption = lv_obj_get_child(controls.replan, 0);
    auto* stop_caption = lv_obj_get_child(stop, 0);
    for (auto* target : {stop, controls.replan})
    {
        auto* icon = lv_label_create(target);
        lv_label_set_text(icon, "icon");
        lv_obj_move_to_index(icon, 0);
    }
    lv_group_add_obj(group, controls.replan);
    lv_group_add_obj(group, frame.close);
    ui::support::NativeNavigationControls::View view;
    view.active = view.ready = view.session = true;
    controls.update(view, "/routes/navigation/original.tmroute");
    assert(!std::strcmp(lv_label_get_text(controls.status), "Current: original.tmroute"));
    assert(!std::strcmp(lv_label_get_text(replan_caption), "Replan from here"));
    view.replanning = true;
    lv_group_focus_obj(controls.replan);
    controls.update(view, "/routes/navigation/original.tmroute");
    assert(!std::strcmp(lv_label_get_text(replan_caption), "Cancel replan"));
    assert(lv_group_get_focused(group) == frame.close);
    view.replanning = false;
    view.failed = true;
    controls.update(view, "/routes/navigation/original.tmroute");
    assert(!std::strcmp(lv_label_get_text(replan_caption), "Retry replan"));
    view.failed = false;
    view.arrived = true;
    view.active = false;
    controls.update(view, "/routes/navigation/original.tmroute");
    assert(lv_obj_has_state(controls.replan, LV_STATE_DISABLED));
    assert(lv_obj_has_flag(controls.automatic, LV_OBJ_FLAG_HIDDEN));
    assert(!std::strcmp(lv_label_get_text(stop_caption), "Finish navigation"));
    assert(!std::strcmp(lv_label_get_text(lv_obj_get_child(stop, 0)), "icon"));
    controls.update(view, "C:\\routes\\saved.tmroute");
    assert(!std::strcmp(lv_label_get_text(controls.status), "Completed: saved.tmroute"));
    controls.setPathLabel(controls.status, "Current", nullptr, "No track yet");
    assert(!std::strcmp(lv_label_get_text(controls.status), "Current: No track yet"));
    lv_obj_update_layout(frame.panel);
    lv_area_t before{}, after{};
    lv_obj_get_coords(stop, &before);
    lv_obj_scroll_to_y(frame.body, 10000, LV_ANIM_OFF);
    lv_obj_update_layout(frame.panel);
    lv_obj_get_coords(stop, &after);
    assert(!std::memcmp(&before, &after, sizeof(before)));
    assert(before.y1 >= 0 && before.y2 < 240 && before.y2 - before.y1 + 1 >= 44);
    controls.reset();
    lv_obj_delete(frame.overlay);
    {
        using namespace node_fixture;
        auto& popup = s_layer_popup;
        popup.bg = lv_obj_create(lv_screen_active());
        popup.open = true;
        auto click = [](lv_event_t*) {};
        for (unsigned i = 0; i < 3; ++i)
            popup.source_btns[i] = create_layer_popup_button(popup.bg, "Source", click, i);
        popup.contour_btn = create_layer_popup_button(popup.bg, "Contour: OFF", click, 0);
        auto* caption = lv_obj_get_child(popup.contour_btn, 0);
        auto* icon = lv_label_create(popup.contour_btn);
        lv_label_set_text(icon, "icon");
        lv_obj_move_to_index(icon, 0);
        lv_obj_move_to_index(popup.source_btns[2], 0);
        for (unsigned i = 0; i < 3; ++i)
        {
            map_viewport::layer = {i, i == 1};
            refresh_layer_popup_labels();
            assert(!std::strcmp(lv_label_get_text(icon), "icon"));
            assert(!std::strcmp(lv_label_get_text(caption), i == 1 ? "Contour: ON" : "Contour: OFF"));
            for (unsigned j = 0; j < 3; ++j)
                assert(lv_obj_get_style_outline_width(popup.source_btns[j], LV_PART_MAIN) == (i == j ? 2 : 0));
        }
        lv_obj_delete(popup.bg);
        popup = {};
    }
    using namespace gps_fixture;
    s_root = lv_screen_active();
    app_g = group;
    s_map_help_btn = button(s_root);
    lv_group_add_obj(group, s_map_help_btn);
    const auto tick = []
    { lv_tick_inc(25); lv_timer_handler(); };
    fail_queue = true;
    assert(!s_map_help_open.request());
    fail_queue = false;
    for (int cycle = 0; cycle < 100; ++cycle)
    {
        queued = 0;
        assert(s_map_help_open.request() && s_map_help_open.request() && queued == 1);
        s_map_help_open.cancel();
        tick();
        assert(!s_map_help_modal);
        assert(s_map_help_open.request());
        tick();
        assert(s_map_help_modal && queued == 2);
        auto* body = lv_group_get_focused(group);
        auto* panel = lv_obj_get_parent(body);
        auto* decoration = lv_obj_create(panel);
        lv_obj_add_flag(decoration, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_move_to_index(decoration, 0);
        lv_obj_move_to_index(lv_obj_create(s_map_help_modal), 0);
        lv_obj_update_layout(s_map_help_modal);
        const auto initial = lv_obj_get_scroll_y(body);
        uint32_t key = 's';
        lv_obj_send_event(body, LV_EVENT_KEY, &key);
        assert(lv_obj_get_scroll_y(body) == initial + 18);
        key = 'W';
        lv_obj_send_event(body, LV_EVENT_KEY, &key);
        assert(lv_obj_get_scroll_y(body) == initial);
        key = LV_KEY_ESC;
        lv_obj_send_event(body, LV_EVENT_KEY, &key);
        assert(!s_map_help_modal && lv_group_get_focused(group) == s_map_help_btn);
    }

    auto* zoom = button(s_root);
    s_map_zoom_label = lv_label_create(zoom);
    s_map_center_btn = button(s_root);
    for (auto mode : {MapTools::Floating, MapTools::Palette, MapTools::Rail})
    {
        tools = mode;
        for (bool folded : {true, false})
        {
            if (folded) lv_obj_add_flag(s_map_center_btn, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(s_map_center_btn, LV_OBJ_FLAG_HIDDEN);
            assert(s_map_help_open.request());
            tick();
            assert(s_map_help_modal);
            uint32_t key = LV_KEY_ESC;
            lv_obj_send_event(lv_group_get_focused(group), LV_EVENT_KEY, &key);
            const auto* expected = folded && mode != MapTools::Rail ? zoom : s_map_help_btn;
            assert(!s_map_help_modal && lv_group_get_focused(group) == expected);
        }
    }
    lv_group_delete(group);
    lv_display_delete(display);
}
