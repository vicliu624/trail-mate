#if defined(ARDUINO_T_DECK_PRO)

#include "ui/tdeck_pro/text_shell.h"

#include "launcher_icons.h"
#include "ui/LV_Helper.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#include "ui/mono/screens/screen_240x320/action_menu.h"
#include "ui/mono/screens/screen_240x320/bottom_controls.h"
#include "ui/support/app_panel.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"
#if defined(TRAIL_MATE_TDECK_PRO_A7682E)
#include "platform/ui/a7682e_cellular_runtime.h"
#endif
#include "ui/tdeck_pro/text_font.h"

#include <cstdio>
#include <cstring>
#include <new>

namespace ui::tdeck_pro::text_shell
{
namespace
{

constexpr size_t kMaxApps = ui::kAppCatalogCapacity;
constexpr lv_coord_t kScreenWidth = 240;
constexpr lv_coord_t kScreenHeight = 320;
constexpr lv_coord_t kMargin = 6;
constexpr lv_coord_t kHeaderHeight = 28;
constexpr lv_coord_t kListTop = 59;
constexpr lv_coord_t kRowHeight = 72;
constexpr lv_coord_t kCommandTop = 294;

struct AppRow
{
    AppScreen* app = nullptr;
    lv_obj_t* button = nullptr;
    lv_obj_t* label = nullptr;
    lv_obj_t* icon = nullptr;
    lv_image_dsc_t images[2]{};
};

struct State
{
    InitOptions options{};
    lv_obj_t* menu_panel = nullptr;
    lv_obj_t* app_panel = nullptr;
    lv_obj_t* list = nullptr;
    lv_obj_t* title_label = nullptr;
    lv_obj_t* time_label = nullptr;
    lv_obj_t* battery_label = nullptr;
    lv_obj_t* detail_label = nullptr;
    lv_obj_t* page_label = nullptr;
    lv_obj_t* category_label = nullptr;
    lv_obj_t* command_label = nullptr;
    lv_obj_t* help_panel = nullptr;
    lv_obj_t* signal[4]{};
    AppRow rows[kMaxApps]{};
    size_t row_count = 0;
    AppRow* shown[kMaxApps]{};
    size_t shown_count = 0;
    size_t page = 0;
    bool walkie_recording = false;
    // Freeze the geometry for this shell instance. A media change must not
    // change how a visible row maps to a command halfway through a key press.
    uint8_t columns = 0;
    uint8_t visible_rows = 0;
    uint8_t gap = 0;
};

State s_state;
::ui::mono::screens::screen_240x320::ActionMenu home_menu;
::ui::mono::screens::screen_240x320::ActionMenu category_menu;

int column_count()
{
    return s_state.columns ? s_state.columns : 3;
}

size_t page_size()
{
    return s_state.columns ? s_state.columns * s_state.visible_rows : 9;
}

void place_row(lv_obj_t* button, size_t index)
{
    const auto slot = index % page_size();
    const int columns = column_count();
    const int rows = s_state.visible_rows;
    const int gap = s_state.gap;
    const int x = static_cast<int>(slot % columns);
    const int y = static_cast<int>(slot / columns);
    if (!s_state.columns)
    {
        lv_obj_set_pos(button, x * 76 + 1, y * kRowHeight + 2);
        lv_obj_set_size(button, 74, kRowHeight - 4);
        return;
    }
    constexpr auto width = kScreenWidth - 2 * kMargin;
    constexpr auto height = kRowHeight * 3;
    const int pitch_x = (width + gap) / columns;
    const int pitch_y = (height + gap) / rows;
    lv_obj_set_pos(button, (width + gap) % columns / 2 + x * pitch_x,
                   (height + gap) % rows / 2 + y * pitch_y);
    lv_obj_set_size(button, pitch_x - gap, pitch_y - gap);
}

bool valid(const lv_obj_t* object)
{
    return object != nullptr && lv_obj_is_valid(const_cast<lv_obj_t*>(object));
}

void set_label_text_if_changed(lv_obj_t* label, const char* text)
{
    if (!valid(label))
    {
        return;
    }

    const char* safe = text ? text : "";
    const char* current = lv_label_get_text(label);
    if (current != nullptr && std::strcmp(current, safe) == 0)
    {
        return;
    }

    lv_label_set_text(label, safe);
    ::ui::fonts::apply_localized_font(label, safe, text_font());
}

lv_obj_t* make_label(lv_obj_t* parent, lv_coord_t width, lv_text_align_t alignment)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, text_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(label, 0, 0);
    lv_obj_set_style_text_align(label, alignment, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    return label;
}

void style_paper_panel(lv_obj_t* object)
{
    lv_obj_set_style_bg_color(object, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(object, 0, 0);
    lv_obj_set_style_radius(object, 0, 0);
    lv_obj_set_style_shadow_width(object, 0, 0);
    lv_obj_set_style_pad_all(object, 0, 0);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

int row_index_for(const lv_obj_t* button)
{
    for (size_t index = 0; index < s_state.shown_count; ++index)
    {
        if (s_state.shown[index]->button == button)
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void refresh_radio_summary()
{
    if (!valid(s_state.title_label)) return;
#if defined(TRAIL_MATE_TDECK_PRO_A7682E)
    const auto& network = ::platform::ui::a7682e::status();
    const char* title = network.operator_name;
    if (network.airplane_mode) title = "Airplane";
    else if (!network.enabled) title = "4G off";
    else if (!network.modem_ready) title = "Starting";
    else if (!network.sim_ready) title = "SIM...";
    else if (!network.network_registered) title = "Searching";
    else if (!std::strcmp(title, "46001") || !std::strcmp(title, "CHN-UNICOM")) title = "Unicom";
    else if (!*title || std::strlen(title) > 9) title = "4G";
    set_label_text_if_changed(s_state.title_label, title);
    const unsigned bars = !network.network_registered || network.rssi < 0 ? 0U : network.rssi < 8 ? 1U
                                                                             : network.rssi < 14  ? 2U
                                                                             : network.rssi < 21  ? 3U
                                                                                                  : 4U;
    for (unsigned i = 0; i < 4; ++i)
    {
        auto* bar = s_state.signal[i];
        if (lv_obj_has_flag(bar, LV_OBJ_FLAG_HIDDEN) == (i < bars))
        {
            if (i < bars) lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
        }
    }
#else
    set_label_text_if_changed(s_state.title_label, "Trail Mate");
#endif
}

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
// Display-only mnemonics. Navigation still uses the catalog entry, including
// for an injected app without a dedicated prompt. The cursor never blinks.
const char* prompt(const char* id, bool selected)
{
    static constexpr struct
    {
        const char* id;
        const char* command[2];
    } prompts[] = {
        {"phone", {"$ dial", "> dial_"}},
        {"sms", {"$ sms", "> sms_"}},
        {"contacts", {"$ addr", "> addr_"}},
        {"email", {"$ mail", "> mail_"}},
        {"map", {"$ map", "> map_"}},
        {"chat", {"$ chat", "> chat_"}},
        {"tracker", {"$ trace", "> trace_"}},
        {"cellular", {"$ modem", "> modem_"}},
        {"settings", {"$ conf", "> conf_"}},
        {"team", {"$ group", "> group_"}},
        {"walkie_talkie", {"$ ptt", "> ptt_"}},
        {"sky_plot", {"$ sky", "> sky_"}},
        {"network", {"$ net", "> net_"}},
        {"energy_sweep", {"$ scan", "> scan_"}},
        {"usb_mass_storage", {"$ mount", "> mount_"}},
        {"extensions", {"$ pkg", "> pkg_"}},
    };
    for (const auto& item : prompts)
        if (id && !std::strcmp(item.id, id)) return item.command[selected];
    return selected ? "> run_" : "$ run";
}
#endif

void set_row_selected(AppRow& row, bool selected)
{
    if (!valid(row.button)) return;
    lv_obj_set_style_bg_color(row.button, selected ? lv_color_black() : lv_color_white(), 0);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    // The existing widget type remains authoritative until shell recreation.
    if (lv_obj_check_type(row.icon, &lv_label_class))
    {
        lv_obj_set_style_text_color(row.button, selected ? lv_color_white() : lv_color_black(), 0);
        lv_label_set_text_static(row.icon, prompt(row.app->stable_id(), selected));
        return;
    }
#endif
    lv_obj_set_style_text_color(row.label, selected ? lv_color_white() : lv_color_black(), 0);
    lv_image_set_src(row.icon, &row.images[selected]);
}

void select_sheet(size_t page)
{
    s_state.page = page;
    const size_t capacity = page_size();
    // Focus a visible destination before hiding the old page. Otherwise
    // LVGL may automatically refocus an adjacent button on the old page.
    const size_t first = page * capacity;
    if (first < s_state.shown_count)
    {
        lv_obj_remove_flag(s_state.shown[first]->button, LV_OBJ_FLAG_HIDDEN);
        lv_group_focus_obj(s_state.shown[first]->button);
    }
    for (size_t i = 0; i < s_state.shown_count; ++i)
    {
        if (i / capacity == page) lv_obj_remove_flag(s_state.shown[i]->button, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_state.shown[i]->button, LV_OBJ_FLAG_HIDDEN);
    }
    set_label_text_if_changed(s_state.detail_label, page ? "Apps" : "Home");
    char counter[16];
    std::snprintf(counter, sizeof(counter), "%u / %u", static_cast<unsigned>(page + 1),
                  static_cast<unsigned>((s_state.shown_count + capacity - 1) / capacity));
    set_label_text_if_changed(s_state.page_label, counter);
}

void on_row_focus(lv_event_t* event)
{
    const int index = row_index_for(lv_event_get_target_obj(event));
    if (index < 0) return;
    const auto page = static_cast<size_t>(index) / page_size();
    if (page != s_state.page) select_sheet(page);
    set_row_selected(*s_state.shown[index], true);
}

void on_row_defocus(lv_event_t* event)
{
    const int index = row_index_for(lv_event_get_target_obj(event));
    if (index >= 0) set_row_selected(*s_state.shown[index], false);
}

void show_app(AppScreen* app)
{
    if (app == nullptr || !valid(s_state.app_panel))
    {
        return;
    }

    // Crossing from the menu list into an application is a physical EPD
    // lifecycle boundary.  The board applies this to the next rendered frame.
    requestLvglFullRefresh();

    if (app->launch_mode() == ::ui::AppLaunchMode::MenuOverlay)
    {
        app->enter(lv_screen_active());
        return;
    }

    set_default_group(nullptr);
    ui_switch_to_app(app, s_state.app_panel);
    if (s_state.options.set_menu_visible != nullptr)
    {
        s_state.options.set_menu_visible(false);
    }
    else
    {
        set_visible(false);
    }
    if (main_screen != nullptr)
    {
        lv_tileview_set_tile_by_index(main_screen, 0, 1, LV_ANIM_OFF);
    }
}

void on_row_click(lv_event_t* event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
    {
        return;
    }

    show_app(static_cast<AppScreen*>(lv_event_get_user_data(event)));
}

void create_panels()
{
    main_screen = lv_tileview_create(lv_screen_active());
    lv_obj_set_size(main_screen, LV_PCT(100), LV_PCT(100));
    lv_obj_align(main_screen, LV_ALIGN_TOP_LEFT, 0, 0);
    style_paper_panel(main_screen);
    lv_obj_set_scrollbar_mode(main_screen, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(main_screen, LV_OBJ_FLAG_SCROLLABLE);

    s_state.menu_panel = lv_tileview_add_tile(main_screen, 0, 0, LV_DIR_HOR);
    style_paper_panel(s_state.menu_panel);

    s_state.app_panel = lv_tileview_add_tile(main_screen, 0, 1, LV_DIR_HOR);
    mark_app_panel(s_state.app_panel);
    style_paper_panel(s_state.app_panel);
}

lv_obj_t* label_at(lv_obj_t* parent, int x, int y, int width, lv_text_align_t align, const char* text)
{
    auto* label = make_label(parent, width, align);
    lv_obj_set_pos(label, x, y);
    set_label_text_if_changed(label, text);
    return label;
}

lv_obj_t* ink(lv_obj_t* parent, int x, int y, int width, int height)
{
    auto* rect = lv_obj_create(parent);
    style_paper_panel(rect);
    lv_obj_set_pos(rect, x, y);
    lv_obj_set_size(rect, width, height);
    lv_obj_set_style_bg_color(rect, lv_color_black(), 0);
    lv_obj_remove_flag(rect, LV_OBJ_FLAG_CLICKABLE);
    return rect;
}

enum class Category : uint8_t
{
    All,
    Phone,
    Outdoor,
    System
};

Category category_for(const char* id)
{
    if (!id) return Category::System;
    for (const char* key : {"phone", "sms", "email", "contacts", "chat", "team", "walkie_talkie"})
        if (!std::strcmp(id, key)) return Category::Phone;
    for (const char* key : {"map", "tracker", "sky_plot", "geocaching"})
        if (!std::strcmp(id, key)) return Category::Outdoor;
    return Category::System;
}

void filter_apps(Category category)
{
    static constexpr const char* names[] = {"All", "Phone", "Outdoor", "System"};
    s_state.shown_count = 0;
    for (size_t i = 0; i < s_state.row_count; ++i)
    {
        auto& row = s_state.rows[i];
        if (category != Category::All && category != category_for(row.app->stable_id())) continue;
        place_row(row.button, s_state.shown_count);
        s_state.shown[s_state.shown_count++] = &row;
    }
    set_label_text_if_changed(s_state.category_label, names[static_cast<unsigned>(category)]);
    select_sheet(0);
    for (size_t i = 0; i < s_state.row_count; ++i)
    {
        auto& row = s_state.rows[i];
        if (category != Category::All && category != category_for(row.app->stable_id()))
        {
            set_row_selected(row, false);
            lv_obj_add_flag(row.button, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void create_header()
{
    auto* header = ink(s_state.menu_panel, 0, 0, kScreenWidth, kHeaderHeight);
    for (int i = 0; i < 4; ++i)
    {
        auto* bar = ink(header, 7 + 5 * i, 18 - i * 3, 3, 3 + i * 3);
        lv_obj_set_style_bg_color(bar, lv_color_white(), 0);
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
        s_state.signal[i] = bar;
    }
#if defined(TRAIL_MATE_TDECK_PRO_A7682E)
    s_state.title_label = label_at(header, 30, 6, 72, LV_TEXT_ALIGN_LEFT, "");
#else
    s_state.title_label = label_at(header, 8, 6, 88, LV_TEXT_ALIGN_LEFT, "Trail Mate");
#endif
    s_state.time_label = label_at(header, 104, 6, 48, LV_TEXT_ALIGN_CENTER, "--:--");
    s_state.battery_label = label_at(header, 156, 6, 76, LV_TEXT_ALIGN_RIGHT, "--");
    lv_obj_set_style_text_color(s_state.title_label, lv_color_white(), 0);
    lv_obj_set_style_text_color(s_state.time_label, lv_color_white(), 0);
    lv_obj_set_style_text_color(s_state.battery_label, lv_color_white(), 0);
    auto* tab = ink(s_state.menu_panel, 0, 28, 68, 27);
    lv_obj_add_flag(tab, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(
        tab, [](lv_event_t*)
        { home_menu.open(); },
        LV_EVENT_CLICKED, nullptr);
    s_state.detail_label = label_at(tab, 5, 4, 58, LV_TEXT_ALIGN_CENTER, "Home");
    lv_obj_set_style_text_color(s_state.detail_label, lv_color_white(), 0);
    s_state.page_label = label_at(s_state.menu_panel, 71, 32, 54, LV_TEXT_ALIGN_CENTER, "");
    auto* category = lv_obj_create(s_state.menu_panel);
    style_paper_panel(category);
    lv_obj_set_pos(category, 130, 28);
    lv_obj_set_size(category, 109, 26);
    s_state.category_label = label_at(category, 3, 5, 78, LV_TEXT_ALIGN_RIGHT, "All");
    if (::ui::skin::console())
        label_at(category, 84, 5, 24, LV_TEXT_ALIGN_LEFT, "[v]");
    else
        for (int row = 0; row < 5; ++row) ink(category, 89 + row, 11 + row, 9 - row * 2, 1);
    category_menu.init(s_state.menu_panel, category);
    category_menu.add(
        "All", 'A', [](void*)
        { filter_apps(Category::All); },
        nullptr);
    category_menu.add(
        "Phone", 'P', [](void*)
        { filter_apps(Category::Phone); },
        nullptr);
    category_menu.add(
        "Outdoor", 'O', [](void*)
        { filter_apps(Category::Outdoor); },
        nullptr);
    category_menu.add(
        "System", 'Y', [](void*)
        { filter_apps(Category::System); },
        nullptr);
    ink(s_state.menu_panel, 0, 54, 240, 1);
}

void jump_page(int direction)
{
    const auto capacity = page_size();
    const auto pages = static_cast<int>((s_state.shown_count + capacity - 1) / capacity);
    if (pages < 2) return;
    select_sheet((static_cast<int>(s_state.page) + pages + direction) % pages);
}

void create_footer()
{
    namespace controls = ::ui::mono::screens::screen_240x320::bottom_controls;
    using controls::Slot;
    auto* bar = controls::create(s_state.menu_panel, 42);
    controls::add(bar, Slot::Back, "Prev", [](lv_event_t*)
                  { jump_page(-1); });
    controls::add(bar, Slot::Next, "Next", [](lv_event_t*)
                  { jump_page(1); });
    auto* anchor = controls::add(bar, Slot::Menu, "Menu");
    home_menu.init(s_state.menu_panel, anchor);
#if defined(TRAIL_MATE_TDECK_PRO_A7682E)
    home_menu.add(
        "Phone", 'P', [](void*)
        { launch_app_by_stable_id("phone"); },
        nullptr);
    home_menu.add(
        "Messages", 'T', [](void*)
        { launch_app_by_stable_id("sms"); },
        nullptr);
    home_menu.add(
        "Wireless", 'L', [](void*)
        { launch_app_by_stable_id("cellular"); },
        nullptr);
#endif
    home_menu.add(
        "Settings", 'G', [](void*)
        { launch_app_by_stable_id("settings"); },
        nullptr);
    home_menu.add(
        "Categories", 'C', [](void*)
        { category_menu.open(); },
        nullptr);
    home_menu.add(
        "Key shortcuts", 'H', [](void*)
        { toggle_help(); },
        nullptr);
    s_state.command_label = label_at(s_state.menu_panel, 0, kCommandTop, 240, LV_TEXT_ALIGN_CENTER, "Talking   Release to stop");
    lv_obj_set_style_bg_opa(s_state.command_label, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_state.command_label, lv_color_black(), 0);
    lv_obj_set_style_text_color(s_state.command_label, lv_color_white(), 0);
    lv_obj_add_flag(s_state.command_label, LV_OBJ_FLAG_HIDDEN);
    s_state.help_panel = ink(s_state.menu_panel, 4, 56, 232, 222);
    auto* panel = s_state.help_panel;
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, lv_color_white(), 0);
    auto* title = label_at(panel, 14, 12, 200, LV_TEXT_ALIGN_CENTER, "Keyboard");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    auto* help = label_at(panel, 14, 42, 200, LV_TEXT_ALIGN_LEFT,
                          "W S        Up / down\nA D        Left / right\nEnter      Open\nBackspace  Home\n"
#if defined(TRAIL_MATE_TDECK_PRO_A7682E)
                          "P          Phone\nM          Messages\n"
#endif
                          "$          Menu\nSpace      Wake screen\nK          Key light\nH          Close help");
    lv_label_set_long_mode(help, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(help, 1, 0);
    lv_obj_set_style_text_color(help, lv_color_white(), 0);
    lv_obj_add_event_cb(
        panel, [](lv_event_t*)
        { toggle_help(); },
        LV_EVENT_CLICKED, nullptr);
}

void update_caption(AppRow& row)
{
    const auto& item = item_for(row.app->stable_id());
    const char* text = item.caption ? ::ui::i18n::tr(item.caption) : row.app->name();
    set_label_text_if_changed(row.label, text);
}

void create_rows()
{
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Dashboard);
    if (!plan.native())
    {
        s_state.columns = plan.columns();
        s_state.visible_rows = plan.rows();
        s_state.gap = plan.gap();
    }
    s_state.list = lv_obj_create(s_state.menu_panel);
    style_paper_panel(s_state.list);
    lv_obj_set_pos(s_state.list, kMargin, kListTop);
    lv_obj_set_size(s_state.list, kScreenWidth - 2 * kMargin, kRowHeight * 3);
    const auto& catalog = s_state.options.apps;
    // Sort the actual capability descriptors, including any optional apps
    // without a dedicated icon. No app is duplicated or lost on a partial page.
    for (const auto& item : launcher_items)
    {
        for (size_t i = 0; i < ui::catalogCount(catalog) && s_state.row_count < kMaxApps; ++i)
        {
            AppScreen* app = ui::catalogAt(catalog, i);
            if (app == nullptr || &item_for(app->stable_id()) != &item) continue;
            AppRow& row = s_state.rows[s_state.row_count++];
            row.app = app;
            row.button = lv_button_create(s_state.list);
            lv_obj_remove_flag(row.button, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
            if (s_state.columns)
            {
                // Share font and focus colour on the button instead of owning
                // two identical sets of local label styles per application.
                lv_obj_remove_style_all(row.button);
                lv_obj_remove_flag(row.button, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_set_style_bg_opa(row.button, LV_OPA_COVER, 0);
                lv_obj_set_style_text_font(row.button, text_font(), 0);
                lv_obj_set_style_border_width(row.button, 1, 0);
                lv_obj_set_style_border_color(row.button, lv_color_black(), 0);
                const bool single = s_state.columns == 1;
                row.icon = lv_label_create(row.button);
                lv_obj_align(row.icon, single ? LV_ALIGN_LEFT_MID : LV_ALIGN_CENTER, single ? 8 : 0, single ? 0 : -10);
                row.label = lv_label_create(row.button);
                lv_obj_set_width(row.label, single ? 136 : LV_PCT(98));
                lv_obj_set_style_text_align(row.label, single ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_align(row.label, single ? LV_ALIGN_LEFT_MID : LV_ALIGN_CENTER, single ? 88 : 0, single ? 0 : 10);
            }
            else
            {
                style_paper_panel(row.button);
                lv_obj_set_style_anim_duration(row.button, 0, 0);
                row.icon = lv_image_create(row.button);
                row.images[0] = item.glyph.image(false);
                row.images[1] = item.glyph.image(true);
                lv_obj_align(row.icon, LV_ALIGN_TOP_MID, 0, 8);
                row.label = label_at(row.button, 1, 45, 72, LV_TEXT_ALIGN_CENTER, "");
            }
            lv_label_set_long_mode(row.label, LV_LABEL_LONG_DOT);
            update_caption(row);
            set_row_selected(row, false);
            lv_obj_add_event_cb(row.button, on_row_focus, LV_EVENT_FOCUSED, nullptr);
            lv_obj_add_event_cb(row.button, on_row_defocus, LV_EVENT_DEFOCUSED, nullptr);
            lv_obj_add_event_cb(row.button, on_row_click, LV_EVENT_CLICKED, app);
            lv_group_add_obj(menu_g, row.button);
        }
    }
    filter_apps(Category::All);
}

AppScreen* find_app(const char* stable_id)
{
    if (stable_id == nullptr || stable_id[0] == '\0')
    {
        return nullptr;
    }

    for (size_t index = 0; index < s_state.row_count; ++index)
    {
        AppScreen* app = s_state.rows[index].app;
        if (app != nullptr && app->stable_id() != nullptr &&
            std::strcmp(app->stable_id(), stable_id) == 0)
        {
            return app;
        }
    }
    return nullptr;
}

} // namespace

void init(const InitOptions& options)
{
    home_menu.reset();
    category_menu.reset();
    // The retained descriptors are larger than an ESP task's stack budget.
    s_state.~State();
    new (&s_state) State{};
    s_state.options = options;

    menu_g = lv_group_create();
    app_g = lv_group_create();
    set_default_group(menu_g);

    create_panels();
    create_header();
    create_rows();
    create_footer();
    refresh_radio_summary();
}

lv_obj_t* menu_panel()
{
    return s_state.menu_panel;
}

bool launch_app_by_stable_id(const char* stable_id)
{
    AppScreen* app = find_app(stable_id);
    if (app == nullptr || app->launch_mode() != ::ui::AppLaunchMode::Screen)
    {
        return false;
    }
    show_app(app);
    return ui_get_active_app() == app;
}

void refresh_localized_text()
{
    for (size_t index = 0; index < s_state.row_count; ++index)
    {
        AppRow& row = s_state.rows[index];
        if (row.app == nullptr || !valid(row.label))
        {
            continue;
        }
        update_caption(row);
    }

    if (menu_g != nullptr)
    {
        const int index = row_index_for(lv_group_get_focused(menu_g));
        if (index >= 0)
        {
            refresh_radio_summary();
        }
    }
}

void set_visible(bool visible)
{
    if (valid(s_state.menu_panel))
    {
        const bool was_visible = !lv_obj_has_flag(s_state.menu_panel, LV_OBJ_FLAG_HIDDEN);
        if (visible)
        {
            if (!was_visible)
            {
                // Returning from an app to the text menu is a physical EPD
                // lifecycle boundary, just like entering the app.
                requestLvglFullRefresh();
            }
            lv_obj_clear_flag(s_state.menu_panel, LV_OBJ_FLAG_HIDDEN);
            if (menu_g != nullptr && lv_group_get_focused(menu_g) == nullptr && s_state.shown_count > 0)
            {
                lv_group_focus_obj(s_state.shown[0]->button);
            }
            refresh_radio_summary();
        }
        else
        {
            home_menu.close();
            category_menu.close();
            lv_obj_add_flag(s_state.menu_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void bring_content_to_front()
{
    if (valid(s_state.list))
    {
        lv_obj_move_foreground(s_state.list);
    }
    if (valid(s_state.detail_label))
    {
        lv_obj_move_foreground(s_state.detail_label);
    }
    if (valid(s_state.command_label))
    {
        lv_obj_move_foreground(s_state.command_label);
    }
}

void toggle_help()
{
    if (!valid(s_state.help_panel))
    {
        return;
    }

    if (lv_obj_has_flag(s_state.help_panel, LV_OBJ_FLAG_HIDDEN))
    {
        lv_obj_clear_flag(s_state.help_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_state.help_panel);
    }
    else
    {
        lv_obj_add_flag(s_state.help_panel, LV_OBJ_FLAG_HIDDEN);
    }
}

void set_time_text(const char* text)
{
    char clock[6] = {};
    std::snprintf(clock, sizeof(clock), "%.5s", text ? text : "--:--");
    set_label_text_if_changed(s_state.time_label, clock);
}

void set_battery_text(const char* text)
{
    // The shared formatter prefixes the percentage with a private-use
    // battery glyph. Only the percentage is part of the built-in font.
    const char* space = text ? std::strrchr(text, ' ') : nullptr;
    set_label_text_if_changed(s_state.battery_label, space ? space + 1 : text);
}

void set_walkie_recording(bool recording)
{
    if (s_state.walkie_recording == recording) return;
    s_state.walkie_recording = recording;
    if (recording) lv_obj_remove_flag(s_state.command_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_state.command_label, LV_OBJ_FLAG_HIDDEN);
}

void set_node_text(const char*)
{
    // Node identity belongs to the mesh application.
}

void refresh_mobile_status()
{
    if (valid(s_state.menu_panel) && !lv_obj_has_flag(s_state.menu_panel, LV_OBJ_FLAG_HIDDEN))
        refresh_radio_summary();
}

bool handle_key(char key)
{
    if (!menu_g || lv_group_get_default() != menu_g || !s_state.row_count || ui_is_overlay_active()) return false;
    if (key >= 'A' && key <= 'Z') key = static_cast<char>(key - 'A' + 'a');
    if (key == 'h' || (valid(s_state.help_panel) && !lv_obj_has_flag(s_state.help_panel, LV_OBJ_FLAG_HIDDEN)))
    {
        toggle_help();
        return true;
    }
    if (key == 'p' || key == 'm')
        return launch_app_by_stable_id(key == 'p' ? "phone" : "sms");
    if (home_menu.handleKey(static_cast<unsigned char>(key))) return true;

    const int count = static_cast<int>(s_state.shown_count);
    if (!count) return false;
    const int columns = column_count();
    int next = row_index_for(lv_group_get_focused(menu_g));
    if (next < 0) next = 0;
    switch (key)
    {
    case 'a':
        next = (next + count - 1) % count;
        break;
    case 'd':
        next = (next + 1) % count;
        break;
    case 'w':
        next -= columns;
        if (next < 0) next += ((count + columns - 1) / columns) * columns;
        if (next >= count) next -= columns;
        break;
    case 's':
        next += columns;
        if (next >= count) next %= columns;
        break;
    case '\b':
        next = 0;
        break;
    default:
        return false;
    }
    if (next < 0 || next >= count) return true;
    const auto page = static_cast<size_t>(next) / page_size();
    if (s_state.page != page) select_sheet(page);
    lv_group_focus_obj(s_state.shown[next]->button);
    return true;
}

void set_help_text(const char* text)
{
    (void)text;
}

} // namespace ui::tdeck_pro::text_shell

#endif // defined(ARDUINO_T_DECK_PRO)
