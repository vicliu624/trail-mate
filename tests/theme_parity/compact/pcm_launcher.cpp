#include "display_fixture.h"
#include "lvgl.h"
#include "parity.h"
#include "ui/app_runtime.h"
#include "ui/tdeck_pro/text_shell.h"
#include <iterator>

namespace shell = ui::tdeck_pro::text_shell;
lv_obj_t* main_screen = nullptr;
lv_group_t* menu_g = nullptr;
lv_group_t* app_g = nullptr;
void requestLvglFullRefresh() {}
AppScreen* ui_get_active_app() { return nullptr; }
bool ui_is_overlay_active() { return false; }
void ui_switch_to_app(AppScreen*, lv_obj_t*) { CHECK(false); }
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }

// Only descriptors are consumed by the launcher. The ScreenApp harness
// exercises the actual page bodies in a separate process.
struct Entry final : AppScreen
{
    const char* id;
    const char* label;
    Entry(const char* id, const char* label) : id(id), label(label) {}
    const char* stable_id() const override { return id; }
    const char* name() const override { return label; }
    const lv_image_dsc_t* icon() const override { return nullptr; }
    void enter(lv_obj_t*) override { CHECK(false); }
    void exit(lv_obj_t*) override { CHECK(false); }
};

int main()
{
    init_display(0, nullptr);
    parity::start();
    Entry entries[] = {{"map", "Map"}, {"chat", "Chat"}, {"contacts", "Contacts"}, {"team", "Team"}, {"settings", "Setting"}, {"sky_plot", "Sky Plot"}, {"tracker", "Tracker"}, {"network", "Network"}, {"extensions", "Extensions"}, {"energy_sweep", "Protocol Probe"}, {"walkie_talkie", "Walkie Talkie"}, {"usb_mass_storage", "USB Disk"}};
    AppScreen* apps[std::size(entries)];
    for (size_t i = 0; i < std::size(entries); ++i) apps[i] = &entries[i];
    auto catalog = ui::makeStaticAppCatalogState(apps);
    shell::init({ui::makeStaticAppCatalog(&catalog)});
    shell::set_time_text("09:41:35");
    shell::set_battery_text("Battery 82%");
    parity::frame("Dashboard", "home");
    shell::toggle_help();
    parity::frame("Dashboard", "help");
    shell::toggle_help();
    touch(120, 300);
    parity::frame("Dashboard", "tools");
    touch(40, 300);
    touch(200, 300);
    CHECK(lv_group_get_default() != menu_g);
    parity::frame("Navigation", "home-menu");
    touch(32, 85);
    touch(185, 41);
    CHECK(lv_group_get_default() != menu_g);
    parity::frame("Dashboard", "categories");
    lv_deinit();
}
