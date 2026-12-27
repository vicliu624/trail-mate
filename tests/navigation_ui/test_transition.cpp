#include "ui/app_runtime.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_profile.h"
#include "ui/menu/menu_runtime.h"
#include "ui/support/app_panel.h"
#include "ui/widgets/route_image_strip.h"
#include <cassert>
#include <vector>

namespace ui::menu_runtime
{
Scene scene = Scene::Menu;
void setScene(Scene next) { scene = next; }
Scene currentScene() { return scene; }
} // namespace ui::menu_runtime
namespace ui::menu_profile
{
MenuLayoutProfile profile;
const MenuLayoutProfile& current() { return profile; }
} // namespace ui::menu_profile
namespace ui::menu::dashboard
{
bool isFeedOpen() { return false; }
} // namespace ui::menu::dashboard
static bool fail_exit, fail_queue;
static lv_timer_t* create_timer(lv_timer_cb_t cb, uint32_t delay, void* data)
{
    return fail_exit ? nullptr : lv_timer_create(cb, delay, data);
}
#define lv_timer_create create_timer
#include "app_runtime.cpp"
#undef lv_timer_create

namespace ui::menu_layout
{
static AppScreen* s_pending_app_launch = nullptr;
static lv_obj_t* s_app_panel = nullptr;
static bool visible = true;
void setMenuVisible(bool show)
{
    if (show) cancelPendingLaunch();
    visible = show;
}
lv_result_t enqueue(lv_async_cb_t cb, void* data)
{
    return fail_queue ? LV_RESULT_INVALID : lv_async_call(cb, data);
}
#define lv_async_call enqueue
#include "launcher_actual.inc"
#undef lv_async_call
} // namespace ui::menu_layout

struct App final : AppScreen
{
    int opened = 0, closed = 0;
    const char* stable_id() const override { return "test"; }
    const char* name() const override { return "Test"; }
    const lv_image_dsc_t* icon() const override { return nullptr; }
    void enter(lv_obj_t* parent) override
    {
        assert(parent == ui_app_panel());
        ++opened;
    }
    void exit(lv_obj_t* parent) override
    {
        assert(parent == ui_app_panel());
        ++closed;
    }
};
static void pump()
{
    lv_tick_inc(150);
    lv_timer_handler();
}
int main()
{
    using namespace ui::menu_layout;
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    menu_g = lv_group_create();
    app_g = lv_group_create();
    set_default_group(menu_g);
    main_screen = lv_tileview_create(lv_screen_active());
    auto* home = lv_tileview_add_tile(main_screen, 0, 0, LV_DIR_HOR);
    lv_tileview_add_tile(main_screen, 1, 0, LV_DIR_HOR);
    s_app_panel = lv_tileview_add_tile(main_screen, 0, 1, LV_DIR_HOR);
    mark_app_panel(s_app_panel);
    App a, b;
    ui::menu_profile::profile.input_mode = ui::menu_profile::InputMode::TouchPrimary;
    auto* button = lv_button_create(home);
    lv_obj_add_event_cb(button, menuButtonClickCallback, LV_EVENT_CLICKED, &a);
    auto click = [&]
    { lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr); };
    fail_queue = true;
    click();
    assert(visible && !ui_is_transition_pending() && lv_group_get_default() == menu_g);
    fail_queue = false;
    click();
    assert(!visible && ui_is_transition_pending());
    ui_detach_app(&b);
    assert(ui_is_transition_pending());
    ui_detach_app(&a);
    pump();
    assert(!a.opened && !ui_is_transition_pending() && visible && lv_group_get_default() == menu_g);
    click();
    menu_show();
    pump();
    assert(!a.opened && visible);
    click();
    click();
    pump();
    assert(a.opened == 1 && ui_get_active_app() == &a && !ui_is_transition_pending());
    fail_exit = true;
    ui_request_exit_to_menu();
    assert(!ui_is_transition_pending() && !a.closed);
    fail_exit = false;
    ui_request_exit_to_menu();
    pump();
    assert(a.closed == 1 && visible && !ui_get_active_app());
    click();
    assert(ui_open_app(&b));
    pump();
    assert(a.opened == 1 && b.opened == 1);
    ui_request_exit_to_menu();
    pump();
    assert(visible && b.closed == 1);

    App call;
    for (int mode = 0; mode < 4; ++mode)
    {
        int before = a.opened;
        if (mode == 0)
            click();
        else
            assert(ui_open_app(&a));
        if (mode == 1) ui_request_rebuild_active_app();
        if (mode == 2) ui_request_exit_to_menu();
        assert(ui_present_interruption_app(&call, s_app_panel));
        assert(ui_present_interruption_app(&call, s_app_panel));
        assert(!ui_present_interruption_app(&b, s_app_panel));
        assert(!ui_open_app(&b));
        if (mode == 3) ui_detach_app(&a);
        ui_request_exit_to_menu();
        pump();
        assert(ui_get_active_app() == &call && ui_is_overlay_active());
        assert(call.opened == mode + 1 && !visible);
        ui_dismiss_interruption_app(s_app_panel);
        ui_dismiss_interruption_app(s_app_panel);
        pump();
        assert(!ui_is_overlay_active() && !ui_is_interruption_app_active());
        assert(call.closed == call.opened && !ui_is_transition_pending());
        assert(a.opened == before + (mode == 0 ? 0 : mode == 1 ? 2
                                                               : 1));
        if (mode == 1)
        {
            assert(!visible && ui_get_active_app() == &a);
            ui_request_exit_to_menu();
            pump();
        }
        assert(visible && !ui_get_active_app() && a.opened == a.closed);
    }

    namespace strip = ui::widgets::route_image_strip;
    for (int cycle = 0; cycle < 100; ++cycle)
    {
        strip::Widget widget;
        auto* parent = lv_obj_create(lv_screen_active());
        strip::create(parent, widget);
        strip::Item items[2]{};
        strip::set_items(widget, items, 2);
        strip::set_hidden(widget, false);
        assert(widget.slot_button && strip::handle_key(widget, LV_KEY_DOWN));
        assert(widget.selected_index == 1);
        assert(strip::handle_key(widget, LV_KEY_ENTER) && widget.fullscreen_root);
        lv_obj_delete(widget.fullscreen_root);
        assert(!widget.fullscreen_visible && !widget.fullscreen_root);
        assert(strip::handle_key(widget, LV_KEY_ENTER));
        if (cycle % 2)
        {
            strip::set_selection_callback(
                widget, [](size_t selected, void* data)
                {
                assert(selected==1);
                strip::reset(*static_cast<strip::Widget*>(data)); },
                &widget);
            lv_obj_send_event(widget.slot_button, LV_EVENT_CLICKED, nullptr);
            assert(widget.items.empty() && !widget.items.capacity());
        }
        lv_obj_delete(parent);
        assert(!widget.root && !widget.fullscreen_root && !widget.slot_button);
        strip::reset(widget);
    }
    pump();
    lv_obj_delete(main_screen);
    lv_group_delete(menu_g);
    lv_group_delete(app_g);
    lv_display_delete(display);
    lv_deinit();
}
