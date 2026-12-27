#include "display_fixture.h"
#include "map_page.cpp"
#include "ui/mono/screens/screen_240x320/page_layout.h"

lv_group_t* app_g = nullptr;
lv_group_t* menu_g = nullptr;
static int exits = 0;
void ui_request_exit_to_menu() { ++exits; }
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }

namespace ui::skin
{
Route overridden = Route::Invalid;
Layout selected;
Layout layout(Route route)
{
    return route == overridden ? selected : Layout{};
}
} // namespace ui::skin

// Keep the production map stage, status and soft keys. No tile provider is
// required for measuring the LVGL viewport or testing modal input ownership.
namespace ui::widgets::map
{
Runtime::~Runtime() = default;
void destroy(Runtime&) {}
Widgets create(Runtime&, lv_obj_t*, uint32_t) { return {}; }
void set_size(Runtime&, lv_coord_t width, lv_coord_t height) { CHECK(width == 240 && height == 240); }
void set_gesture_callback(Runtime&, GestureCallback, void*) {}
void set_gesture_enabled(Runtime&, bool) {}
} // namespace ui::widgets::map
namespace geocaching::ui::shell
{
void endMapOverlays() {}
} // namespace geocaching::ui::shell

namespace ui::mono::screens::screen_240x320
{
ProtocolProbePort* protocolProbePort() { return nullptr; }
namespace detail
{
void reset_page_state(PageKind) {}
void reset_settings_page_state() {}
void reset_team_page_state() {}
void reset_direct_chat_flow() {}
void destroy_sky_plot_page() {}
const char* settings_title(PageKind owner) { return owner == PageKind::Map ? "Settings" : nullptr; }
bool run_page_action(Action) { return false; }
void create_page_actions(PageKind kind)
{
    if (kind == PageKind::Map) add_map_actions();
    if (kind == PageKind::Team)
    {
        add_action("Back", Action::Back, 0, 0, 60);
        add_action("Leave", Action::TeamLeave, 0, 0, 60);
    }
    if (kind == PageKind::Settings) add_action("Back", Action::Back, 0, 0, 60);
}
void refresh_page()
{
    if (s_state.adapter->page_kind() == PageKind::Map)
    {
        CHECK(ensure_map_page_state());
        ensure_map_viewport();
    }
    layout_softkeys();
}
} // namespace detail
} // namespace ui::mono::screens::screen_240x320

using namespace ui::mono::screens::screen_240x320;
using ui::skin::Layout;
using ui::skin::Route;

static lv_area_t bounds(lv_obj_t* obj)
{
    lv_area_t box{};
    lv_obj_get_coords(obj, &box);
    return box;
}

static void check_page(PageKind kind, Route route, Layout layout)
{
    using namespace ui::mono::screens::screen_240x320::detail;
    ui::skin::overridden = route;
    ui::skin::selected = layout;
    ScreenApp app("test", "Page", kind);
    app.enter(lv_screen_active());
    lv_obj_update_layout(s_state.root);
    const int origin = layout.reverse() ? 60 : 0;
    CHECK(bounds(lv_obj_get_parent(s_state.title)).y1 == origin);
    CHECK(bounds(s_state.footer).y2 < origin + 260);
    auto* menu = label(s_state.root, "Menu");
    CHECK(menu);
    auto* button = lv_obj_get_parent(menu);
    auto* bar = lv_obj_get_parent(button);
    CHECK(lv_obj_get_height(button) == 44);
    CHECK(lv_obj_get_height(bar) == 60 - layout.gap());
    CHECK(bounds(bar).y1 == (origin ? 0 : 260 + layout.gap()));
    CHECK(bounds(bar).y2 == (origin ? 59 - layout.gap() : 319));
    if (kind == PageKind::Settings)
    {
        // Scanning and connecting can use identical button labels. A page
        // transition still has to re-place the visible actions and anchor.
        for (auto subpage : {Route::SettingsDetail, Route::SettingsEditor, Route::WifiScan, Route::WifiConnect, Route::Secret})
        {
            ui::skin::overridden = subpage;
            apply_subpage_layout(subpage);
            layout_softkeys();
            lv_obj_update_layout(s_state.root);
            const bool first = !layout.native() && layout.reverse() != (subpage == Route::Secret);
            CHECK(bounds(bar).y1 == (first ? 0 : 260 + layout.gap()));
            CHECK(bounds(lv_obj_get_parent(s_state.title)).y1 == (first ? 60 : 0));
            CHECK(bounds(button).y1 == bounds(s_state.actions[0].button).y1);
            CHECK(bounds(s_state.footer).y2 < (first ? 320 : 260));
        }
        ui::skin::overridden = route;
        apply_subpage_layout(route);
        layout_softkeys();
        lv_obj_update_layout(s_state.root);
        CHECK(bounds(bar).y1 == (origin ? 0 : 260 + layout.gap()));
    }
    if (kind == PageKind::Team)
    {
        // A confirmation may have a layout of its own. Repositioning
        // cannot steal focus from Cancel or move the menu off the screen.
        const auto confirm = Layout::flow(layout.gap() ? 0 : 8, !layout.reverse());
        const auto* cancel = s_state.actions[0].button;
        const auto* leave = s_state.actions[1].button;
        for (int iteration = 0; iteration < 3; ++iteration)
        {
            ui::skin::overridden = Route::TeamConfirm;
            ui::skin::selected = confirm;
            set_action(0, "Cancel", Action::TeamLeaveCancel);
            set_action(1, "Leave", Action::TeamLeaveConfirm);
            lv_group_focus_obj(s_state.actions[1].button);
            layout_softkeys();
            lv_obj_update_layout(s_state.root);
            CHECK(bounds(bar).y1 == (confirm.reverse() ? 0 : 260 + confirm.gap()));
            CHECK(bounds(button).y1 == bounds(s_state.actions[0].button).y1);
            CHECK(bounds(button).y1 == bounds(s_state.actions[1].button).y1);
            CHECK(lv_group_get_focused(app_g) == cancel);
            CHECK(s_state.actions[1].button == leave);
            ui::skin::overridden = route;
            ui::skin::selected = layout;
            set_action(0, "Back", Action::Back);
            set_action(1, "Leave", Action::TeamLeave);
            layout_softkeys();
            lv_obj_update_layout(s_state.root);
            CHECK(bounds(bar).y1 == (origin ? 0 : 260 + layout.gap()));
            CHECK(bounds(lv_obj_get_parent(s_state.title)).y1 == origin);
        }
    }
    if (kind == PageKind::Map)
    {
        auto* stage = s_map_page.stage;
        CHECK(bounds(stage).y1 == origin && bounds(stage).y2 == origin + 239);
        CHECK(bounds(s_map_page.status).y1 == origin + 242 && bounds(s_map_page.status).y2 == origin + 259);
        const int y = origin ? 28 : 288;
        touch(200, y);
        CHECK(lv_group_get_default() != app_g);
        touch(40, y);
        CHECK(lv_group_get_default() == app_g && exits == 0);

        // A retained map and the nested settings page can use different layouts.
        lv_group_send_data(app_g, 'G');
        CHECK(s_state.adapter->page_kind() == PageKind::Settings);
        lv_obj_update_layout(s_state.root);
        CHECK(bounds(lv_obj_get_parent(s_state.title)).y1 == 0);
        touch(40, 288);
        CHECK(s_state.adapter == &app && s_map_page.stage == stage);
        CHECK(bounds(stage).y1 == origin && exits == 0);
    }
    app.exit(lv_screen_active());
    CHECK(lv_obj_get_child_count(lv_screen_active()) == 0);
}

int main(int argc, char** argv)
{
    auto* display = init_display(argc, argv);
    app_g = lv_group_create();
    const struct
    {
        PageKind kind;
        Route route;
    } pages[] = {
        {PageKind::Map, Route::MonoMap},
        {PageKind::SkyPlot, Route::MonoSkyPlot},
        {PageKind::Network, Route::MonoNetwork},
        {PageKind::Settings, Route::MonoSettings},
        {PageKind::Tracker, Route::MonoTracker},
        {PageKind::Walkie, Route::MonoWalkie},
        {PageKind::Sstv, Route::MonoSstv},
        {PageKind::UsbStorage, Route::MonoUsbStorage},
        {PageKind::Chat, Route::MonoChat},
        {PageKind::Team, Route::MonoTeam},
        {PageKind::Contacts, Route::MonoContacts},
        {PageKind::Extensions, Route::MonoExtensions},
        {PageKind::ProtocolProbe, Route::MonoProtocolProbe},
    };
    for (auto page : pages)
        for (auto layout : {Layout{}, Layout::flow(8, false), Layout::flow(0, true), Layout::flow(8, true)})
            check_page(page.kind, page.route, layout);
    set_default_group(nullptr);
    lv_group_delete(app_g);
    lv_indev_delete(pointer);
    lv_display_delete(display);
    lv_deinit();
}
