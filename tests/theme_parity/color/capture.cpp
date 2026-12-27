// Each invocation starts a fresh LVGL instance and reads a real signed theme.
#include "native_runtime.cpp"
#include "ui/screens/chat/chat_compose_components.h"
#include "ui/screens/gps/gps_page_runtime.h"
#include "ui/screens/node_info/node_info_page_components.h"
#include "ui/theme/design.h"
#include "ui/theme/selection.h"
#include "ui/widgets/busy_overlay.h"
#include <cassert>
#include <cstring>
#include <png.h>
#include <vector>

using ui::skin::Layout;
using ui::skin::Route;
static bool seen[unsigned(Route::Count)];
extern "C" Layout __real__ZN2ui4skin6layoutENS0_5RouteE(Route);
extern "C" Layout __wrap__ZN2ui4skin6layoutENS0_5RouteE(Route route)
{
    assert(route < Route::Count);
    seen[unsigned(route)] = true;
    return __real__ZN2ui4skin6layoutENS0_5RouteE(route);
}

void insert_card(bool present);
void schedule_preview();
void header_bounds();
void set_control_title();
void delivery_fixture(const std::string&);
void team_fixture(int);
void settings_fixture(int);
void extensions_fixture(int);
void probe_fixture(int);
void network_fixture();
void contact_fixture();
void track_fixture();
void route_fixture();

static lv_obj_t* owner(lv_obj_t* root, const char* text)
{
    if (lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(root, &lv_label_class) && !std::strcmp(lv_label_get_text(root), text))
        return lv_obj_get_parent(root);
    for (unsigned i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* obj = owner(lv_obj_get_child(root, i), text)) return obj;
    return nullptr;
}

static void click(const char* text)
{
    auto* button = owner(lv_screen_active(), text);
    if (!button) button = owner(lv_layer_top(), text);
    assert(button);
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
}

static void subpage(int route, std::string state)
{
    if (route == 41 || (route >= 58 && route <= 63) || route == 79)
        settings_fixture(route);
    else if (route == 9 || route == 10 || route == 67 || route == 68)
    {
        if (route != 9 && route != 68) schedule_preview();
        extensions_fixture(route);
        if (route == 10) click("Menu");
    }
    else if ((route == 4 || route == 85) && state != "conversation") delivery_fixture(state);
    else if (route == 44 || route == 45 || route == 47 || route == 83)
    {
        if (state != "empty") team_fixture(route);
    }
    else if (route == 43) contact_fixture();
    else if (route == 46)
    {
        preview_exit_page();
        static chat::ui::ChatComposeScreen editor(lv_screen_active(), chat::ConversationId(chat::ChannelId::TEAM));
        editor.setHeaderText("Ridgeline");
    }
    else if (route == 48) route_fixture();
    else if (route == 49)
    {
        preview_exit_page();
        gps::ui::runtime::enter(nullptr, lv_screen_active(), gps::ui::shell::Projection::GpsStatus);
    }
    else if (route == 53) click("Menu");
    else if (route == 54 && state == "browser") network_fixture();
    else if (route == 56 || route == 57) probe_fixture(route);
    else if (route == 66)
    {
        ui::widgets::busy_overlay::show("Install", "Checking package");
        ui::widgets::busy_overlay::set_progress(75, Route::InstallProgress);
        assert(ui::widgets::busy_overlay::visible());
    }
    else if (route == 75)
    {
        preview_exit_page();
        node_info::ui::create(lv_screen_active());
        chat::contacts::PeerDirectoryItem node{};
        node.node_id = 123;
        node.position.valid = true;
        node.position.latitude_i = 312304000;
        node.position.longitude_i = 1214737000;
        node_info::ui::set_node_info(node);
    }
    else if (route == 86) track_fixture();
    else if (state == "library")
    {
        click("After the rain");
        native_tick(64);
        click("Library");
    }
    else if (state == "playing") click("After the rain");
    else if (state == "menu") click("Menu");
    else if (state == "last")
    {
        assert(menu_g);
        auto* item = lv_group_get_obj_by_index(menu_g, lv_group_get_obj_count(menu_g) - 1);
        lv_group_focus_obj(item);
        lv_obj_scroll_to_view(item, LV_ANIM_OFF);
    }
}

static void write_png(const std::string& path, const uint16_t* frame)
{
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = lv_display_get_horizontal_resolution(display);
    image.height = lv_display_get_vertical_resolution(display);
    image.format = PNG_FORMAT_RGB;
    std::vector<uint8_t> rgb(3 * image.width * image.height);
    auto* p = rgb.data();
    for (unsigned i = 0; i < image.width * image.height; ++i)
    {
        const auto v = frame[i];
        *p++ = (v >> 11) * 255 / 31;
        *p++ = ((v >> 5) & 63) * 255 / 63;
        *p++ = (v & 31) * 255 / 31;
    }
    assert(png_image_write_to_file(&image, path.c_str(), 0, rgb.data(), 0, nullptr));
}

#if defined(ARDUINO_T_DECK)
static void settle()
{
    for (int i = 0; i < 12; ++i) native_tick(32);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
}

static void tap(const char* name)
{
    auto* control = owner(lv_layer_top(), name);
    if (!control) control = owner(lv_screen_active(), name);
    assert(control && !lv_obj_has_state(control, LV_STATE_DISABLED));
    lv_obj_scroll_to_view(control, LV_ANIM_OFF);
    lv_obj_update_layout(control);
    assert(lv_obj_is_visible(control));
    lv_area_t area;
    lv_obj_get_coords(control, &area);
    const int x = (area.x1 + area.x2) / 2;
    const int y = (area.y1 + area.y2) / 2;
    assert(x >= 0 && x < 320 && y >= 0 && y < 240);
    std::printf("Tap %s at %d %d\n", name, x, y);
    native_pointer(x, y, 1);
    native_tick(60);
    native_pointer(x, y, 0);
    settle();
}

static void lifecycle(const std::string& phase, const std::string& out)
{
    const bool active = phase == "restore";
    ui::skin::initialize(false);
    assert(!ui::skin::rescue() && ui::skin::next_console() == active);
    const auto save = [&](const char* name)
    {
        std::printf("%s %s\n", name, native_snapshot());
        write_png(out + "/" + name + ".png", pixels);
    };
    native_open_page(8);
    settle();
    if (phase == "install") save("01-extensions");
    tap("Menu");
    if (phase == "install") save("02-menu");
    tap("Theme");
    const auto* view = ui::skin::preview();
    assert(view && view->valid && !view->multiple && view->selected == active);
    assert((std::strcmp(view->active, "Default") != 0) == active);
    if (phase == "install")
    {
        assert(view->offered && !view->confirming);
        save("03-available");
        tap("Install");
        assert(view->offered && view->confirming);
        save("04-install-confirmation");
        tap("Cancel");
        assert(view->offered && !view->confirming);
        save("05-install-cancelled");
        tap("Install");
        tap("Confirm");
        assert(!view->offered && !view->selected && view->removable());
        save("06-installed");
        tap("Use theme");
        assert(view->selected && ui::skin::next_console() && !std::strcmp(view->active, "Default"));
        save("07-activation-pending");
    }
    else if (active)
    {
        assert(view->locked && !view->removable());
        save("08-active-after-restart");
        tap("Use Default");
        assert(!view->selected && !ui::skin::next_console() && view->locked && !view->removable());
        save("09-default-pending");
    }
    else
    {
        assert(phase == "remove" && view->removable());
        save("10-default-after-restart");
        tap("Uninstall");
        assert(view->confirming && !view->offered);
        save("11-uninstall-confirmation");
        tap("Cancel");
        assert(!view->confirming && view->removable());
        save("12-uninstall-cancelled");
        tap("Uninstall");
        tap("Confirm");
        assert(view->offered && !view->confirming && !view->selected);
        save("13-uninstalled");
    }
}
#endif

int main(int argc, char** argv)
{
    assert(argc == 6 || (argc == 4 && std::string(argv[1]) == "lifecycle"));
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    setenv("TZ", "UTC", 1);
#if defined(ARDUINO_T_LORA_PAGER)
    native_init(0);
#else
    native_init(1);
#endif
    const uint16_t* frame = pixels;
#if defined(TRAIL_MATE_ESP_BOARD_TAB5)
    static uint16_t tablet[1280 * 720];
    lv_display_set_buffers(display, tablet, nullptr, sizeof(tablet), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_resolution(display, 1280, 720);
    frame = tablet;
    page_profile = ui::page_profile::make_tab5_profile();
#elif defined(ARDUINO_T_WATCH_S3)
    lv_display_set_resolution(display, 240, 240);
    page_profile = ui::page_profile::make_default_profile(240, 240);
#endif
    setenv("TRAIL_MATE_SD_ROOT", "sd", 1);
    setenv("TRAIL_MATE_SETTINGS_ROOT", "settings", 1);
#if defined(ARDUINO_T_DECK)
    if (argc == 4)
    {
        lifecycle(argv[2], argv[3]);
        return 0;
    }
#endif
    assert(argc == 6);
    const bool custom = std::string(argv[1]) == "design";
    const bool external = custom || std::string(argv[1]) == "external";
    // The factory run boots with no card. Insert the same card afterwards
    // so library and application content are identical in both runs.
    insert_card(external);
    ui::skin::initialize(false);
    insert_card(true);
    assert(!ui::skin::rescue());
    assert(ui::skin::next_console() == external);
    assert(!ui::skin::console() && (ui::skin::design() != nullptr) == custom);
    const int route = std::atoi(argv[4]);
    assert(route > 0 && unsigned(route) < unsigned(Route::Count));
    std::memset(seen, 0, sizeof(seen));
    native_open_page(std::atoi(argv[2]));
    native_tick(64);
    subpage(route, argv[5]);
    for (int i = 0; i < 12; ++i) native_tick(32);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
    assert(!ui::skin::rescue() && ui::skin::next_console() == external);
    if (route == 10 || route == 67 || route == 68) header_bounds();
    std::printf("%s\n", native_snapshot());
    std::printf("Layout calls:");
    for (unsigned i = 0; i < unsigned(Route::Count); ++i)
        if (seen[i]) std::printf(" %u", i);
    std::printf("\n");
    const auto actual = route == 84 ? 3 : route == 85 ? 4
                                                      : route;
    // Navigation is a fixed, non-configurable route. Its menu still has to
    // run through the real launcher, navigation controller and help overlay.
    assert(seen[route == 32 ? 1 : actual]);
    write_png(argv[3], frame);
    const size_t count = lv_display_get_horizontal_resolution(display) * lv_display_get_vertical_resolution(display);
    const auto save = [&](const char* suffix)
    {
        FILE* raw = std::fopen((std::string(argv[3]) + suffix).c_str(), "wb");
        assert(raw && std::fwrite(frame, 2, count, raw) == count);
        std::fclose(raw);
    };
    save(".rgb565");
    if (route == 10 || route == 67 || route == 68)
    {
        set_control_title();
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(display);
        save(".control.rgb565");
    }
}
