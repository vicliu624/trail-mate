#include "display_fixture.h"
#include "platform/ui/a7682e_cellular_runtime.h"
#include "ui/LV_Helper.h"
#include "ui/app_runtime.h"
#include "ui/localization.h"
#include "ui/tdeck_pro/text_shell.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"

#include <cstring>
#include <iterator>

namespace shell = ui::tdeck_pro::text_shell;
namespace modem = platform::ui::a7682e;

#if defined(TRAIL_MATE_THEME_TEST)
bool ui::skin::console()
{
    return true;
}
#endif

#if defined(TRAIL_MATE_LAYOUT_TEST)
ui::skin::Layout ui::skin::layout(Route route)
{
    if (route != Route::Dashboard) return {};
#if defined(TRAIL_MATE_THEME_TEST)
    return Layout::grid(1, 6, 2);
#else
    return Layout::grid(2, 3, 5);
#endif
}
#endif

lv_obj_t* main_screen = nullptr;
lv_group_t* menu_g = nullptr;
lv_group_t* app_g = nullptr;

namespace
{
modem::Status network;
AppScreen* active = nullptr;
unsigned full_refreshes = 0;
bool overlay = false;

struct Entry final : AppScreen
{
    const char* id;
    const char* caption;
    Entry(const char* id, const char* caption) : id(id), caption(caption) {}
    const char* stable_id() const override { return id; }
    const char* name() const override { return caption; }
    const lv_image_dsc_t* icon() const override { return nullptr; }
    void enter(lv_obj_t* parent) override
    {
        CHECK(parent && parent != shell::menu_panel() && !active);
        active = this;
    }
    void exit(lv_obj_t*) override { active = nullptr; }
};

// Deliberately keep catalog order distinct from the launcher's visual order.
Entry entries[] = {
    {"phone", "Phone"},
    {"sms", "Messages"},
    {"email", "Mail"},
    {"map", "Map"},
    {"sky_plot", "Sky Plot"},
    {"tracker", "Tracker"},
    {"chat", "Chat"},
    {"contacts", "Contacts"},
    {"team", "Team"},
    {"energy_sweep", "Protocol Probe"},
    {"usb_mass_storage", "USB Disk"},
    {"extensions", "Extensions"},
    {"cellular", "Wireless"},
    {"settings", "Settings"},
};

void expect_focus(const char* name)
{
    // Dotted labels resolve their final text once their layout is known.
    lv_obj_update_layout(shell::menu_panel());
    auto* focus = lv_group_get_focused(menu_g);
    if (!focus || !label(focus, name))
    {
        auto* caption = focus ? lv_obj_get_child_by_type(focus, 0, &lv_label_class) : nullptr;
        std::fprintf(stderr, "Expected '%s', focused '%s'\n", name, caption ? lv_label_get_text(caption) : "(none)");
    }
    CHECK(focus && label(focus, name));
}

void expect_app(const char* id)
{
    CHECK(active && !std::strcmp(active->stable_id(), id));
    CHECK(lv_obj_has_flag(shell::menu_panel(), LV_OBJ_FLAG_HIDDEN));
    CHECK(!shell::handle_key('p'));
    active->exit(nullptr);
    lv_tileview_set_tile_by_index(main_screen, 0, 0, LV_ANIM_OFF);
    shell::set_visible(true);
    set_default_group(menu_g);
}

void touch_option(const char* name)
{
    auto* group = lv_group_get_default();
    CHECK(group && group != menu_g);
    for (uint32_t index = 0; index < lv_group_get_obj_count(group); ++index)
    {
        auto* row = lv_group_get_obj_by_index(group, index);
        if (!label(row, name)) continue;
        lv_obj_update_layout(row);
        lv_area_t area{};
        lv_obj_get_coords(row, &area);
        touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
        return;
    }
    std::fprintf(stderr, "Missing menu entry '%s'\n", name);
    std::exit(1);
}

void categories()
{
    auto* panel = shell::menu_panel();
    auto* previous = lv_group_get_focused(menu_g);
    auto* title = label(panel, "Home");
    CHECK(title);
    lv_area_t bounds{};
    lv_obj_get_coords(title, &bounds);
    touch((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
    CHECK(lv_group_get_default() != menu_g);
    CHECK((label(panel, "[G]") != nullptr) == ui::skin::console());
    capture("title-menu");
    touch(24, 270);
    CHECK(lv_group_get_default() == menu_g && lv_group_get_focused(menu_g) == previous);

    touch(185, 41);
    capture("categories");
    touch_option("Phone");
    CHECK(lv_group_get_default() == menu_g && label(panel, "Messages") && !label(panel, "Map"));
    expect_focus("Phone");
    capture("category-phone");
    touch(185, 41);
    touch_option("Outdoor");
    CHECK(lv_group_get_default() == menu_g && label(panel, "Map") && !label(panel, "Messages"));
    expect_focus("Map");
    capture("category-outdoor");
    touch(185, 41);
    touch_option("System");
    CHECK(lv_group_get_default() == menu_g && label(panel, "Settings") && !label(panel, "Map"));
    expect_focus("Wireless");
    capture("category-system");
    touch(185, 41);
    touch_option("All");
    CHECK(lv_group_get_default() == menu_g && label(panel, "Map") && label(panel, "Messages"));
    expect_focus("Phone");
    CHECK(!full_refreshes && !active);
}

void navigation()
{
    expect_focus("Phone");
    auto* panel = shell::menu_panel();
    const auto plan = ui::skin::layout(ui::skin::Route::Dashboard);
    CHECK(label(panel, plan.native() ? "1 / 2" : "1 / 3") && !label(panel, "Team"));
    CHECK(label(panel, "Unicom") && label(panel, "09:41") && label(panel, "82%"));
    CHECK((label(panel, "> dial_") != nullptr) == !plan.native());
    CHECK(!label(panel, "$ modem"));
    if (!plan.native())
    {
        auto* phone = lv_group_get_focused(menu_g);
        auto* messages = lv_obj_get_parent(label(panel, "Messages"));
        if (plan.columns() == 1)
        {
            CHECK(lv_obj_get_width(phone) == 228);
            CHECK(lv_obj_get_height(phone) == 34);
            CHECK(lv_obj_get_y(messages) == lv_obj_get_y(phone) + 36);
        }
        else
        {
            CHECK(lv_obj_get_width(phone) == 111);
            CHECK(lv_obj_get_height(phone) == 68);
            CHECK(lv_obj_get_x(messages) == lv_obj_get_x(phone) + 116);
        }
        CHECK(!label(panel, "Tracks"));
    }
    capture("home");

    CHECK(shell::handle_key('H'));
    CHECK(label(panel, "Keyboard"));
    capture("help");
    CHECK(shell::handle_key('h'));
    CHECK(!label(panel, "Keyboard"));
    CHECK(shell::handle_key('D'));
    expect_focus("Messages");
    if (!plan.native())
        CHECK(label(panel, "$ dial") && label(panel, "> sms_") && !label(panel, "> dial_"));
    CHECK(shell::handle_key('s'));
    if (!plan.native())
    {
        if (plan.columns() == 1)
        {
            expect_focus("Contacts");
            CHECK(shell::handle_key('s'));
        }
        expect_focus("Mail");
        CHECK(shell::handle_key('d'));
    }
    expect_focus("Map");
    CHECK(shell::handle_key('S'));
    if (!plan.native())
    {
        if (plan.columns() == 1)
        {
            expect_focus("Mesh chat");
            CHECK(shell::handle_key('s'));
        }
        expect_focus("Tracks");
        CHECK(label(panel, "2 / 3") && label(panel, "$ modem"));
        CHECK(shell::handle_key('d'));
    }
    expect_focus("Wireless");
    CHECK(shell::handle_key('d'));
    expect_focus("Settings");
    CHECK(shell::handle_key('d'));
    expect_focus("Team");
    CHECK(label(panel, plan.native() ? "2 / 2" : "2 / 3") && !label(panel, "Phone"));
    capture("tools");
    CHECK(shell::handle_key('a'));
    expect_focus("Settings");
    CHECK(shell::handle_key('\b'));
    expect_focus("Phone");
    CHECK(shell::handle_key('a'));
    expect_focus("Add-ons");
    CHECK(shell::handle_key('d'));
    expect_focus("Phone");
    CHECK(shell::handle_key('W'));
    expect_focus(plan.columns() == 1 ? "Add-ons" : "USB disk");
    CHECK(shell::handle_key('s'));
    expect_focus("Phone");
    CHECK(!full_refreshes);

    network.airplane_mode = true;
    network.network_registered = false;
    shell::refresh_mobile_status();
    CHECK(label(panel, "Airplane"));
    capture("home-airplane");
    network.airplane_mode = false;
    network.network_registered = true;
    shell::refresh_mobile_status();
    CHECK(label(panel, "Unicom"));
}
} // namespace

const modem::Status& modem::status() { return network; }
void requestLvglFullRefresh() { ++full_refreshes; }
AppScreen* ui_get_active_app() { return active; }
bool ui_is_overlay_active() { return overlay; }
void ui_switch_to_app(AppScreen* app, lv_obj_t* parent)
{
    app->enter(parent);
    set_default_group(app_g);
}

void set_default_group(lv_group_t* group)
{
    lv_group_set_default(group);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
        lv_indev_set_group(input, group);
}

int main(int argc, char** argv)
{
    auto* display = init_display(argc, argv);
    auto* keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(keypad, display);
    static lv_indev_data_t sample{};
    lv_indev_set_read_cb(keypad, [](lv_indev_t*, lv_indev_data_t* out)
                         { *out = sample; });

    network.supported = network.enabled = network.modem_ready = true;
    network.sim_ready = network.network_registered = network.ims_registered = true;
    network.rssi = 21;
    std::snprintf(network.operator_name, sizeof(network.operator_name), "46001");
    AppScreen* apps[std::size(entries)];
    for (size_t i = 0; i < std::size(entries); ++i) apps[i] = &entries[i];
    auto catalog = ui::makeStaticAppCatalogState(apps);
    shell::init({ui::makeStaticAppCatalog(&catalog)});
    shell::set_time_text("09:41:35");
    shell::set_battery_text("Battery 82%");
    navigation();
    categories();
    auto category_key = [&](char key, const char* expected)
    {
        touch(185, 41);
        CHECK(lv_group_get_default() != menu_g);
        sample.key = key;
        sample.state = LV_INDEV_STATE_PRESSED;
        lv_indev_read(keypad);
        sample.state = LV_INDEV_STATE_RELEASED;
        lv_indev_read(keypad);
        CHECK(!active && lv_group_get_default() == menu_g && label(shell::menu_panel(), expected));
    };
    category_key('o', "Outdoor");
    category_key('y', "System");
    category_key('p', "Phone");
    category_key('a', "All");
    expect_focus("Phone");

    auto* previous = lv_group_get_focused(menu_g);
    touch(200, 300);
    CHECK(lv_group_get_default() != menu_g);
    capture("home-menu");
    touch(32, 85);
    CHECK(!active && lv_group_get_default() == menu_g);
    CHECK(lv_group_get_focused(menu_g) == previous);
    CHECK(shell::handle_key('$'));
    CHECK(lv_group_get_default() != menu_g);
    sample.key = LV_KEY_BACKSPACE;
    sample.state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(keypad);
    sample.state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(keypad);
    CHECK(!active && lv_group_get_default() == menu_g);
    CHECK(lv_group_get_focused(menu_g) == previous);

    overlay = true;
    CHECK(!shell::handle_key('p') && !active);
    overlay = false;
    CHECK(!shell::launch_app_by_stable_id("missing"));
    CHECK(shell::handle_key('d'));
    sample.key = LV_KEY_ENTER;
    sample.state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(keypad);
    sample.state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(keypad);
    expect_app("sms");
    expect_focus("Messages");
    CHECK(shell::handle_key('P'));
    expect_app("phone");
    CHECK(shell::handle_key('m'));
    expect_app("sms");
    CHECK(shell::launch_app_by_stable_id("cellular"));
    expect_app("cellular");
    CHECK(full_refreshes == 8);

    // The bottom controls must work without a keyboard, including Menu actions.
    const auto list = !ui::skin::layout(ui::skin::Route::Dashboard).native();
    touch(120, 300);
    expect_focus(list ? "Tracks" : "Team");
    CHECK(label(shell::menu_panel(), list ? "2 / 3" : "2 / 2"));
    if (list)
    {
        touch(120, 300);
        expect_focus("USB disk");
        CHECK(label(shell::menu_panel(), "3 / 3"));
        CHECK(label(shell::menu_panel(), "Add-ons") && !label(shell::menu_panel(), "Tracks"));
        touch(40, 300);
        expect_focus("Tracks");
    }
    touch(40, 300);
    expect_focus("Phone");
    CHECK(label(shell::menu_panel(), list ? "1 / 3" : "1 / 2"));
    touch(200, 300);
    touch_option("Key shortcuts");
    CHECK(label(shell::menu_panel(), "Keyboard"));
    touch(120, 180);
    CHECK(!label(shell::menu_panel(), "Keyboard"));
    touch(200, 300);
    CHECK(lv_group_get_default() != menu_g);
    touch_option("Wireless");
    expect_app("cellular");
    CHECK(full_refreshes == 10);

    // A tap on the second app must resolve to its catalog entry whether it
    // occupies the next row or the next column.
    auto* messages = label(shell::menu_panel(), "Messages");
    CHECK(messages);
    lv_area_t area{};
    lv_obj_get_coords(lv_obj_get_parent(messages), &area);
    touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
    expect_app("sms");
    expect_focus("Messages");
    CHECK(full_refreshes == 12);

    set_default_group(nullptr);
    lv_group_delete(menu_g);
    lv_group_delete(app_g);
    lv_indev_delete(keypad);
    lv_indev_delete(pointer);
    lv_display_delete(display);
    lv_deinit();
}
