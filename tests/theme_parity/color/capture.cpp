// Each invocation starts a fresh LVGL instance and reads a real signed theme.
#define TRAIL_MATE_REDACT_SNAPSHOTS 1
#include "native_runtime.cpp"
#include "ui/screens/chat/chat_compose_components.h"
#include "ui/screens/gnss/gnss_skyplot_page_runtime.h"
#include "ui/screens/gps/gps_page_runtime.h"
#include "ui/screens/node_info/node_info_page_components.h"
#include "ui/theme/design.h"
#include "ui/theme/selection.h"
#include "ui/widgets/busy_overlay.h"
#include "ui/widgets/progress_overlay_presenter.h"
#include "ui/widgets/system_notification.h"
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
void populate_chat(int);
void populate_contacts();
void configure_contacts();
int contact_index();
int contact_view();
void populate_team(int);
int team_route();
int team_focus();
uint32_t team_member_id();
void network_directory_fixture();
void network_reader_fixture();
int network_probe(int);
int chat_inbox_focus();
void inbox_test_data(int change);
void inbox_check(int count, unsigned peer);
void inbox_page_check(int mode, void (*key)(int));
lv_obj_t* inbox_pointer();
int chat_scroll_y();
void team_fixture(int);
void settings_fixture(int);
void extensions_fixture(int);
void chooser_activate();
void populate_extensions(int);
int extension_probe(bool restored = false);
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

#if !defined(ARDUINO_T_WATCH_S3)
#include "input_fixture.inc"

void system_fixture(int route);
void toast_fixture(const std::string& state);
void check_toast();

static void overlay_fixture(int route)
{
    if (route == 35)
    {
        ui::SystemNotification::init();
        ui::SystemNotification::show("Position saved");
        assert(ui::SystemNotification::isVisible());
        return;
    }
    // Exercise the same presentation path used by foreground operations
    // without starting an update, radio ping or storage task.
    static ui::widgets::ProgressOverlayPresenter presenter;
    if (route == 36) presenter.show_or_update("Trail map", "Reading tiles", 60);
    else if (route == 81) presenter.show_or_update("Ping", "Summit relay", -1, Route::Ping);
    else presenter.show_or_update("Loading", "Reading waypoints");
    assert(presenter.active() && ui::widgets::busy_overlay::visible());
}
#endif

#if defined(ARDUINO_T_LORA_PAGER)
#include "platform/ui/pack_repository_runtime.h"
namespace ui::runtime::packs
{
void set_preview_packages(const std::vector<PackageRecord>&);
}

static void settle();
static void chooser_input(int code);
static void write_png(const std::string& path, const uint16_t* frame);

static void pager_package_bar(const char* title, const char* action)
{
    auto* header = owner(lv_screen_active(), title);
    auto* back = owner(lv_screen_active(), action);
    assert(header && back && lv_obj_is_visible(header) && lv_obj_is_visible(back));
    lv_area_t bar{};
    lv_obj_get_coords(lv_obj_get_parent(back), &bar);
    std::printf("Pager %s bar=%d,%d..%d,%d\n", title, bar.x1, bar.y1, bar.x2, bar.y2);
    assert(bar.x1 == 0 && bar.x2 == 479 && bar.y2 == 221);
}

static void pager_language_directory(bool installed)
{
    namespace packs = ui::runtime::packs;
    std::vector<packs::PackageRecord> catalog;
    std::string error;
    assert(packs::fetch_catalog(catalog, error) && catalog.size() == 2);
    // Verify the selected group even when the first catalog entry is hidden.
    auto other = catalog.front();
    other.id = other.display_name = "Other group";
    catalog.insert(catalog.begin(), other);
    for (auto& item : catalog)
    {
        item.installed = item.id == other.id ? !installed : installed;
        if (item.installed)
        {
            item.installed_record.id = item.id;
            item.installed_record.version = item.version;
        }
    }
    packs::set_preview_packages(catalog);
    const char* group = installed ? "Installed" : "Uninstalled";
    click("Language packs");
    click(group);
    settle();
    click("Back");
    settle();
    assert(owner(lv_screen_active(), group) == lv_group_get_focused(input_group()));
    click(group);
    settle();
    pager_package_bar(group, "Back");
    assert(!owner(lv_screen_active(), "Other group"));
    auto* first = owner(lv_screen_active(), "Simplified Chinese");
    auto* second = owner(lv_screen_active(), "Japanese");
    assert(first && second && lv_group_get_focused(input_group()) == first);
    assert(lv_obj_is_visible(first) && lv_obj_is_visible(second));
    lv_area_t a{}, b{}, bar{};
    lv_obj_get_coords(first, &a);
    lv_obj_get_coords(second, &b);
    lv_obj_get_coords(lv_obj_get_parent(owner(lv_screen_active(), "Back")), &bar);
    assert(a.y1 >= 24 && a.y2 < b.y1 && b.y2 < bar.y1);
    assert(lv_obj_get_height(first) <= 32 && lv_obj_get_height(second) <= 32);
    assert(std::strstr(lv_label_get_text(lv_obj_get_child(second, 1)), "1.2.0"));
    click("Japanese");
    settle();
    pager_package_bar("Package Details", "Back to list");
    assert(owner(lv_screen_active(), installed ? "Uninstall" : "Install"));
    write_png("detail.png", pixels);
    const auto* hero = owner(lv_screen_active(), "Japanese  1.2.0");
    assert(hero && lv_obj_is_visible(hero));
    lv_area_t entry{}, moved{};
    lv_obj_get_coords(hero, &entry);
    for (const int key : {int('s'), int('w'), int(LV_KEY_DOWN), int(LV_KEY_UP)})
    {
        chooser_input(key);
        lv_obj_get_coords(hero, &moved);
        if (key == 's' || key == LV_KEY_DOWN) assert(moved.y1 < entry.y1);
        else assert(moved.y1 == entry.y1);
        pager_package_bar("Package Details", "Back to list");
    }
    if (installed) click("Back to list");
    else chooser_input(LV_KEY_ESC);
    settle();
    pager_package_bar(group, "Back");
    auto* restored = owner(lv_screen_active(), "Japanese");
    assert(restored && lv_group_get_focused(input_group()) == restored);
}

static void pager_preview_bounds(const char* release)
{
    auto* back = owner(lv_screen_active(), "Back");
    auto* sample = owner(lv_screen_active(), release);
    assert(back && sample && lv_obj_is_visible(back) && lv_obj_is_visible(sample));
    lv_area_t bar{}, row{};
    lv_obj_get_coords(lv_obj_get_parent(back), &bar);
    lv_obj_get_coords(sample, &row);
    std::printf("Pager preview %s bottom=%d bar=%d,%d..%d,%d\n", release, row.y2, bar.x1, bar.y1, bar.x2, bar.y2);
    assert(bar.x1 == 0 && bar.x2 == 479 && bar.y2 == 221);
    assert(row.y2 < bar.y1);
}

static void pager_theme_directory(bool offered)
{
    const char* group = offered ? "Uninstalled" : "Installed";
    const auto back_to = [](const char* label)
    {
        chooser_input(LV_KEY_ESC);
        auto* row = owner(lv_screen_active(), label);
        assert(row && row == lv_group_get_focused(input_group()));
    };
    click("Theme");
    click(group);
    settle();
    auto* term = owner(lv_screen_active(), "trailmate.term");
    assert(term && lv_obj_get_child_count(term) == 2);
    assert(bool(owner(lv_screen_active(), "author.mirror")) == !offered);
    const std::string version = lv_label_get_text(lv_obj_get_child(term, 1));
    assert(!version.empty() && !owner(lv_screen_active(), "Install") && !owner(lv_screen_active(), "Use theme"));
    click("trailmate.term");
    settle();
    const auto* view = ui::skin::preview();
    assert(view && view->valid && view->offered == offered && !view->confirming);
    assert(view->scope == (offered ? ui::skin::ThemeScope::Uninstalled : ui::skin::ThemeScope::Installed));
    assert(std::strstr(view->release, ("trailmate.term " + version.substr(0, version.find(' '))).c_str()));
    assert(owner(lv_screen_active(), offered ? "Install" : "Use theme"));
    assert(!owner(lv_screen_active(), "Menu") && !owner(lv_screen_active(), "Preview failed"));
    pager_preview_bounds("trailmate.term");
    write_png("preview.png", pixels);
    if (!offered)
    {
        const auto saved = *view;
        const bool scheduled = ui::skin::next_alternate();
        click("Layout B");
        settle();
        assert(owner(lv_screen_active(), "Layout A") && !owner(lv_screen_active(), "Preview failed"));
        assert(!std::strcmp(saved.next, view->next) && scheduled == ui::skin::next_alternate());
        pager_preview_bounds("trailmate.term");
        write_png("alternate.png", pixels);
        click("Layout A");
        settle();
        const auto browse = [&](int key, const char* release)
        {
            chooser_input(key);
            const auto* current = ui::skin::preview();
            assert(current && current->valid && !current->confirming && std::strstr(current->release, release));
            assert(!std::strcmp(saved.active, current->active) && !std::strcmp(saved.next, current->next));
            assert(!owner(lv_screen_active(), "Preview failed") && scheduled == ui::skin::next_alternate());
            pager_preview_bounds(release);
        };
        browse('d', "author.mirror");
        write_png("next.png", pixels);
        browse('a', "trailmate.term");
        browse(LV_KEY_LEFT, "author.mirror");
        browse(LV_KEY_RIGHT, "trailmate.term");
    }
    back_to("trailmate.term");
    back_to(group);
    back_to("Theme");
    click("Theme");
    click(group);
}
#endif

static void subpage(int route, std::string state)
{
#if !defined(ARDUINO_T_WATCH_S3)
    if (route == 31 || route == 33 || route == 37 || route == 38) return system_fixture(route);
    if (route == 35 || route == 36 || route == 81 || route == 82) return overlay_fixture(route);
    if (route == 39 || route == 40)
    {
        input_fixture(route);
        return;
    }
    if (route == 80) return toast_fixture(state);
#endif
    if (route == 8)
    {
        assert(owner(lv_screen_active(), "Language packs"));
        assert(!owner(lv_screen_active(), "Installed") && !owner(lv_screen_active(), "Uninstalled"));
        if (state == "sections") return;
#if defined(ARDUINO_T_LORA_PAGER)
        if (state == "pack-installed" || state == "pack-uninstalled")
            return pager_language_directory(state == "pack-installed");
        if (state == "theme-installed" || state == "theme-uninstalled")
            return pager_theme_directory(state == "theme-uninstalled");
#endif
        click("Language packs");
        assert(owner(lv_screen_active(), "Installed") && owner(lv_screen_active(), "Uninstalled"));
        if (state != "languages") click(state == "installed" ? "Installed" : "Uninstalled");
        return;
    }
    if (route == 41 || (route >= 58 && route <= 63) || route == 79)
        settings_fixture(route);
    else if (route == 9 || route == 10 || route == 67 || route == 68)
    {
        if (route != 9 && route != 68) schedule_preview();
        extensions_fixture(route);
        if (route == 10 && ui::skin::layout(Route::ThemeActivate).interaction()) chooser_activate();
        else if (route == 10) click("Menu");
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

#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
static void settle()
{
    for (int i = 0; i < 12; ++i) native_tick(32);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
}

#include "agenda_fixture.h"
#include "candidate_steps.inc"
#include "catalog_steps.inc"
#include "chooser_fixture.h"
#include "geocaching_fixture.h"
#include "ime_steps.inc"
#include "music_fixture.h"
#include "node_info_fixture.h"
#include "people_steps.inc"
#include "radio_fixture.h"
#include "settings_steps.inc"
#include "tracker_fixture.h"
void populate_route_detail();
void settings_choices_fixture(int route);
void field_fixture(int route);
lv_obj_t* usb_input_control(int);
void usb_input_update(int);
void probe_input_fixture(int);
int probe_input_state(int);
lv_obj_t* probe_input_target(int);
void probe_input_update();
int route_detail_state();
int gps_status_state();
void gps_status_fix(bool valid);
lv_point_t route_switch_position(int);
lv_point_t gps_instrument_position(int);

// Drive actual LVGL devices on the production pages. Never change focus
// or scroll offsets here. Record a frame and the active control after each step.
static void page_input(int route, int mode, const std::string& out, bool wheel)
{
    assert(mode > 0 && mode < 4);
    assert(ui::skin::layout(Route(route)).interaction() == mode);
    const int original = native_page_value();
    if (route == 3 || route == 4) populate_chat(route);
    if (route == 42 || route == 43)
    {
        populate_contacts();
        if (route == 43)
        {
            native_keyboard_input('i', 1);
            native_tick(48);
            native_keyboard_input('i', 0);
        }
    }
    if (route == 44 || route == 45 || route == 83) populate_team(route);
    if (route == 53)
    {
        network_directory_fixture();
        click("Menu");
    }
    if (route == 54) network_reader_fixture();
    if (route == 8 || route == 9) populate_extensions(route);
    if (route == 10 || route == 67 || route == 68) chooser_fixture(route);
    if (route == 55 || route == 56) probe_input_fixture(route);
    if (route == 58 || route == 60) settings_choices_fixture(route);
    if (route == 41 || route == 59 || route == 61) field_fixture(route);
    lv_obj_t* draft = nullptr;
    if (route == 5 || route == 46) draft = input_fixture(route);
    if (route == 39 || route == 40)
    {
        draft = input_fixture(route);
        if (route == 39)
        {
            lv_textarea_set_cursor_pos(draft, 5);
            click("EN");
        }
    }
    if (route == 48)
    {
        populate_route_detail();
        native_keyboard_input('v', 1);
        native_tick(48);
        native_keyboard_input('v', 0);
    }
    if (route == 49) subpage(49, "position");
    if (route == 75) node_info_fixture();
    if (route == 76) agenda_fixture();
    if (route == 78) geocaching_fixture();
    if (route == 7 && wheel)
    {
        native_keyboard_input('m', 1);
        native_tick(48);
        native_keyboard_input('m', 0);
    }
    settle();
    auto* first = lv_group_get_focused(input_group());
    const auto y_start = route == 4 ? chat_scroll_y() : 0;
    const auto image = []()
    {
        const auto count = lv_display_get_horizontal_resolution(display) * lv_display_get_vertical_resolution(display);
        return std::vector<uint16_t>(pixels, pixels + count);
    };
    const auto start = image();
    const auto save = [&](const char* name)
    {
        assert(!ui::skin::rescue() && ui::skin::design());
        if (route == 8 && mode == 1 && extension_probe() >= 0) catalog_visible_rows(mode);
        auto* group = input_group();
        auto* obj = group ? lv_group_get_focused(group) : nullptr;
        lv_area_t area{};
        if (obj) lv_obj_get_coords(obj, &area);
        std::printf("step=%s page=%d focus=%d,%d,%d,%d %s\n", name, native_page_value(),
                    area.x1, area.y1, area.x2, area.y2, native_snapshot());
        write_png(out + "/" + std::to_string(route) + "-" + name + ".png", pixels);
    };
    const auto key = [&](int code, const char* name)
    {
        native_keyboard_input(code, 1);
        native_tick(48);
        native_keyboard_input(code, 0);
        settle();
        save(name);
    };
    const auto touch = [&](int x, int y, const char* name)
    {
        native_pointer(x, y, 1);
        native_tick(60);
        native_pointer(x, y, 0);
        settle();
        save(name);
    };
#include "agenda_steps.inc"
#include "calculator_steps.inc"
#include "chooser_steps.inc"
#include "field_steps.inc"
#include "geocaching_steps.inc"
#include "music_steps.inc"
#include "node_info_steps.inc"
#include "probe_steps.inc"
#include "radio_steps.inc"
#include "tracker_steps.inc"
#include "usb_steps.inc"
#include "wifi_steps.inc"
    if (wheel)
    {
        const auto wheel_page = native_page_value();
        const bool contact = route == 42 || route == 43;
        const int selected = contact ? contact_index() : -1;
        assert(first);
        save("entry");
        native_encoder_input(1, 0);
        settle();
        save("wheel");
        assert(image() != start);
        if (route == 42) assert(contact_view() == 0 && contact_index() == selected + 1);
        if (route == 43 && mode == 1) assert(contact_view() == 1 && contact_index() == selected + 1);
        if (route == 43 && mode != 1) assert(contact_view() == 2 && contact_index() == selected);
        native_encoder_input(-1, 0);
        settle();
        save("restore");
        assert(lv_group_get_focused(input_group()) == first);
        if (route == 4)
        {
            assert(!native_input_editing() && chat_scroll_y() == y_start);
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
            save("read");
            assert(native_input_editing() && chat_scroll_y() == y_start);
            native_encoder_input(-1, 0);
            settle();
            save("older");
            const int older = chat_scroll_y();
            assert(older >= 0 && older < y_start);
            native_encoder_input(1, 0);
            settle();
            save("newer");
            assert(chat_scroll_y() > older);
        }
        if (contact)
        {
            assert(contact_index() == selected && native_input_editing());
            native_encoder_input(0, 1);
            native_tick(48);
            native_encoder_input(0, 0);
            settle();
            save("press");
            assert(contact_view() == (route == 42 ? 4 : 3));
            key(LV_KEY_ESC, "escape");
            save("cancelled");
            assert(lv_group_get_focused(input_group()) == first);
            assert(contact_index() == selected && native_input_editing());
            if (route == 42)
            {
                assert(contact_view() == 0);
                key('i', "info");
            }
            assert(contact_view() == 1);
            key(LV_KEY_ESC, "directory");
            assert(contact_view() == 0 && contact_index() == selected);
        }
        assert(native_page_value() == wheel_page);
        return;
    }
    save("start");
    if (route == 7) return settings_filter_steps(mode, key, touch);
    if (route == 5 || route == 46)
    {
        auto* bar = draft_editor->getActionBar();
        const auto focus = []
        { return lv_group_get_focused(input_group()); };
        assert(first == draft && lv_obj_is_visible(bar) == (mode == 3));
        auto text = draft_editor->getText();
        key(LV_KEY_LEFT, "cursor");
        const auto pos = lv_textarea_get_cursor_pos(draft);
        assert(pos == text.size() - 1);
        text.insert(pos, "1");
        key('1', "type");
        assert(draft_editor->getText() == text && lv_textarea_get_cursor_pos(draft) == pos + 1);
        key(ui::input::kControlEnter, "move");
        auto* control = focus();
        assert(control && control != draft && lv_obj_is_visible(bar));
        assert(lv_obj_is_visible(draft) == (mode != 2));
        assert(draft_sent == 0 && draft_other == 0);
        if (route == 46)
        {
            auto* position = owner(bar, "Position");
            assert(position && lv_obj_is_visible(position));
            auto* label = lv_obj_get_child(position, 0);
            lv_point_t size{};
            lv_text_get_size(&size, lv_label_get_text(label), lv_obj_get_style_text_font(label, LV_PART_MAIN),
                             lv_obj_get_style_text_letter_space(label, LV_PART_MAIN), 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            assert(size.x <= lv_obj_get_content_width(label));
        }
        if (mode == 2)
        {
            auto* panel = static_cast<lv_obj_t*>(lv_obj_get_user_data(control));
            assert(panel && lv_obj_is_visible(panel));
            key(LV_KEY_DOWN, "read");
            assert(lv_obj_get_scroll_y(panel) > 0 || !lv_obj_get_scroll_bottom(panel));
        }
        key(LV_KEY_ESC, "resume");
        assert(focus() == draft && draft_editor->getText() == text);
        assert(lv_textarea_get_cursor_pos(draft) == pos + 1 && !draft_sent && !draft_other);
        lv_area_t box{};
        lv_obj_get_coords(control, &box);
        touch((box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2, "tap");
        if (mode == 3) key(ui::input::kControlEnter, "rail");
        assert(focus() == control && lv_obj_is_visible(bar));
        auto* send = owner(bar, "Send");
        assert(send && lv_obj_is_visible(send));
        if (mode == 3)
        {
            key('2', "aux");
            assert(focus() == (route == 46 ? owner(bar, "Position") : control));
            key('1', "select");
        }
        else
        {
            key(LV_KEY_RIGHT, "select");
            if (focus() != send && route == 46) key(LV_KEY_RIGHT, "select");
            if (focus() != send) key(LV_KEY_RIGHT, "select");
        }
        assert(focus() == send && !draft_sent && !draft_other);
        key(LV_KEY_ENTER, "send");
        assert(draft_sent == 1 && !draft_other && draft_editor->getText() == text);
        return;
    }
    if (route == 40)
    {
        candidate_steps(mode, draft, key, touch);
        return;
    }
    if (route == 39) return ime_steps(mode, draft, key, touch);
    if (route == 48)
    {
        assert(route_detail_state() == 1);
        key(mode == 1 ? 'p' : mode == 2 ? LV_KEY_RIGHT
                                        : '2',
            "move");
        assert(route_detail_state() == (mode == 1 ? 3 : 2));
        key(mode == 1 ? LV_KEY_ESC : mode == 2 ? LV_KEY_LEFT
                                               : '1',
            "previous");
        assert(route_detail_state() == 1);
        key(LV_KEY_ESC, "close");
        assert(route_detail_state() == 0 && native_page_value() == original);
        auto point = route_switch_position(2);
        touch(point.x, point.y, "photo");
        assert(route_detail_state() == 2);
        point = route_switch_position(1);
        touch(point.x, point.y, "elevation");
        assert(route_detail_state() == (mode == 1 ? 3 : 1));
        key(LV_KEY_ESC, "undo");
        assert(route_detail_state() == (mode == 1 ? 2 : 0));
        return;
    }
    if (route == 49)
    {
        assert(gps_status_state() == 1);
        key(LV_KEY_DOWN, "move");
        assert(gps_status_state() == 2);
        key(LV_KEY_UP, "previous");
        assert(gps_status_state() == 1);
        key(mode == 1 ? LV_KEY_ENTER : mode == 2 ? LV_KEY_RIGHT
                                                 : '3',
            "detail");
        const int active = gps_status_state();
        assert(active == (mode == 1 ? 0 : mode));
        gps_status_fix(false);
        settle();
        save("lost");
        assert(gps_status_state() == active);
        gps_status_fix(true);
        settle();
        save("recovered");
        assert(gps_status_state() == active);
        const auto point = gps_instrument_position(mode == 3 ? 1 : 2);
        touch(point.x, point.y, "instrument");
        assert(gps_status_state() == (mode == 1 ? 2 : 1));
        return;
    }
    if (route == 8)
    {
        assert(extension_probe() == 0);
        key(LV_KEY_DOWN, "move");
        const int row = extension_probe();
        assert(row == (mode == 2 ? 2 : 1));
        key(LV_KEY_RIGHT, "jump");
        assert(mode == 2 ? extension_probe() == row + 1 : extension_probe() > row + 1);
        const auto selected = extension_probe();
        key(LV_KEY_ENTER, "detail");
        assert(extension_probe() == -2);
        key(LV_KEY_ESC, "return");
        assert(extension_probe(true) == selected);
        key(LV_KEY_LEFT, "previous");
        assert(extension_probe() == row);
        catalog_steps(route, mode, key, touch);
        return;
    }
    if (route == 9)
    {
        assert(extension_probe() == -2);
        key(mode == 1 ? LV_KEY_DOWN : LV_KEY_RIGHT, "move");
        assert(extension_probe() == -2 && image() != start);
        key(mode == 1 ? LV_KEY_UP : LV_KEY_LEFT, "previous");
        assert(extension_probe() == -2);
        key(mode == 1 ? LV_KEY_RIGHT : LV_KEY_DOWN, "select");
        assert(extension_probe() == -3);
        key(LV_KEY_ESC, "return");
        assert(extension_probe(true) == 0);
        return;
    }
    if (route == 42 || route == 43)
    {
        assert(contact_view() == (route == 43) && contact_index() == 0);
        if (route == 42)
        {
            key(LV_KEY_DOWN, "move");
            assert(contact_index() == (mode == 2 ? 2 : 1));
            key(LV_KEY_RIGHT, "jump");
            assert(contact_index() == (mode == 1 ? 4 : mode == 2 ? 3
                                                                 : 7));
            key('i', "detail");
        }
        const int chosen = contact_index();
        assert(contact_view() == 1);
        key(LV_KEY_DOWN, route == 43 ? "move" : "browse");
        assert(mode == 1 ? contact_index() == chosen + 1 : contact_view() == 2);
        key(LV_KEY_UP, "previous");
        assert(contact_view() == 1 && contact_index() == chosen);
        key(LV_KEY_ENTER, "map");
        assert(contact_view() == 3);
        key(LV_KEY_ESC, "return");
        assert(contact_view() == 1);
        key(LV_KEY_ESC, "list");
        assert(contact_view() == 0 && contact_index() == chosen);
        key(LV_KEY_ENTER, "actions");
        assert(contact_view() == 4);
        key(LV_KEY_ESC, "cancel");
        assert(contact_view() == 0 && contact_index() == chosen);
        if (route == 42) people_steps(route, mode, key, touch, save);
        return;
    }
    if (route == 44 || route == 45 || route == 83)
    {
        assert(team_route() == route);
        if (route == 44)
        {
            key(LV_KEY_RIGHT, "move");
            key('2', "select");
            assert(team_focus() == 1);
            key(LV_KEY_ENTER, "members");
        }
        if (route != 45)
        {
            assert(team_route() == 83 && team_member_id() == 0x308A41C0u);
            key(LV_KEY_DOWN, route == 83 ? "move" : "down");
            assert(team_focus() == (mode == 2 ? 2 : 1));
            key(LV_KEY_RIGHT, "jump");
            const auto chosen = team_member_id();
            assert(chosen > 0x308A41C0u);
            key(LV_KEY_ENTER, "detail");
            assert(team_route() == 45 && team_member_id() == chosen);
        }
        else key(LV_KEY_RIGHT, "move");
        const auto chosen = team_member_id();
        key('1', "command");
        assert(team_focus() == 0);
        key(LV_KEY_ENTER, "confirm");
        assert(team_route() == 47);
        key(LV_KEY_ESC, "cancel");
        assert(team_route() == 45 && team_member_id() == chosen);
        key(LV_KEY_ESC, "return");
        assert(team_route() == 83 && team_member_id() == chosen);
        if (route == 83) people_steps(route, mode, key, touch, save);
        return;
    }
    if (route == 53)
    {
        assert(network_probe(9) && network_probe(0) == 0);
        key(LV_KEY_DOWN, "move");
        const int row = network_probe(0);
        assert(row == (mode == 2 ? 2 : 1));
        key(LV_KEY_RIGHT, "jump");
        assert(mode == 3 ? network_probe(0) > row + 1 : network_probe(0) == row + 1);
        key(LV_KEY_LEFT, "previous");
        assert(network_probe(0) == row);
        catalog_steps(route, mode, key, touch);
        key(LV_KEY_ESC, "return");
        assert(!network_probe(9));
        return;
    }
    if (route == 54)
    {
        const int tools = network_probe(5), history = network_probe(6);
        assert(network_probe(10) > 0 && network_probe(3) == 0);
        key(LV_KEY_DOWN, "move");
        const int distance = network_probe(3);
        std::printf("reader offset=%d height=%d\n", distance, network_probe(4));
        const int height = network_probe(4);
        assert(distance > 0 && distance <= height);
        assert(mode == 1   ? (distance > height / 4 && distance < height / 2)
               : mode == 2 ? distance == height
                           : distance <= height / 4);
        key(LV_KEY_UP, "previous");
        assert(network_probe(3) == 0);
        key('t', "tools");
        assert(network_probe(5) != tools && network_probe(6) == history);
        key('t', "return");
        assert(network_probe(5) == tools && network_probe(6) == history);
        key(LV_KEY_ENTER, "lock");
        assert(network_probe(8));
        key(LV_KEY_ESC, "unlock");
        assert(!network_probe(8) && network_probe(6) == history);
        return;
    }
    if (route == 50)
    {
        key(LV_KEY_RIGHT, "move");
        const auto chosen = image();
        assert(chosen != start);
        key(LV_KEY_ENTER, "detail");
        assert(image() != chosen);
        key(LV_KEY_ESC, "return");
        assert(native_page_value() == original && chosen == image());
        touch(mode == 1 ? 57 : mode == 2 ? lv_display_get_horizontal_resolution(display) / 2
                                         : 55,
              mode == 1 ? 88 : mode == 2 ? 56
                                         : 87,
              "touch");
        assert(image() != chosen);
        // The same satellite can move between rows on successive receiver
        // refreshes. Losing the snapshot must also discard the detail cursor.
        SatInfo sample[3]{};
        for (int i = 0; i < 3; ++i)
        {
            sample[i].id = 11 + i;
            sample[i].snr = i == 1 ? -1 : 30;
            sample[i].elevation = 20.0f + i * 20;
            sample[i].azimuth = i * 90.0f;
        }
        const auto refresh = [&](const SatInfo* data, int count)
        {
            ui_gnss_skyplot_set_sats(data, count);
            lv_refr_now(display);
            return image();
        };
        const auto empty = refresh(nullptr, 0);
        const auto reference = refresh(sample, 3);
        assert(empty != reference);
        std::swap(sample[0], sample[2]);
        const auto reordered = refresh(sample, 3);
        assert(reordered != reference);
        refresh(nullptr, 0);
        assert(refresh(sample, 3) != reordered);
        key(LV_KEY_ESC, "exit");
        assert(native_page_value() != original);
        return;
    }
    if (route == 2)
    {
        key('u', "open");
        auto* tool = lv_group_get_focused(input_group());
        assert(tool && first != tool && image() != start);
        key(mode == 3 ? LV_KEY_DOWN : LV_KEY_RIGHT, "move");
        auto* next = lv_group_get_focused(input_group());
        assert(next && tool != next);
        if (mode == 3) assert(lv_obj_get_y(next) > lv_obj_get_y(tool));
        else assert(lv_obj_get_x(next) > lv_obj_get_x(tool));
        key(LV_KEY_ESC, "return");
        key('m', "menu");
        key(LV_KEY_ESC, "back");
    }
    else if (route == 3 || route == 6)
    {
#if defined(ARDUINO_T_LORA_PAGER)
        if (route == 3)
        {
            // Pager puts the physical Back stop before Menu.
            assert(first && chat_inbox_focus() < 0);
            native_keyboard_input(LV_KEY_DOWN, 1);
            native_tick(48);
            native_keyboard_input(LV_KEY_DOWN, 0);
            settle();
            assert(chat_inbox_focus() < 0 && lv_group_get_focused(input_group()) != first);
        }
#endif
        key(LV_KEY_DOWN, "move");
        if (route == 3) assert(chat_inbox_focus() == 0);
        key(LV_KEY_DOWN, "next");
        auto* current = lv_group_get_focused(input_group());
        assert(current && first != current);
        if (route == 3) assert(chat_inbox_focus() == (mode == 2 ? 2 : 1));
        const bool preview = route == 3 && mode == 1;
        key(preview ? LV_KEY_LEFT : LV_KEY_RIGHT, "jump");
        if (route == 3)
        {
            const int index = chat_inbox_focus();
            if (mode == 1) assert(index == 1);
            if (mode == 2) assert(index == 3);
            if (mode == 3) assert(index > 3);
        }
        else assert(lv_group_get_focused(input_group()) != current);
        key(preview ? LV_KEY_RIGHT : LV_KEY_LEFT, "return");
        if (route == 3) assert(chat_inbox_focus() == (mode == 2 ? 2 : 1));
        key(LV_KEY_DOWN, "advance");
        if (route == 6) settings_option_steps(mode, key, touch);
        if (route == 3) assert(chat_inbox_focus() == (mode == 2 ? 4 : 2));
        if (route == 3)
        {
            // Review the unread queue, switch to read threads, or find the
            // largest backlog. Verify identities, not only row ordinals.
            key(mode == 1 ? 'n' : mode == 2 ? '3'
                                            : '2',
                "task");
            inbox_check(mode == 2 ? 5 : 9, mode == 1 ? 6 : mode == 2 ? 1
                                                                     : 2);
            auto* tools = inbox_pointer();
            assert(tools && lv_obj_is_visible(tools));
            lv_area_t bounds{};
            lv_obj_get_content_coords(tools, &bounds);
            touch(mode == 3 ? bounds.x2 - lv_area_get_width(&bounds) / 8 : (bounds.x1 + bounds.x2) / 2,
                  (bounds.y1 + bounds.y2) / 2, "tap");
            inbox_check(mode == 2 ? 4 : 9, mode == 3 ? 6 : 0);
            key(mode == 1 ? 'n' : '1', "again");
            inbox_check(9, mode == 1 ? 2 : 0);
            inbox_test_data(1);
            settle();
            save("refresh");
            inbox_check(9, mode == 1 ? 2 : 0);
            key(mode == 1 ? 'n' : '2', "arrival");
            inbox_check(mode == 2 ? 5 : 9, mode == 1 ? 4 : mode == 2 ? 0
                                                                     : 5);
            inbox_test_data(2);
            settle();
            save("cleared");
            assert(lv_obj_is_visible(tools) == (mode == 2));
            if (mode == 2)
                assert(lv_buttonmatrix_has_button_ctrl(tools, 0, LV_BUTTONMATRIX_CTRL_CHECKED));
            key(mode == 1 ? 'n' : '2', "empty");
            inbox_check(9, mode == 1 ? 4 : mode == 2 ? 0
                                                     : 5);
            key('m', "menu");
            auto* option = lv_group_get_focused(input_group());
            assert(option && chat_inbox_focus() < 0);
            const unsigned buttons = mode == 1 ? 1U : 3U;
            for (unsigned i = 0; i < buttons; ++i)
                assert(lv_buttonmatrix_has_button_ctrl(tools, i, LV_BUTTONMATRIX_CTRL_HIDDEN));
            inbox_test_data(1);
            settle();
            save("background");
            assert(lv_group_get_focused(input_group()) == option);
            for (unsigned i = 0; i < buttons; ++i)
                assert(lv_buttonmatrix_has_button_ctrl(tools, i, LV_BUTTONMATRIX_CTRL_HIDDEN));
            key(LV_KEY_ESC, "close");
            for (unsigned i = 0; i < buttons; ++i)
                assert(!lv_buttonmatrix_has_button_ctrl(tools, i, LV_BUTTONMATRIX_CTRL_HIDDEN));
            inbox_check(9, mode == 1 ? 4 : mode == 2 ? 0
                                                     : 5);
            inbox_page_check(mode, [](int code)
                             {
                                 native_keyboard_input(code, 1);
                                 native_tick(48);
                                 native_keyboard_input(code, 0);
                                 settle(); });
        }
    }
    else if (route == 4)
    {
#if defined(ARDUINO_T_LORA_PAGER)
        // The Pager opens in focus traversal. Enter reading mode first.
        assert(!native_input_editing());
        key(LV_KEY_ENTER, "read");
        assert(native_input_editing() && chat_scroll_y() == y_start);
#endif
        key(LV_KEY_UP, "move");
        const auto y_move = chat_scroll_y();
        std::printf("scroll initial=%d moved=%d\n", y_start, y_move);
        assert(y_move >= 0 && y_move < y_start);
        key(LV_KEY_UP, "next");
        assert(chat_scroll_y() < y_move);
        key(LV_KEY_UP, "long");
        const auto y_long = chat_scroll_y();
        key(LV_KEY_DOWN, "return");
        assert(chat_scroll_y() > y_long);
    }
    else assert(false);
    assert(native_page_value() == original);
}

#endif

#if defined(ARDUINO_T_DECK)
// Only input devices may change launcher focus, pages or scroll position here.
static void launcher_input(const std::string& mode, const std::string& out)
{
    settle();
    assert(menu_g && native_page_value() == 10 && seen[unsigned(Route::Dashboard)]);
    const auto plan = ui::skin::layout(Route::Dashboard);
    assert((plan.rail() && mode == "rail") || (plan.list() && mode == "list") || (plan.pages() && mode == "pages"));
    const int count = lv_group_get_obj_count(menu_g);
    assert(count == 15);
    const int span = plan.rows() * plan.columns();
    assert(span > 1 && span < count); // The fixtures all require scrolling.
    const int stride = plan.list() ? plan.rows() : plan.columns();
    const int next = plan.list() ? LV_KEY_DOWN : LV_KEY_RIGHT;
    const int prev = plan.list() ? LV_KEY_UP : LV_KEY_LEFT;
    const int jump = plan.list() ? LV_KEY_RIGHT : LV_KEY_DOWN;
    const int back = plan.list() ? LV_KEY_LEFT : LV_KEY_UP;
    const auto item = [](int index)
    { return lv_group_get_obj_by_index(menu_g, index); };
    auto* grid = lv_obj_get_parent(item(0));
    lv_area_t viewport;
    lv_obj_get_coords(grid, &viewport);
    const auto visible = [&](int i)
    {
        auto* button = item(i);
        lv_area_t area;
        lv_obj_get_coords(button, &area);
        return lv_obj_is_visible(button) && area.x1 >= viewport.x1 && area.x2 <= viewport.x2 &&
               area.y1 >= viewport.y1 && area.y2 <= viewport.y2;
    };
    const auto focus = [&]()
    {
        for (int i = 0; i < count; ++i)
            if (item(i) == lv_group_get_focused(menu_g)) return i;
        return -1;
    };
    const auto check = [&](int index)
    {
        std::printf("focus=%d expected=%d scroll=%d,%d page=%d\n", focus(), index,
                    lv_obj_get_scroll_x(grid), lv_obj_get_scroll_y(grid), native_page_value());
        assert(native_page_value() == 10 && input_group() == menu_g);
        assert(focus() == index && visible(index) && lv_obj_has_state(item(index), LV_STATE_FOCUSED));
        assert(!ui::skin::rescue() && ui::skin::design());
        if (plan.pages())
        {
            const int first = index / span * span;
            for (int i = first; i < first + span && i < count; ++i) assert(visible(i));
        }
    };
    const auto save = [&](const char* name)
    {
        std::printf("%s %s\n", name, native_snapshot());
        write_png(out + "/" + name + ".png", pixels);
    };
    const auto key = [](int code)
    {
        // The host keypad runs Pager's prepare_group() before dispatch.
        // A second automatic scroll there must never skip the requested page.
        native_keyboard_input(code, 1);
        native_tick(48);
        native_keyboard_input(code, 0);
        settle();
    };
    check(0);
    for (int i = 0; i < span; ++i) assert(visible(i));
    assert(!visible(span));
    save("01-start");
    key(next);
    check(1);
    save("02-next");
    key(LV_KEY_ENTER);
    assert(native_page_value() == 1); // Sky Plot
    key(LV_KEY_ESC);
    check(1);
    key(prev);
    check(0);
    const int jumps = plan.pages() ? plan.rows() : 1;
    for (int row = 1; row <= jumps; ++row)
    {
        key(jump);
        check(row * stride);
        if (plan.pages()) assert((lv_obj_get_scroll_y(grid) > 0) == (row == jumps));
    }
    if (plan.list())
    {
        assert(lv_obj_get_scroll_y(grid) == lv_obj_get_y(item(stride)));
        assert(!visible(stride - 1) && visible(2 * stride - 1));
    }
    save("03-jump");
    for (int row = jumps - 1; row >= 0; --row)
    {
        key(back);
        check(row * stride);
    }
    assert(lv_obj_get_scroll_x(grid) == 0 && lv_obj_get_scroll_y(grid) == 0);
    for (int i = 1; i < count; ++i)
    {
        key(next);
        check(i);
    }
    save("04-last");
    key(next);
    check(0);
    if (plan.pages())
    {
        // Each column wraps independently. A short final row leaves the
        // rightmost column's last control on the preceding row.
        for (int col = 0; col < stride; ++col)
        {
            if (col) key(LV_KEY_RIGHT);
            check(col);
            key(LV_KEY_UP);
            const int last = col + (count - col - 1) / stride * stride;
            check(last);
            key(LV_KEY_DOWN);
            check(col);
            for (int index = col + stride; index <= last; index += stride)
            {
                key(LV_KEY_DOWN);
                check(index);
            }
            key(LV_KEY_DOWN);
            check(col);
        }
        for (int col = stride - 2; col >= 0; --col)
        {
            key(LV_KEY_LEFT);
            check(col);
        }
    }
    else
    {
        key(next);
        check(1);
        key(back);
        check(0); // A short jump stops at the edge before wrapping.
        key(prev);
        if (ui::menu::dashboard::isFeedOpen())
        {
            key(LV_KEY_ESC);
            check(0);
            key(back);
        }
        check(count - 1);
        key(prev);
        check(count - 2);
        key(jump);
        check(count - 1);
        key(jump);
        check(0);
    }

    lv_area_t area;
    lv_obj_get_coords(item(1), &area);
    const int x = (area.x1 + area.x2) / 2;
    const int y = (area.y1 + area.y2) / 2;
    native_pointer(x, y, 1);
    native_tick(60);
    assert(lv_obj_has_state(item(1), LV_STATE_PRESSED));
    lv_refr_now(display);
    save("05-pressed");
    native_pointer(x, y, 0);
    settle();
    assert(native_page_value() == 1); // Tapping Sky Plot while Map held keyboard focus
    save("06-open");
    key(LV_KEY_ESC);
    check(1);
    save("07-back");
    key(prev);
    check(0);

    // A continuous drag starts and ends inside the menu, clear of both bars.
    const int length = plan.rail() ? lv_area_get_width(&viewport) : lv_area_get_height(&viewport);
    const auto swipe = [&]()
    {
        for (int i = 0; i <= 12; ++i)
        {
            const int position = length * (15 - i) / 18;
            native_pointer(plan.rail() ? viewport.x1 + position : x, plan.rail() ? y : viewport.y1 + position, 1);
            native_tick(24);
        }
        native_pointer(plan.rail() ? viewport.x1 + length / 6 : x, plan.rail() ? y : viewport.y1 + length / 6, 0);
        for (int i = 0; i < 4; ++i) settle();
        assert(focus() >= 0);
        check(focus());
    };
    swipe();
    save("08-swipe");
    assert(focus() > 0);
    assert((plan.rail() ? lv_obj_get_scroll_x(grid) : lv_obj_get_scroll_y(grid)) > 0);
    assert((plan.rail() ? lv_obj_get_scroll_y(grid) : lv_obj_get_scroll_x(grid)) == 0);
    if (plan.pages()) assert(focus() == span);
    for (int i = 0; i < count && !visible(count - 1); ++i) swipe();
    save("09-swipe-last");
    assert(visible(count - 1));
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
    const auto back_to = [](const char* focus)
    {
        lv_group_send_data(input_group(), LV_KEY_ESC);
        settle();
        auto* button = owner(lv_screen_active(), focus);
        assert(button && button == lv_group_get_focused(input_group()));
    };
    if (phase == "install")
    {
        tap("Language packs");
        tap("Uninstalled");
        back_to("Uninstalled");
        back_to("Language packs");
    }
    if (phase == "install") save("01-extensions");
    tap("Theme");
    assert(!owner(lv_screen_active(), "Language packs"));
    if (phase == "install") save("02-theme-groups");
    tap(phase == "install" ? "Uninstalled" : "Installed");
    const auto* view = ui::skin::preview();
    assert(view && view->valid && !view->multiple && view->selected == active);
    assert(view->scope == (phase == "install" ? ui::skin::ThemeScope::Uninstalled : ui::skin::ThemeScope::Installed));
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
        assert(view->scope == ui::skin::ThemeScope::Installed);
        save("06-installed");
        tap("Back");
        assert(owner(lv_screen_active(), "Installed") == lv_group_get_focused(input_group()));
        back_to("Theme");
        tap("Theme");
        tap("Installed");
        assert(view->valid && !view->offered);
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
        assert(view->scope == ui::skin::ThemeScope::Uninstalled);
        save("13-uninstalled");
        back_to("Uninstalled");
        back_to("Theme");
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
#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
#if defined(ARDUINO_T_LORA_PAGER)
    const bool wheel = std::string(argv[5]).rfind("wheel-", 0) == 0;
#else
    constexpr bool wheel = false;
#endif
    const bool probe = custom && (wheel || std::string(argv[5]).rfind("probe-", 0) == 0);
    if (probe && (route == 42 || route == 43)) configure_contacts();
    if (probe && route == 77) music_fixture();
#endif
    native_open_page(std::atoi(argv[2]));
    native_tick(64);
#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
    if (probe)
    {
        page_input(route, std::atoi(argv[5] + 6), argv[3], wheel);
        return 0;
    }
#endif
#if defined(ARDUINO_T_DECK)
    if (custom && route == 1 && std::string(argv[5]).rfind("input-", 0) == 0)
    {
        launcher_input(argv[5] + 6, argv[3]);
        return 0;
    }
#endif
    subpage(route, argv[5]);
    for (int i = 0; i < 12; ++i) native_tick(32);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
    assert(!ui::skin::rescue() && ui::skin::next_console() == external);
#if !defined(ARDUINO_T_WATCH_S3)
    if (route == 80) check_toast();
    if (route == 35) assert(ui::SystemNotification::isVisible());
#endif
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
    // Fixed toasts have no configurable layout. check_toast verifies the
    // actual visible widget while the launcher underneath must still render.
    assert(seen[route == 32 || route == 80 ? 1 : actual]);
    write_png(argv[3], frame);
    const size_t count = lv_display_get_horizontal_resolution(display) * lv_display_get_vertical_resolution(display);
    const auto save = [&](const char* suffix)
    {
        FILE* raw = std::fopen((std::string(argv[3]) + suffix).c_str(), "wb");
        assert(raw && std::fwrite(frame, 2, count, raw) == count);
        std::fclose(raw);
    };
    save(".rgb565");
#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER)
    if (route == 75 && !custom) node_info_native_check();
#endif
    if (route == 10 || route == 67 || route == 68)
    {
        set_control_title();
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(display);
        save(".control.rgb565");
    }
}
