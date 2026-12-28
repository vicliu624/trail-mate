#include "ui/menu/menu_layout.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#if defined(ESP_PLATFORM)
#include "esp_log.h"
#endif

#include "platform/ui/psram_ui_lease.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/bottom_bar.h"
#include "ui/input/cardputer_softkeys.h"
#include "ui/localization.h"
#include "ui/menu/menu_dashboard.h"
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
#include "ui/menu/launcher_design.h"
#endif
#include "ui/menu/menu_profile.h"
#include "ui/menu/menu_runtime.h"
#include "ui/support/app_panel.h"
#include "ui/support/item_caption.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"
#include "ui/ui_common.h"
#include "ui/ui_status.h"
#include "ui/ui_theme.h"

#if defined(ARDUINO_T_DECK_PRO)
#include "ui/tdeck_pro/text_shell.h"
#endif

namespace ui
{
namespace menu_layout
{
namespace
{

#if defined(ESP_PLATFORM)
constexpr const char* kTag = "ui-menu-layout";
#endif

#ifndef TRAIL_MATE_MENU_LAYOUT_DIAG
#define TRAIL_MATE_MENU_LAYOUT_DIAG 0
#endif

#if TRAIL_MATE_MENU_LAYOUT_DIAG
#define MENU_LAYOUT_DIAG(...) std::printf("[UI][Menu] " __VA_ARGS__)
#else
#define MENU_LAYOUT_DIAG(...)
#endif

constexpr size_t kMaxMenuApps = ui::kAppCatalogCapacity;
constexpr const char* kBottomHelpPlainPrefix = "H Help";
constexpr const char* kBottomHelpRichPrefix = "#D6403A H# Help";

struct MenuAppUi
{
    AppScreen* app = nullptr;
    const char* name = nullptr;
    lv_obj_t* icon = nullptr;
    lv_obj_t* button = nullptr;
    lv_obj_t* label = nullptr;
};

struct BottomBarChipUi
{
    lv_obj_t* container = nullptr;
    lv_obj_t* label = nullptr;
};

lv_obj_t* s_menu_panel = nullptr;
lv_obj_t* s_app_panel = nullptr;
lv_obj_t* s_grid_panel = nullptr;
lv_obj_t* s_desc_label = nullptr;
lv_obj_t* s_bottom_bar = nullptr;
lv_obj_t* s_bottom_bar_left = nullptr;
lv_obj_t* s_bottom_bar_right = nullptr;
BottomBarChipUi s_bottom_node_chip{};
BottomBarChipUi s_bottom_help_chip{};
BottomBarChipUi s_bottom_ram_chip{};
BottomBarChipUi s_bottom_psram_chip{};
MenuAppUi s_menu_apps[kMaxMenuApps];
InitOptions s_init_options{};

#if LVGL_VERSION_MAJOR == 9
uint32_t s_name_change_id = 0;
#endif
AppScreen* s_pending_app_launch = nullptr;
std::string s_last_refresh_locale;

void syncFocusedDescLabel();

bool showBottomHelpShortcut()
{
#if defined(ARDUINO_T_LORA_PAGER) || defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    return true;
#else
    return false;
#endif
}

lv_obj_t* firstMenuButton()
{
    for (const auto& item : s_menu_apps)
    {
        if (item.button != nullptr && !lv_obj_has_flag(item.button, LV_OBJ_FLAG_HIDDEN))
        {
            return item.button;
        }
    }
    return nullptr;
}

lv_obj_t* lastMenuButton()
{
    for (size_t i = kMaxMenuApps; i > 0; --i)
    {
        const auto& item = s_menu_apps[i - 1];
        if (item.button != nullptr && !lv_obj_has_flag(item.button, LV_OBJ_FLAG_HIDDEN))
        {
            return item.button;
        }
    }
    return nullptr;
}

size_t visibleMenuButtonCount()
{
    size_t count = 0;
    for (const auto& item : s_menu_apps)
    {
        if (item.button != nullptr && !lv_obj_has_flag(item.button, LV_OBJ_FLAG_HIDDEN))
        {
            ++count;
        }
    }
    return count;
}

lv_obj_t* cyclicMenuButtonByOffset(lv_obj_t* current, int delta)
{
    if (delta == 0)
    {
        return current;
    }

    const size_t visible_count = visibleMenuButtonCount();
    if (visible_count == 0)
    {
        return nullptr;
    }

    int current_visible_index = -1;
    int scan_index = 0;
    for (size_t i = 0; i < kMaxMenuApps; ++i)
    {
        if (s_menu_apps[i].button == nullptr || lv_obj_has_flag(s_menu_apps[i].button, LV_OBJ_FLAG_HIDDEN))
        {
            continue;
        }
        if (s_menu_apps[i].button == current)
        {
            current_visible_index = scan_index;
            break;
        }
        ++scan_index;
    }

    if (current_visible_index < 0)
    {
        return delta > 0 ? firstMenuButton() : lastMenuButton();
    }

    const int wrapped_index =
        (current_visible_index + delta + static_cast<int>(visible_count)) % static_cast<int>(visible_count);

    scan_index = 0;
    for (size_t i = 0; i < kMaxMenuApps; ++i)
    {
        if (s_menu_apps[i].button == nullptr || lv_obj_has_flag(s_menu_apps[i].button, LV_OBJ_FLAG_HIDDEN))
        {
            continue;
        }
        if (scan_index == wrapped_index)
        {
            return s_menu_apps[i].button;
        }
        ++scan_index;
    }

    return nullptr;
}

bool usesDirectionalMenuKeys()
{
    return ui::menu_profile::current().directional_key_nav;
}

bool labelNeedsScroll(lv_obj_t* label)
{
    if (label == nullptr)
    {
        return false;
    }

    const char* text = lv_label_get_text(label);
    if (text == nullptr || text[0] == '\0')
    {
        return false;
    }

    lv_point_t text_size{};
    const lv_font_t* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const int32_t letter_space = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
    const int32_t line_space = lv_obj_get_style_text_line_space(label, LV_PART_MAIN);
    lv_text_get_size(
        &text_size, text, font, letter_space, line_space, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    return text_size.x > lv_obj_get_width(label);
}

int findMenuButtonIndex(lv_obj_t* obj)
{
    if (obj == nullptr)
    {
        return -1;
    }
    for (size_t i = 0; i < kMaxMenuApps; ++i)
    {
        if (s_menu_apps[i].button == obj)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

lv_obj_t* findMenuNeighbor(lv_obj_t* current, uint32_t key)
{
    if (current == nullptr)
    {
        return firstMenuButton();
    }

    const int current_x = lv_obj_get_x(current) + lv_obj_get_width(current) / 2;
    const int current_y = lv_obj_get_y(current) + lv_obj_get_height(current) / 2;
    lv_obj_t* best = nullptr;
    int32_t best_score = INT32_MAX;

    for (const auto& item : s_menu_apps)
    {
        lv_obj_t* candidate = item.button;
        if (candidate == nullptr || candidate == current || lv_obj_has_flag(candidate, LV_OBJ_FLAG_HIDDEN))
        {
            continue;
        }

        const int dx = lv_obj_get_x(candidate) + lv_obj_get_width(candidate) / 2 - current_x;
        const int dy = lv_obj_get_y(candidate) + lv_obj_get_height(candidate) / 2 - current_y;

        bool valid = false;
        int32_t score = INT32_MAX;
        switch (key)
        {
        case LV_KEY_LEFT:
            valid = dx < 0;
            score = static_cast<int32_t>(-dx) + static_cast<int32_t>(std::abs(dy)) * 1000;
            break;
        case LV_KEY_RIGHT:
            valid = dx > 0;
            score = static_cast<int32_t>(dx) + static_cast<int32_t>(std::abs(dy)) * 1000;
            break;
        case LV_KEY_UP:
            valid = dy < 0;
            score = static_cast<int32_t>(-dy) + static_cast<int32_t>(std::abs(dx)) * 1000;
            break;
        case LV_KEY_DOWN:
            valid = dy > 0;
            score = static_cast<int32_t>(dy) + static_cast<int32_t>(std::abs(dx)) * 1000;
            break;
        default:
            break;
        }

        if (valid && score < best_score)
        {
            best = candidate;
            best_score = score;
        }
    }

    return best;
}

void focusMenuButton(lv_obj_t* target, lv_anim_enable_t anim = LV_ANIM_OFF)
{
    if (target == nullptr || menu_g == nullptr)
    {
        return;
    }

    lv_group_focus_obj(target);
    syncFocusedDescLabel();

    if (ui::menu_profile::current().snap_center)
    {
        lv_obj_scroll_to_view(target, anim);
    }
}

void ensureMenuFocus()
{
    if (menu_g == nullptr)
    {
        return;
    }

    lv_obj_t* focused = lv_group_get_focused(menu_g);
    if (findMenuButtonIndex(focused) >= 0 && !lv_obj_has_flag(focused, LV_OBJ_FLAG_HIDDEN))
    {
        return;
    }

    if (lv_obj_t* first = firstMenuButton())
    {
        focusMenuButton(first, LV_ANIM_OFF);
    }
}

void syncFocusedDescLabel()
{
    if (s_desc_label == nullptr || menu_g == nullptr)
    {
        return;
    }

    lv_obj_t* focused = lv_group_get_focused(menu_g);
    int index = findMenuButtonIndex(focused);
    if (index < 0)
    {
        for (size_t i = 0; i < kMaxMenuApps; ++i)
        {
            if (s_menu_apps[i].button != nullptr && !lv_obj_has_flag(s_menu_apps[i].button, LV_OBJ_FLAG_HIDDEN))
            {
                index = static_cast<int>(i);
                break;
            }
        }
    }

    if (index >= 0 && static_cast<size_t>(index) < kMaxMenuApps)
    {
        ::ui::i18n::set_label_text(s_desc_label, s_menu_apps[index].name);
    }
}

lv_anim_enable_t transition_anim()
{
    return ui::menu_profile::current().transition_animation ? LV_ANIM_ON : LV_ANIM_OFF;
}

void enterPendingApp(void* user_data)
{
    auto* target_app = static_cast<AppScreen*>(user_data);
    if (!target_app || target_app != s_pending_app_launch) return;
    s_pending_app_launch = nullptr;
    auto* panel = ui_app_panel();
    if (!panel || panel != s_app_panel) return;
    ui_switch_to_app(target_app, panel);
}

void menuHidden()
{
#if defined(ESP_PLATFORM)
    ESP_LOGI(kTag, "menuHidden -> tile(0,1)");
#endif
    setMenuVisible(false);
    lv_tileview_set_tile_by_index(main_screen, 0, 1, transition_anim());
}

void menuNameLabelEventCallback(lv_event_t* e)
{
#if LVGL_VERSION_MAJOR == 9
    const char* value = static_cast<const char*>(lv_event_get_param(e));
    if (value)
    {
        ::ui::i18n::set_label_text(lv_event_get_target_obj(e), value);
    }
#else
    (void)e;
#endif
}

void menuButtonFocusCallback(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_FOCUSED)
    {
        return;
    }

    auto* data = static_cast<MenuAppUi*>(lv_event_get_user_data(e));
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    appearance::focus_changed(lv_event_get_target_obj(e));
#endif
    if (data != nullptr && data->label != nullptr)
    {
        const auto& profile = ui::menu_profile::current();
        lv_label_set_long_mode(
            data->label,
            (profile.scroll_card_label && labelNeedsScroll(data->label)) ? LV_LABEL_LONG_SCROLL_CIRCULAR
                                                                         : LV_LABEL_LONG_DOT);
        ::ui::i18n::set_label_text(data->label, data->name);
    }

    if (s_desc_label == nullptr)
    {
        return;
    }

    const char* text = data ? data->name : nullptr;
#if LVGL_VERSION_MAJOR == 9
    lv_obj_send_event(s_desc_label, static_cast<lv_event_code_t>(s_name_change_id), (void*)text);
#else
    (void)text;
#endif
}

void menuButtonDefocusCallback(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_DEFOCUSED)
    {
        return;
    }

    auto* data = static_cast<MenuAppUi*>(lv_event_get_user_data(e));
    if (data == nullptr || data->label == nullptr)
    {
        return;
    }

    lv_label_set_long_mode(data->label, LV_LABEL_LONG_DOT);
    ::ui::i18n::set_label_text(data->label, data->name);
}

void menuButtonKeyCallback(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY || menu_g == nullptr || !usesDirectionalMenuKeys())
    {
        return;
    }

    uint32_t key = lv_event_get_key(e);
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    if (key == 'h' || key == 'H')
    {
        (void)ui::menu_runtime::handleShortcutKey(static_cast<char>(key), 1);
        return;
    }
#endif
    if (ui::menu::dashboard::handleKey(key)) return;
    switch (key)
    {
    case 'w':
    case 'W':
        key = LV_KEY_UP;
        break;
    case 'a':
    case 'A':
        key = LV_KEY_LEFT;
        break;
    case 's':
    case 'S':
        key = LV_KEY_DOWN;
        break;
    case 'd':
    case 'D':
        key = LV_KEY_RIGHT;
        break;
    default:
        break;
    }
    if (key != LV_KEY_LEFT && key != LV_KEY_RIGHT && key != LV_KEY_UP && key != LV_KEY_DOWN)
    {
        return;
    }

    uint32_t nav_key = key;
    const auto& profile = ui::menu_profile::current();
    if (!profile.wrap_grid && !profile.vertical_scroll)
    {
        if (nav_key == LV_KEY_UP)
        {
            nav_key = LV_KEY_LEFT;
        }
        else if (nav_key == LV_KEY_DOWN)
        {
            nav_key = LV_KEY_RIGHT;
        }
    }

    lv_obj_t* current = lv_event_get_target_obj(e);
    lv_obj_t* next = nullptr;
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    const auto plan = ui::skin::layout(ui::skin::Route::Dashboard);
    const bool page_list = plan.list() && (nav_key == LV_KEY_LEFT || nav_key == LV_KEY_RIGHT);
    const int previous_top = page_list ? lv_obj_get_scroll_y(lv_obj_get_parent(current)) : 0;
    if (plan.rail() || plan.list() || plan.pages())
    {
        const auto step = appearance::key_step(plan, current, nav_key, visibleMenuButtonCount());
        if (step == 0 && nav_key == LV_KEY_LEFT && ui::menu::dashboard::handleKey(nav_key, true)) return;
        next = cyclicMenuButtonByOffset(current, step == 0 && nav_key == LV_KEY_LEFT ? -1 : step);
    }
    else
#endif
        if (!profile.wrap_grid && !profile.vertical_scroll)
    {
        const int delta = (nav_key == LV_KEY_LEFT || nav_key == LV_KEY_UP) ? -1 : 1;
        next = cyclicMenuButtonByOffset(current, delta);
    }
    else
    {
        next = findMenuNeighbor(current, nav_key);
    }

    if (next == nullptr)
    {
        if (nav_key == LV_KEY_LEFT && ui::menu::dashboard::handleKey(nav_key, true)) return;
        if (nav_key == LV_KEY_LEFT || nav_key == LV_KEY_UP)
        {
            next = lastMenuButton();
        }
        else if (nav_key == LV_KEY_RIGHT || nav_key == LV_KEY_DOWN)
        {
            next = firstMenuButton();
        }
    }

    if (next != nullptr)
    {
        focusMenuButton(next, LV_ANIM_OFF);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
        if (page_list)
        {
            const int span = plan.rows() * (lv_obj_get_height(next) + plan.gap());
            const int y = lv_obj_get_y(next);
            const int target = previous_top + (nav_key == LV_KEY_LEFT ? -span : span);
            // At a wrap the focus callback already brought the opposite end into view.
            if (y >= target && y < target + span)
                lv_obj_scroll_to_y(lv_obj_get_parent(next), target, LV_ANIM_OFF);
        }
#endif
    }
}

void menuButtonClickCallback(lv_event_t* e)
{
    if (s_pending_app_launch || ui::menu::dashboard::isFeedOpen()) return;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED || s_app_panel == nullptr)
    {
        return;
    }

    auto* target_app = static_cast<AppScreen*>(lv_event_get_user_data(e));
    if (main_screen != nullptr && lv_obj_has_flag(main_screen, LV_OBJ_FLAG_HIDDEN))
    {
#if defined(ESP_PLATFORM)
        ESP_LOGW(kTag, "click ignored because main_screen hidden target=%s", target_app ? target_app->name() : "(null)");
#endif
        return;
    }

#if defined(ESP_PLATFORM)
    ESP_LOGI(kTag,
             "menu click target=%s touch_primary=%d",
             target_app ? target_app->name() : "(null)",
             ui::menu_profile::current().input_mode == ui::menu_profile::InputMode::TouchPrimary ? 1 : 0);
#endif
    if (target_app == nullptr)
    {
        return;
    }
    if (target_app->launch_mode() == ui::AppLaunchMode::MenuOverlay)
    {
        target_app->enter(lv_screen_active());
        return;
    }

    if (ui::menu_profile::current().input_mode == ui::menu_profile::InputMode::TouchPrimary)
    {
        // Leave the launcher and its focus intact if LVGL cannot queue the transition.
        if (lv_async_call(enterPendingApp, target_app) != LV_RESULT_OK) return;
        s_pending_app_launch = target_app;
#if defined(ESP_PLATFORM)
        ESP_LOGI(kTag, "queue async app enter target=%s", target_app ? target_app->name() : "(null)");
#endif
        set_default_group(nullptr);
        menuHidden();
        return;
    }

#if defined(ESP_PLATFORM)
    ESP_LOGI(kTag, "direct app enter target=%s", target_app ? target_app->name() : "(null)");
#endif
    set_default_group(nullptr);
    menuHidden();
    ui_switch_to_app(target_app, s_app_panel);
}

void positionChatBadge(lv_obj_t* badge, lv_obj_t* icon)
{
    if (badge == nullptr || icon == nullptr)
    {
        return;
    }

    lv_obj_t* button = lv_obj_get_parent(badge);
    if (button == nullptr)
    {
        return;
    }

    const auto& profile = ui::menu_profile::current();
    if (profile.badge_anchor_mode == ui::menu_profile::BadgeAnchorMode::IconTopRight)
    {
        lv_obj_align_to(badge, icon, LV_ALIGN_TOP_RIGHT, profile.badge_offset_x, profile.badge_offset_y);
    }
    else
    {
        lv_obj_align_to(badge, icon, LV_ALIGN_TOP_LEFT, profile.badge_offset_x, profile.badge_offset_y);
    }

    lv_area_t button_area{};
    lv_area_t badge_area{};
    lv_obj_get_coords(button, &button_area);
    lv_obj_get_coords(badge, &badge_area);

    const lv_coord_t inset = profile.card_border_width > 0 ? profile.card_border_width : 0;
    lv_coord_t correction_x = 0;
    lv_coord_t correction_y = 0;
    if (badge_area.x1 < button_area.x1 + inset)
    {
        correction_x = button_area.x1 + inset - badge_area.x1;
    }
    else if (badge_area.x2 > button_area.x2 - inset)
    {
        correction_x = button_area.x2 - inset - badge_area.x2;
    }
    if (badge_area.y1 < button_area.y1 + inset)
    {
        correction_y = button_area.y1 + inset - badge_area.y1;
    }
    else if (badge_area.y2 > button_area.y2 - inset)
    {
        correction_y = button_area.y2 - inset - badge_area.y2;
    }

    if (correction_x != 0 || correction_y != 0)
    {
        lv_obj_set_pos(badge,
                       lv_obj_get_x(badge) + correction_x,
                       lv_obj_get_y(badge) + correction_y);
    }
}

void chatBadgeSizeChangedCallback(lv_event_t* event)
{
    if (lv_event_get_code(event) != LV_EVENT_SIZE_CHANGED)
    {
        return;
    }
    positionChatBadge(lv_event_get_target_obj(event),
                      static_cast<lv_obj_t*>(lv_event_get_user_data(event)));
}

struct GridTracks
{
    lv_coord_t card_width;
    lv_coord_t pad_left;
    lv_coord_t pad_right;
};

GridTracks gridTracks(const ui::menu_profile::MenuLayoutProfile& profile, lv_coord_t width, ui::skin::Layout plan)
{
    if (!plan.native())
    {
        const int columns = std::max<int>(1, plan.columns());
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
        if (const auto* design = ui::skin::design())
        {
            const auto& settings = design->launcher;
            const int available = width - profile.grid_pad_left - profile.grid_pad_right -
                                  (columns - 1) * appearance::gap(plan, settings);
            const int space = appearance::reserve(settings, available, columns);
            const int usable = available - space;
            const int spare = usable % columns;
            return {usable / columns,
                    profile.grid_pad_left + spare / 2 + (settings.panel == 1 ? space : 0),
                    profile.grid_pad_right + spare - spare / 2 + (settings.panel == 2 ? space : 0)};
        }
#endif
        const auto usable = width - profile.grid_pad_left - profile.grid_pad_right - (columns - 1) * plan.gap();
        const auto remainder = usable % columns;
        return {usable / columns, profile.grid_pad_left + remainder / 2,
                profile.grid_pad_right + remainder - remainder / 2};
    }
    if (!profile.wrap_grid) return {profile.card_width, profile.grid_pad_left, profile.grid_pad_right};
    const lv_coord_t available = std::max<lv_coord_t>(profile.card_width,
                                                      width - profile.grid_pad_left - profile.grid_pad_right);
    int columns = std::max(1, static_cast<int>((available + profile.grid_pad_column) /
                                               (profile.card_width + profile.grid_pad_column)));
    if (profile.max_columns > 0) columns = std::min(columns, static_cast<int>(profile.max_columns));
    const lv_coord_t usable = available - profile.grid_pad_column * (columns - 1);
    const lv_coord_t remainder = usable % columns;
    // Every row shares these tracks, including an incomplete last row. Split
    // indivisible pixels between the outer edges instead of leaving a right gutter.
    return {usable / columns, profile.grid_pad_left + remainder / 2,
            profile.grid_pad_right + remainder - remainder / 2};
}

void createAppButton(lv_obj_t* parent, AppScreen* app, size_t idx)
{
    const auto& profile = ui::menu_profile::current();
    const auto plan = ui::skin::layout(ui::skin::Route::Dashboard);
    bool stock_card = plan.native();
    bool show_title = profile.show_card_label;
    bool horizontal = !plan.native() && plan.columns() <= 2;
    const char* name = app ? app->name() : "";
    const lv_image_dsc_t* image = app ? app->icon() : nullptr;

    lv_obj_t* btn = lv_btn_create(parent);
    const lv_coord_t width = gridTracks(profile, lv_obj_get_width(parent), plan).card_width;
    lv_coord_t height = plan.native() ? profile.card_height
                                      : (lv_obj_get_height(parent) - (plan.rows() - 1) * plan.gap()) / plan.rows();
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    const auto* appearance_plan = ui::skin::design();
    int padding = 0;
    int gutter = 0;
    if (appearance_plan)
    {
        // Custom tracks keep the existing focus group and hit targets.
        stock_card = false;
        const auto& settings = appearance_plan->launcher;
        if (settings.orientation) horizontal = settings.orientation == 1;
        if (plan.rail() || plan.list() || plan.pages())
        {
            lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
            if (plan.rail())
            {
                height = std::min<lv_coord_t>(height - 16, 112);
                if (!settings.orientation) horizontal = false;
                if (settings.panel >= 3 && image)
                {
                    show_title = false;
                    horizontal = false;
                    height = std::min<lv_coord_t>(height, width);
                }
            }
            if (plan.pages() && idx % (plan.columns() * plan.rows()))
                lv_obj_remove_flag(btn, LV_OBJ_FLAG_SNAPPABLE);
        }
        // Allow a short cell to fall back to a row before dropping its label.
        const int caption = lv_font_get_line_height(profile.card_label_font);
        if (height < caption + 20) horizontal = true;
        else if (width < 84) horizontal = false;
        padding = std::clamp<int>((height - caption - (horizontal ? 0 : 16)) / 2, 0, settings.padding);
        gutter = settings.decoration == 3 ? 10 : 0;
    }
#endif

    lv_obj_set_size(btn, width, height);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, ui::theme::surface(), 0);
    lv_obj_set_style_border_width(btn, profile.card_border_width, 0);
    lv_obj_set_style_border_color(btn, ui::theme::border(), 0);
    lv_obj_set_style_radius(btn, profile.card_radius, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_outline_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, ui::theme::accent(), LV_STATE_FOCUSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(btn, ui::theme::border(), LV_STATE_FOCUSED);
    lv_obj_set_style_bg_color(btn, ui::theme::accent(), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_color(btn, ui::theme::border(), LV_STATE_FOCUS_KEY);

    if (profile.show_card_label)
    {
        lv_obj_set_flex_flow(btn, horizontal ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_left(btn, horizontal ? 12 : profile.card_pad_left, 0);
        lv_obj_set_style_pad_right(btn, horizontal ? 3 : profile.card_pad_right, 0);
        lv_obj_set_style_pad_top(btn, plan.native() ? profile.card_pad_top : 1, 0);
        lv_obj_set_style_pad_bottom(btn, plan.native() ? profile.card_pad_bottom : 1, 0);
        if (horizontal)
            lv_obj_set_style_pad_column(btn, 5, 0);
        else
            lv_obj_set_style_pad_row(btn, profile.card_pad_row, 0);
    }

    if (profile.transparent_cards && stock_card)
    {
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
        for (const auto state : {LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY})
        {
            lv_obj_set_style_bg_color(btn, lv_color_hex(0xF6E7C5), state);
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, state);
            lv_obj_set_style_radius(btn, 9, state);
            lv_obj_set_style_border_width(btn, 1, state);
            lv_obj_set_style_border_color(btn, lv_color_hex(0xE7C98F), state);
        }
    }

    if (!plan.native() || ui::skin::console())
    {
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_radius(btn, 0, 0);
    }
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    if (appearance_plan)
    {
        ui::skin::mark_card(btn);
        lv_obj_set_style_pad_all(btn, padding, 0);
        lv_obj_set_style_pad_left(btn, padding + gutter, 0);
        if (plan.list() && appearance_plan->launcher.meter)
            lv_obj_set_style_pad_right(btn, padding + 62, 0);
        if (horizontal)
            lv_obj_set_style_pad_column(btn, 3, 0);
        else
            lv_obj_set_style_pad_row(btn, 2, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
    }
#endif

    lv_obj_t* icon = nullptr;
    if (image != nullptr)
    {
        icon = lv_image_create(btn);
        lv_image_set_src(icon, image);

        MENU_LAYOUT_DIAG("createAppButton idx=%u name=%s btn=%p icon=%p image=%p src=%p w=%d h=%d\n",
                         static_cast<unsigned>(idx),
                         name ? name : "(null)",
                         btn,
                         icon,
                         image,
                         lv_image_get_src(icon),
                         static_cast<int>(lv_image_get_src_width(icon)),
                         static_cast<int>(lv_image_get_src_height(icon)));

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
        if (appearance_plan)
        {
            const int requested = appearance_plan->launcher.icon;
            const int cap = requested ? requested : horizontal ? 40
                                                               : 64;
            const int caption = horizontal || !show_title ? 0 : lv_font_get_line_height(profile.card_label_font) + 2;
            const int available = width - padding * 2 - gutter;
            const int side = std::max(1, std::min<int>({cap, horizontal ? available / 3 : available, height - caption - padding * 2}));
            lv_obj_set_size(icon, side, side);
            lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CONTAIN);
        }
        else
#endif
            if (!plan.native())
        {
            const auto caption = horizontal ? 0 : lv_font_get_line_height(profile.card_label_font) + profile.card_pad_row;
            const lv_coord_t max_side = horizontal ? std::min<lv_coord_t>(width / 5, 40) : width - 6;
            const auto side = std::min<lv_coord_t>({64, max_side, height - caption - 6});
            lv_obj_set_size(icon, side, side);
            lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CONTAIN);
        }
        else if (profile.variant == ui::menu_profile::LayoutVariant::CompactGrid)
        {
            // Flex can make the image object shorter than its source. Scaling
            // that already-cropped object loses the source's top/bottom rows.
            // Fit the source inside its layout box instead; no bitmap copy.
            const auto icon_width = std::max<lv_coord_t>(1, lv_image_get_src_width(icon) * profile.icon_scale / 256);
            const auto icon_height = std::max<lv_coord_t>(1, lv_image_get_src_height(icon) * profile.icon_scale / 256);
            lv_obj_set_size(icon, icon_width, icon_height);
            lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CONTAIN);
        }
        else if (profile.icon_scale != 256)
        {
            const lv_coord_t icon_width = lv_image_get_src_width(icon);
            const lv_coord_t icon_height = lv_image_get_src_height(icon);
            lv_obj_set_style_transform_pivot_x(icon, icon_width / 2, 0);
            lv_obj_set_style_transform_pivot_y(icon, icon_height / 2, 0);
            lv_obj_set_style_transform_scale(icon, profile.icon_scale, 0);
        }

        if (profile.show_card_label)
        {
            if (stock_card && profile.variant != ui::menu_profile::LayoutVariant::LargeTouchGrid)
            {
                lv_obj_set_flex_grow(icon, 1);
            }
        }
        else
        {
            lv_obj_center(icon);
        }
    }
    else
    {
        MENU_LAYOUT_DIAG("createAppButton idx=%u name=%s btn=%p icon=(null) image=(null)\n",
                         static_cast<unsigned>(idx),
                         name ? name : "(null)",
                         btn);
    }

    if (show_title && name && name[0] != '\0')
    {
        lv_obj_t* label = lv_label_create(btn);
        const lv_coord_t label_width = width -
                                       (profile.variant == ui::menu_profile::LayoutVariant::LargeTouchGrid
                                            ? 16
                                            : profile.card_label_width_inset);
        const lv_coord_t line_height =
            static_cast<lv_coord_t>(lv_font_get_line_height(profile.card_label_font));
        if (horizontal)
            lv_obj_set_flex_grow(label, 1);
        else
            lv_obj_set_width(label, label_width);
        lv_obj_set_height(label, line_height);
        lv_obj_set_style_max_height(label, line_height, 0);
        lv_obj_set_style_text_align(label, horizontal ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(label, profile.card_label_font, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(0x6B4A1E), 0);
        lv_obj_set_style_text_color(label, lv_color_hex(0x6B4A1E), LV_STATE_FOCUSED);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
        if (appearance_plan)
        {
            ui::skin::mark_card(label);
            if (!horizontal)
            {
                const int meter = plan.list() && appearance_plan->launcher.meter ? 62 : 0;
                lv_obj_set_width(label, width - padding * 2 - gutter - meter - 2);
            }
        }
#endif
        lv_obj_set_style_pad_all(label, 0, 0);
        lv_label_set_long_mode(
            label,
            profile.scroll_card_label ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
        ::ui::i18n::set_label_text(label, name);
        s_menu_apps[idx].label = label;
    }

    if (idx < kMaxMenuApps)
    {
        s_menu_apps[idx].app = app;
        s_menu_apps[idx].name = name;
        s_menu_apps[idx].icon = icon;
        s_menu_apps[idx].button = btn;
        lv_obj_set_user_data(btn, &s_menu_apps[idx]);
    }

    if (icon != nullptr && app != nullptr && app->stable_id() != nullptr &&
        std::strcmp(app->stable_id(), "chat") == 0)
    {
        lv_obj_t* badge = lv_obj_create(btn);
        lv_obj_set_size(badge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(badge, lv_color_hex(0xE53935), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(badge, 0, 0);
        lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_left(badge, profile.badge_pad_h, 0);
        lv_obj_set_style_pad_right(badge, profile.badge_pad_h, 0);
        lv_obj_set_style_pad_top(badge, profile.badge_pad_v, 0);
        lv_obj_set_style_pad_bottom(badge, profile.badge_pad_v, 0);
        lv_obj_set_style_min_width(badge, profile.badge_min_size, 0);
        lv_obj_set_style_min_height(badge, profile.badge_min_size, 0);
        lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(badge, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(badge, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_move_foreground(badge);

        lv_obj_t* badge_label = lv_label_create(badge);
        lv_label_set_text(badge_label, "");
        lv_obj_set_style_text_color(badge_label, lv_color_white(), 0);
        lv_obj_set_style_text_font(badge_label, profile.badge_font, 0);
        lv_obj_center(badge_label);

        lv_obj_add_event_cb(badge, chatBadgeSizeChangedCallback, LV_EVENT_SIZE_CHANGED, icon);
        lv_obj_update_layout(btn);
        positionChatBadge(badge, icon);

        ui::status::register_chat_badge(badge, badge_label);
    }

    if (idx < kMaxMenuApps)
    {
        lv_obj_add_event_cb(btn, menuButtonFocusCallback, LV_EVENT_FOCUSED, &s_menu_apps[idx]);
        lv_obj_add_event_cb(btn, menuButtonDefocusCallback, LV_EVENT_DEFOCUSED, &s_menu_apps[idx]);
    }
    if (usesDirectionalMenuKeys())
    {
        lv_obj_add_event_cb(btn, menuButtonKeyCallback, LV_EVENT_KEY, nullptr);
    }
    lv_obj_add_event_cb(btn, menuButtonClickCallback, LV_EVENT_CLICKED, app);
    lv_group_add_obj(menu_g, btn);
}

const char* stableIdForScreenId(ui::menu::MenuScreenId screen_id)
{
    switch (screen_id)
    {
    case ui::menu::MenuScreenId::Calculator:
        return "calculator";
    case ui::menu::MenuScreenId::Geocaching:
        return "geocaching";
    case ui::menu::MenuScreenId::Chat:
        return "chat";
    case ui::menu::MenuScreenId::Contacts:
        return "contacts";
    case ui::menu::MenuScreenId::Map:
        return "map";
    case ui::menu::MenuScreenId::Gps:
        return "gps";
    case ui::menu::MenuScreenId::SkyPlot:
        return "sky_plot";
    case ui::menu::MenuScreenId::Team:
        return "team";
    case ui::menu::MenuScreenId::Tracker:
        return "tracker";
    case ui::menu::MenuScreenId::EnergySweep:
        return "energy_sweep";
    case ui::menu::MenuScreenId::Settings:
        return "settings";
    case ui::menu::MenuScreenId::WalkieTalkie:
        return "walkie_talkie";
    case ui::menu::MenuScreenId::Sstv:
        return "sstv";
    case ui::menu::MenuScreenId::Extensions:
        return "extensions";
    case ui::menu::MenuScreenId::Dashboard:
    default:
        return nullptr;
    }
}

bool appAlreadyAdded(AppScreen* app, size_t count)
{
    if (app == nullptr)
    {
        return false;
    }

    for (size_t index = 0; index < count && index < kMaxMenuApps; ++index)
    {
        if (s_menu_apps[index].app == app)
        {
            return true;
        }
    }
    return false;
}

AppScreen* findCatalogAppByStableId(const char* stable_id)
{
    if (stable_id == nullptr)
    {
        return nullptr;
    }

    const size_t app_count = ui::catalogCount(s_init_options.apps);
    for (size_t index = 0; index < app_count; ++index)
    {
        AppScreen* app = ui::catalogAt(s_init_options.apps, index);
        if (app == nullptr || app->stable_id() == nullptr)
        {
            continue;
        }
        if (std::strcmp(app->stable_id(), stable_id) == 0)
        {
            return app;
        }
    }
    return nullptr;
}

AppScreen* findCatalogAppForMenuItem(const ui::menu::MenuItem& item)
{
    AppScreen* app = findCatalogAppByStableId(stableIdForScreenId(item.screen_id));
    if (app == nullptr && item.screen_id == ui::menu::MenuScreenId::Gps)
    {
        app = findCatalogAppByStableId("map");
    }
    return app;
}

bool createAppButtonsFromUxMenu(lv_obj_t* panel)
{
    const ui::menu::MenuModel* ux_menu = s_init_options.ux_menu;
    if (ux_menu == nullptr || ux_menu->size() == 0)
    {
        return false;
    }

    size_t created_count = 0;
    for (size_t index = 0; index < ux_menu->size() && created_count < kMaxMenuApps; ++index)
    {
        const ui::menu::MenuItem& item = ux_menu->items()[index];
        if (!item.enabled)
        {
            continue;
        }

        AppScreen* app = findCatalogAppForMenuItem(item);
        if (app == nullptr || appAlreadyAdded(app, created_count))
        {
            continue;
        }

        createAppButton(panel, app, created_count);
        ++created_count;
    }

    if (created_count > 0)
    {
        const size_t app_count = ui::catalogCount(s_init_options.apps);
        for (size_t index = 0; index < app_count && created_count < kMaxMenuApps; ++index)
        {
            AppScreen* app = ui::catalogAt(s_init_options.apps, index);
            if (app == nullptr || appAlreadyAdded(app, created_count))
            {
                continue;
            }

            createAppButton(panel, app, created_count);
            ++created_count;
        }
    }

    MENU_LAYOUT_DIAG("createAppGrid ux_menu_items=%u matched_apps=%u\n",
                     static_cast<unsigned>(ux_menu->size()),
                     static_cast<unsigned>(created_count));
    return created_count > 0;
}

void createAppButtonsFromCatalog(lv_obj_t* panel)
{
    const size_t app_count = ui::catalogCount(s_init_options.apps);
    MENU_LAYOUT_DIAG("createAppGrid app_count=%u\n", static_cast<unsigned>(app_count));
    for (size_t index = 0; index < app_count && index < kMaxMenuApps; ++index)
    {
        AppScreen* app = ui::catalogAt(s_init_options.apps, index);
        createAppButton(panel, app, index);
    }
}

/** @brief Use the adaptive footer on portrait displays only. */
bool isPortraitDisplay(lv_obj_t* parent)
{
    lv_display_t* display = parent ? lv_obj_get_display(parent) : nullptr;
    return display != nullptr &&
           lv_display_get_vertical_resolution(display) >
               lv_display_get_horizontal_resolution(display);
}

BottomBarChipUi createBottomBarChip(lv_obj_t* parent,
                                    const ui::menu_profile::MenuLayoutProfile& profile,
                                    lv_color_t bg_color,
                                    const char* text,
                                    bool recolor = false)
{
    BottomBarChipUi chip{};
    chip.container = lv_obj_create(parent);
    lv_obj_set_size(chip.container, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(chip.container, bg_color, 0);
    lv_obj_set_style_bg_opa(chip.container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(chip.container, 0, 0);
    lv_obj_set_style_radius(chip.container, 10, 0);
    lv_obj_set_style_shadow_width(chip.container, 0, 0);
    const bool portrait = isPortraitDisplay(parent);
    const lv_coord_t horizontal_padding = portrait ? 0 : 8;
    lv_obj_set_style_pad_left(chip.container, horizontal_padding, 0);
    lv_obj_set_style_pad_right(chip.container, horizontal_padding, 0);
    lv_obj_set_style_pad_top(chip.container, 3, 0);
    lv_obj_set_style_pad_bottom(chip.container, 3, 0);
    lv_obj_set_style_min_height(chip.container, profile.top_bar_height - 6, 0);
    lv_obj_clear_flag(chip.container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(chip.container, LV_OBJ_FLAG_CLICKABLE);

    chip.label = lv_label_create(chip.container);
    lv_obj_set_width(chip.label, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(chip.label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(chip.label, ui::theme::text(), 0);
    lv_obj_set_style_bg_opa(chip.label, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(chip.label, 0, 0);
    lv_obj_set_style_text_font(chip.label, ::ui::fonts::localized_font(text, profile.node_id_font), 0);
    if (portrait)
    {
        lv_label_set_long_mode(chip.label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_anim_duration(chip.label, 12000, 0);
    }
    else
    {
        lv_label_set_long_mode(chip.label, LV_LABEL_LONG_CLIP);
    }
    lv_label_set_recolor(chip.label, recolor);
    lv_label_set_text(chip.label, text ? text : "");
    ::ui::i18n::log_direct_text_route("menu_bottom_chip", chip.label, text ? text : "");
    lv_obj_center(chip.label);
    return chip;
}

void sizeAdaptiveBottomBarChip(const BottomBarChipUi& chip, lv_coord_t width)
{
    if (!isPortraitDisplay(chip.container))
    {
        return;
    }

    lv_obj_set_width(chip.container, width);
    lv_obj_set_width(chip.label, LV_PCT(100));
}

lv_obj_t* createBottomBarGroup(lv_obj_t* parent)
{
    lv_obj_t* group = lv_obj_create(parent);
    lv_obj_set_size(group, LV_SIZE_CONTENT, LV_PCT(100));
    lv_obj_set_style_bg_opa(group, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(group, 0, 0);
    lv_obj_set_style_radius(group, 0, 0);
    lv_obj_set_style_shadow_width(group, 0, 0);
    lv_obj_set_style_pad_all(group, 0, 0);
    lv_obj_set_style_pad_column(group, 6, 0);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(group, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(group, LV_OBJ_FLAG_CLICKABLE);
    return group;
}

lv_obj_t* createBottomBarSpacer(lv_obj_t* parent)
{
    lv_obj_t* spacer = lv_obj_create(parent);
    lv_obj_set_size(spacer, 0, LV_PCT(100));
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(spacer, 0, 0);
    lv_obj_set_style_radius(spacer, 0, 0);
    lv_obj_set_style_shadow_width(spacer, 0, 0);
    lv_obj_set_style_pad_all(spacer, 0, 0);
    lv_obj_clear_flag(spacer, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(spacer, LV_OBJ_FLAG_CLICKABLE);
    return spacer;
}

void setBottomBarChipText(const BottomBarChipUi& chip, const char* text)
{
    if (chip.label == nullptr)
    {
        return;
    }
    lv_label_set_text(chip.label, text ? text : "");
    ::ui::i18n::log_direct_text_route("menu_bottom_chip_update", chip.label, text ? text : "");
}

std::string renderBottomHelpText(const char* text)
{
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    (void)text;
    if (ui::menu::dashboard::isFeedOpen())
        return std::string("#D6403A V# ") + ::ui::i18n::tr("Menu");
    return {};
#else
    const char* safe_text = text ? text : "";
    const size_t prefix_len = std::strlen(kBottomHelpPlainPrefix);
    if (std::strncmp(safe_text, kBottomHelpPlainPrefix, prefix_len) != 0)
    {
        return safe_text;
    }

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    // Inline LVGL recolor spans bypass the theme's label ink.
    if (ui::skin::design())
    {
        std::string plain = safe_text;
#if defined(ARDUINO_T_LORA_PAGER)
        plain += ui::menu::dashboard::isFeedOpen() ? "  V Menu" : "  V Widgets";
#endif
        return plain;
    }
#endif
    std::string rendered = kBottomHelpRichPrefix;
    rendered += safe_text + prefix_len;
#if defined(ARDUINO_T_LORA_PAGER)
    rendered += ui::menu::dashboard::isFeedOpen() ? "  #D6403A V# Menu" : "  #D6403A V# Widgets";
#endif
    return rendered;
#endif
}

#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
lv_obj_t* s_zero_footer_buttons[5]{};

void updateZeroFooter()
{
    const bool feed = ui::menu::dashboard::isFeedOpen();
    const char* labels[] = {"Chat", "Map", "Track", "Nodes", feed ? "Menu" : "Widgets"};
    for (unsigned index = 0; index < 5; ++index)
    {
        auto* button = s_zero_footer_buttons[index];
        if (!button) continue;
        if (feed && index < 4) lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_clear_flag(button, LV_OBJ_FLAG_HIDDEN);
        if (auto* caption = ::ui::support::item_caption(button)) ::ui::i18n::set_label_text(caption, labels[index]);
    }
}

void zeroFooterClicked(lv_event_t* event)
{
    const auto slot = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (slot == 4)
    {
        (void)ui::menu::dashboard::handleKey('v');
        updateZeroFooter();
        return;
    }
    if (ui::menu::dashboard::isFeedOpen()) return;
    const char* applications[] = {"chat", "map", "tracker", "contacts"};
    if (slot < 4) (void)ui::menu_layout::launchAppByStableId(applications[slot]);
}
#endif

void setBottomBarHelpText(const char* text)
{
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    (void)text;
    updateZeroFooter();
#else
#if defined(ARDUINO_T_LORA_PAGER)
    platform::ui::PsramUiLease memory;
#endif
    const std::string rendered = renderBottomHelpText(text);
    setBottomBarChipText(s_bottom_help_chip, rendered.c_str());
#endif
}

void setBottomBarChipVisible(const BottomBarChipUi& chip, bool visible)
{
    if (chip.container == nullptr)
    {
        return;
    }

    if (visible)
    {
        lv_obj_clear_flag(chip.container, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(chip.container, LV_OBJ_FLAG_HIDDEN);
    }
}

void createPanels()
{
    main_screen = lv_tileview_create(lv_screen_active());
    lv_obj_align(main_screen, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_size(main_screen, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(main_screen, ui::theme::page_bg(), 0);
    lv_obj_set_style_bg_opa(main_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(main_screen, 0, 0);
    lv_obj_set_style_radius(main_screen, 0, 0);
    lv_obj_set_style_shadow_width(main_screen, 0, 0);
    lv_obj_set_style_pad_all(main_screen, 0, 0);

    s_menu_panel = lv_tileview_add_tile(main_screen, 0, 0, LV_DIR_HOR);
    lv_obj_set_style_bg_color(s_menu_panel, ui::theme::page_bg(), 0);
    lv_obj_set_style_bg_opa(s_menu_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_menu_panel, 0, 0);
    lv_obj_set_style_radius(s_menu_panel, 0, 0);
    lv_obj_set_style_shadow_width(s_menu_panel, 0, 0);
    lv_obj_set_style_pad_all(s_menu_panel, 0, 0);

    s_app_panel = lv_tileview_add_tile(main_screen, 0, 1, LV_DIR_HOR);
    mark_app_panel(s_app_panel);
    if (s_app_panel)
    {
        lv_obj_set_style_bg_color(s_app_panel, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(s_app_panel, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_app_panel, 0, 0);
        lv_obj_set_style_radius(s_app_panel, 0, 0);
        lv_obj_set_style_shadow_width(s_app_panel, 0, 0);
        lv_obj_set_style_pad_all(s_app_panel, 0, 0);
    }

    lv_obj_set_scrollbar_mode(main_screen, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(main_screen, LV_OBJ_FLAG_SCROLLABLE);
}

void createAppGrid()
{
    const auto& profile = ui::menu_profile::current();
    const auto plan = ui::skin::layout(ui::skin::Route::Dashboard);
    static lv_style_t frameless_style;
    static bool frameless_style_initialized = false;
    if (!frameless_style_initialized)
    {
        lv_style_init(&frameless_style);
        lv_style_set_radius(&frameless_style, 0);
        lv_style_set_border_width(&frameless_style, 0);
        lv_style_set_bg_opa(&frameless_style, LV_OPA_TRANSP);
        lv_style_set_shadow_width(&frameless_style, 0);
        frameless_style_initialized = true;
    }

    lv_obj_t* panel = lv_obj_create(s_menu_panel);
    s_grid_panel = panel;
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
    lv_coord_t panel_width = lv_pct(100);
    if (profile.max_columns > 0)
    {
        panel_width = static_cast<lv_coord_t>(
            profile.grid_pad_left +
            profile.grid_pad_right +
            (profile.card_width * profile.max_columns) +
            (profile.grid_pad_column * (profile.max_columns - 1)));
    }
    lv_coord_t grid_top = profile.grid_top_offset;
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    const auto* appearance_plan = ui::skin::design();
    const auto band = appearance::rail_band(appearance_plan);
    if (appearance_plan && profile.max_columns)
    {
        const auto dock = appearance_plan->launcher.dashboard;
        const auto screen = lv_display_get_horizontal_resolution(nullptr);
        const bool right = dock == 2 || (dock == 0 && std::strcmp(profile.name, "t_display_p4") == 0);
        if (!right || screen - panel_width < 304) panel_width = lv_pct(100);
    }
#endif
    lv_coord_t grid_pad_vertical = 0;
    lv_coord_t bottom_extra = 0;
    lv_obj_set_size(panel, panel_width, LV_PCT(profile.grid_height_pct));
    if (!plan.native())
    {
        // The P4 dock owns the rest of the width. The grid only divides its
        // assigned viewport, leaving both fixed bars and swipe handling intact.
        grid_top = profile.variant == ui::menu_profile::LayoutVariant::CompactGrid ? profile.top_bar_height : profile.grid_top_offset;
        const auto bottom = profile.show_node_id ? profile.top_bar_height : 0;
        const auto viewport = lv_display_get_vertical_resolution(nullptr) - grid_top - bottom;
        lv_obj_set_height(panel, viewport);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
        if (band.height)
        {
            grid_top = band.top;
            lv_obj_set_height(panel, band.height);
        }
#endif
        const auto remainder = (viewport - (plan.rows() - 1) * plan.gap()) % plan.rows();
        grid_pad_vertical = remainder / 2;
        bottom_extra = remainder % 2;
    }
    else if (profile.variant == ui::menu_profile::LayoutVariant::CompactGrid)
    {
        const lv_coord_t screen_height = lv_display_get_vertical_resolution(nullptr);
        const lv_coord_t available = screen_height - 2 * profile.grid_top_offset;
        const lv_coord_t rows = std::max<lv_coord_t>(1, (available + profile.grid_pad_row) /
                                                            (profile.card_height + profile.grid_pad_row));
        const lv_coord_t height = rows * profile.card_height + (rows - 1) * profile.grid_pad_row;
        // The viewport ends at the fixed bars. Centering a smaller viewport
        // clips moving icons in empty space before they reach either bar.
        const lv_coord_t bottom_bar = profile.show_node_id ? profile.top_bar_height : 0;
        const lv_coord_t viewport_height = std::max<lv_coord_t>(1, screen_height - profile.top_bar_height - bottom_bar);
        lv_obj_set_height(panel, viewport_height);
        grid_top = profile.top_bar_height;
        grid_pad_vertical = std::max<lv_coord_t>(0, (viewport_height - height) / 2);
    }
    lv_obj_set_style_pad_row(panel, plan.native() ? profile.grid_pad_row : plan.gap(), 0);
    lv_obj_set_style_pad_column(panel, plan.native() ? profile.grid_pad_column : plan.gap(), 0);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    if (appearance_plan && !plan.native())
        lv_obj_set_style_pad_column(panel, appearance::gap(plan, appearance_plan->launcher), 0);
#endif
    lv_obj_set_style_pad_top(panel, grid_pad_vertical, 0);
    lv_obj_set_style_pad_bottom(panel, grid_pad_vertical + bottom_extra, 0);
    lv_obj_set_style_pad_left(panel, profile.grid_pad_left, 0);
    lv_obj_set_style_pad_right(panel, profile.grid_pad_right, 0);
    lv_obj_set_scroll_dir(panel, profile.vertical_scroll ? LV_DIR_VER : LV_DIR_HOR);
    if (profile.wrap_grid)
    {
        if (profile.grid_anchor_top_left || profile.variant == ui::menu_profile::LayoutVariant::CompactGrid)
        {
            lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        }
        else
        {
            lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
        }
    }
    else
    {
        lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    }
    if (profile.snap_center)
    {
        lv_obj_set_scroll_snap_x(panel, LV_SCROLL_SNAP_CENTER);
    }
    lv_obj_set_flex_flow(panel, profile.wrap_grid ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_ROW);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    if (plan.rail())
    {
        lv_obj_set_scroll_dir(panel, LV_DIR_HOR);
        lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    else if (plan.pages())
    {
        lv_obj_set_scroll_snap_y(panel, LV_SCROLL_SNAP_START);
        lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLL_ONE);
    }
#endif
    if (profile.grid_anchor_top_left)
    {
        lv_obj_align(panel, LV_ALIGN_TOP_LEFT, 0, grid_top);
    }
    else
    {
        lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, grid_top);
    }
    lv_obj_add_style(panel, &frameless_style, 0);

    lv_obj_update_layout(panel);
    const auto tracks = gridTracks(profile, lv_obj_get_width(panel), plan);
    lv_obj_set_style_pad_left(panel, tracks.pad_left, 0);
    lv_obj_set_style_pad_right(panel, tracks.pad_right, 0);

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    if (appearance_plan && !plan.native())
    {
        lv_obj_add_event_cb(
            panel, [](lv_event_t* event)
            {
                const auto code = lv_event_get_code(event);
                if (code == LV_EVENT_DRAW_POST) appearance::draw(event, s_menu_apps, menu_g, s_desc_label);
                else if (code == LV_EVENT_SCROLL_END) appearance::settle(lv_event_get_current_target_obj(event), menu_g); },
            plan.rail() || plan.list() || plan.pages() ? LV_EVENT_ALL : LV_EVENT_DRAW_POST, nullptr);
    }
    else
#endif
        if (!plan.native() && plan.columns() <= 2)
    {
        // One cursor per grid. Draw at the live focused button so scrolling,
        // localization and a changed app catalogue need no per-item prompt.
        lv_obj_add_event_cb(
            panel, [](lv_event_t* event)
            {
                auto* target = lv_event_get_target_obj(event);
                auto* focused = menu_g ? lv_group_get_focused(menu_g) : nullptr;
                if (!focused || lv_obj_get_parent(focused) != target) return;
                lv_area_t card{};
                lv_obj_get_coords(focused, &card);
                const int middle = (card.y1 + card.y2) / 2;
                lv_draw_line_dsc_t line;
                lv_draw_line_dsc_init(&line);
                lv_obj_init_draw_line_dsc(target, LV_PART_MAIN, &line);
                line.width = 2;
                line.p1.x = card.x1 + 4;
                line.p1.y = middle - 4;
                line.p2.x = card.x1 + 8;
                line.p2.y = middle;
                lv_draw_line(lv_event_get_layer(event), &line);
                line.p1.y = middle + 4;
                lv_draw_line(lv_event_get_layer(event), &line); },
            LV_EVENT_DRAW_POST, nullptr);
    }

    if (!createAppButtonsFromUxMenu(panel))
    {
        createAppButtonsFromCatalog(panel);
    }

    s_desc_label = lv_label_create(s_menu_panel);
    if (!profile.show_desc_label)
    {
        lv_obj_add_flag(s_desc_label, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_width(s_desc_label, LV_PCT(100));
    const lv_coord_t desc_offset = profile.desc_offset - (profile.show_node_id ? profile.top_bar_height : 0);
    lv_obj_align(s_desc_label, LV_ALIGN_BOTTOM_MID, 0, desc_offset);
    lv_obj_set_style_text_align(s_desc_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_desc_label, ui::theme::text(), 0);
    lv_obj_set_style_text_font(s_desc_label, profile.desc_font, 0);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    if (band.height)
    {
        lv_obj_remove_flag(s_desc_label, LV_OBJ_FLAG_HIDDEN);
        ui::skin::style_surface(s_desc_label, appearance_plan->panel);
        lv_obj_set_style_pad_hor(s_desc_label, 20, 0);
        lv_obj_set_style_pad_ver(s_desc_label, 4, 0);
        lv_obj_align(s_desc_label, LV_ALIGN_TOP_MID, 0, band.title);
        lv_obj_add_event_cb(s_desc_label, appearance::title_arrows, LV_EVENT_DRAW_POST, panel);
        lv_obj_add_event_cb(
            panel, [](lv_event_t* event)
            { lv_obj_invalidate(static_cast<lv_obj_t*>(lv_event_get_user_data(event))); },
            LV_EVENT_SCROLL_END, s_desc_label);
    }
#endif

#if !defined(ARDUINO_T_WATCH_S3)
    s_bottom_bar = lv_obj_create(s_menu_panel);
    lv_obj_set_size(s_bottom_bar, LV_PCT(100), profile.top_bar_height);
    lv_obj_set_style_bg_color(s_bottom_bar, ui::theme::surface_alt(), 0);
    lv_obj_set_style_bg_opa(s_bottom_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_bottom_bar, 0, 0);
    lv_obj_set_style_radius(s_bottom_bar, 0, 0);
    lv_obj_set_style_shadow_width(s_bottom_bar, 0, 0);
    lv_obj_set_style_pad_left(s_bottom_bar, profile.top_bar_side_inset, 0);
    lv_obj_set_style_pad_right(s_bottom_bar, profile.top_bar_side_inset, 0);
    lv_obj_set_style_pad_top(s_bottom_bar, 0, 0);
    lv_obj_set_style_pad_bottom(s_bottom_bar, 0, 0);
    lv_obj_set_style_pad_column(s_bottom_bar, 0, 0);
    lv_obj_set_flex_flow(s_bottom_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_bottom_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(s_bottom_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(s_bottom_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_bottom_bar, LV_OBJ_FLAG_CLICKABLE);
#if (defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)) && !defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    if (band.height) lv_obj_add_flag(s_bottom_bar, LV_OBJ_FLAG_HIDDEN);
#endif
    if (!profile.show_node_id)
    {
        lv_obj_add_flag(s_bottom_bar, LV_OBJ_FLAG_HIDDEN);
    }

    s_bottom_bar_left = createBottomBarGroup(s_bottom_bar);
    s_bottom_bar_right = nullptr;
    s_bottom_node_chip = {};
    s_bottom_help_chip = {};
    s_bottom_ram_chip = {};
    s_bottom_psram_chip = {};
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    ::ui::input::cardputer::softkeys::install_row(s_bottom_bar);
    const char* labels[] = {"Chat", "Map", "Track", "Nodes", "Widgets"};
    for (unsigned slot = 0; slot < 5; ++slot)
    {
        auto* button = ::ui::components::bottom_bar::add_button(
            s_bottom_bar, labels[slot], zeroFooterClicked, reinterpret_cast<void*>(static_cast<uintptr_t>(slot)));
        s_zero_footer_buttons[slot] = button;
        if (slot == 4)
        {
            // Keep launcher focus on its app icon so V and directional keys
            // still reach menuButtonKeyCallback after returning from Widgets.
            lv_group_remove_obj(button);
            lv_obj_remove_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        }
        lv_obj_set_style_text_font(button, profile.node_id_font, LV_PART_MAIN);
        if (auto* caption = ::ui::support::item_caption(button)) lv_obj_set_style_text_font(caption, profile.node_id_font, LV_PART_MAIN);
    }
    updateZeroFooter();
#else
    s_bottom_node_chip = createBottomBarChip(s_bottom_bar_left, profile, lv_color_hex(0xF1B75A), "-");
#if defined(TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS)
    // Keep mouse controls on the same launcher key path without stealing the
    // selected application's keyboard focus on mouse press.
    const struct
    {
        uint32_t key;
        const char* label;
    } actions[] = {{LV_KEY_UP, LV_SYMBOL_UP}, {LV_KEY_LEFT, LV_SYMBOL_LEFT}, {LV_KEY_DOWN, LV_SYMBOL_DOWN}, {LV_KEY_RIGHT, LV_SYMBOL_RIGHT}, {LV_KEY_ENTER, "Enter Open"}, {'h', "H Help"}};
    for (const auto& action : actions)
    {
        auto* button = ::ui::components::bottom_bar::add_button(
            s_bottom_bar, action.label, [](lv_event_t* event)
            {
                const auto key = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
                if (key == 'h')
                    (void)ui::menu_runtime::handleShortcutKey('h', 1);
                else if (menu_g)
                {
                    if (key == LV_KEY_ENTER)
                    {
                        if (auto* focused = lv_group_get_focused(menu_g))
                            lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
                    }
                    else lv_group_send_data(menu_g, key);
                } },
            reinterpret_cast<void*>(static_cast<uintptr_t>(action.key)));
        lv_group_remove_obj(button);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    }
#endif
    if (showBottomHelpShortcut())
    {
        const std::string help_text = renderBottomHelpText(kBottomHelpPlainPrefix);
        s_bottom_help_chip =
            createBottomBarChip(s_bottom_bar_left, profile, lv_color_hex(0xFAF0D8), help_text.c_str(), true);
    }
    if (profile.show_memory_stats)
    {
        lv_obj_t* spacer = createBottomBarSpacer(s_bottom_bar);
        s_bottom_bar_right = createBottomBarGroup(s_bottom_bar);
        if (isPortraitDisplay(s_bottom_bar))
        {
            lv_obj_add_flag(spacer, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_width(s_bottom_bar_left, 0);
            lv_obj_set_flex_grow(s_bottom_bar_left, 1);
            lv_obj_set_width(s_bottom_bar_right, 0);
            lv_obj_set_flex_grow(s_bottom_bar_right, 2);
            lv_obj_set_style_pad_column(s_bottom_bar_right, 0, 0);
        }
        s_bottom_ram_chip = createBottomBarChip(s_bottom_bar_right, profile, lv_color_hex(0xCFE4FF), "--/--");
        s_bottom_psram_chip = createBottomBarChip(s_bottom_bar_right, profile, lv_color_hex(0xD4F0D2), "--/--");
        sizeAdaptiveBottomBarChip(s_bottom_ram_chip, LV_PCT(50));
        sizeAdaptiveBottomBarChip(s_bottom_psram_chip, LV_PCT(50));
    }
    sizeAdaptiveBottomBarChip(s_bottom_node_chip, LV_PCT(100));

    char node_id_buf[24];
    const uint32_t self_id = s_init_options.messaging ? s_init_options.messaging->getSelfNodeId() : 0;
    if (self_id != 0)
    {
        std::snprintf(node_id_buf, sizeof(node_id_buf), "!%08lX", static_cast<unsigned long>(self_id));
    }
    else
    {
        std::snprintf(node_id_buf, sizeof(node_id_buf), "-");
    }
    setBottomBarChipText(s_bottom_node_chip, node_id_buf);
#endif
#endif

    lv_label_set_long_mode(s_desc_label, LV_LABEL_LONG_SCROLL_CIRCULAR);

#if LVGL_VERSION_MAJOR == 9
    s_name_change_id = lv_event_register_id();
    lv_obj_add_event_cb(s_desc_label, menuNameLabelEventCallback, static_cast<lv_event_code_t>(s_name_change_id), nullptr);
#endif

    ensureMenuFocus();
    syncFocusedDescLabel();
    lv_obj_update_snap(panel, LV_ANIM_ON);
}

} // namespace

bool hasPendingLaunch()
{
    return s_pending_app_launch != nullptr;
}

bool cancelPendingLaunch(AppScreen* app)
{
    if (!s_pending_app_launch || (app && app != s_pending_app_launch)) return false;
    lv_async_call_cancel(enterPendingApp, s_pending_app_launch);
    s_pending_app_launch = nullptr;
    return true;
}

void init(const InitOptions& options)
{
    cancelPendingLaunch();
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::InitOptions text_options{};
    text_options.apps = options.apps;
    text_options.set_menu_visible = setMenuVisible;
    ui::tdeck_pro::text_shell::init(text_options);
    return;
#endif

    s_init_options = options;
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    // The panel enumerates the visible catalogue. Clear any stale tail
    // when the launcher is rebuilt with fewer apps.
    for (auto& item : s_menu_apps) item = {};
    s_desc_label = nullptr;
#endif

#if defined(ARDUINO_T_DECK) || defined(ARDUINO_T_LORA_PAGER) || defined(ARDUINO_WIO_TRACKER_L2) || defined(TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4)
    // The unified grid's additional labels belong to external memory too.
    platform::ui::PsramUiLease menu_memory;
#endif

    menu_g = lv_group_create();
    app_g = lv_group_create();
    set_default_group(menu_g);

    createPanels();
    createAppGrid();
    ui::menu::dashboard::init(s_menu_panel, s_grid_panel, s_init_options);
}

lv_obj_t* menuPanel()
{
#if defined(ARDUINO_T_DECK_PRO)
    return ui::tdeck_pro::text_shell::menu_panel();
#endif

    return s_menu_panel;
}

bool launchAppByStableId(const char* stable_id)
{
#if defined(ARDUINO_T_DECK_PRO)
    return ui::tdeck_pro::text_shell::launch_app_by_stable_id(stable_id);
#endif

    if (stable_id == nullptr || stable_id[0] == '\0' || s_app_panel == nullptr ||
        !lv_obj_is_valid(s_app_panel))
    {
        return false;
    }

    const size_t app_count = ui::catalogCount(s_init_options.apps);
    for (size_t index = 0; index < app_count; ++index)
    {
        AppScreen* const app = ui::catalogAt(s_init_options.apps, index);
        if (app == nullptr || app->stable_id() == nullptr ||
            std::strcmp(app->stable_id(), stable_id) != 0)
        {
            continue;
        }
        if (app->launch_mode() != ui::AppLaunchMode::Screen)
        {
            return false;
        }

        set_default_group(nullptr);
        // Release widget subscriptions before the app attaches to a service.
        menuHidden();
        ui_switch_to_app(app, s_app_panel);
        return ui_get_active_app() == app;
    }
    return false;
}

void bringContentToFront()
{
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::bring_content_to_front();
    return;
#endif

    if (s_grid_panel != nullptr)
    {
        lv_obj_move_foreground(s_grid_panel);
    }
    if (s_desc_label != nullptr)
    {
        lv_obj_move_foreground(s_desc_label);
    }
    if (s_bottom_bar != nullptr)
    {
        lv_obj_move_foreground(s_bottom_bar);
    }
    ui::menu::dashboard::bringToFront();
}

void refresh_localized_text()
{
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::refresh_localized_text();
    return;
#endif

    const char* locale = ::ui::i18n::current_locale_id();
    const std::string locale_key = locale ? locale : "";
    const bool locale_changed = locale_key != s_last_refresh_locale;
    bool any_changed = locale_changed;

    for (auto& item : s_menu_apps)
    {
        if (item.app == nullptr)
        {
            continue;
        }

        const char* current_name = item.app->name();
        item.name = current_name;
        if (item.label != nullptr)
        {
            const char* existing = lv_label_get_text(item.label);
            const bool label_changed =
                existing == nullptr ||
                current_name == nullptr ||
                std::strcmp(existing, current_name) != 0;
            if (locale_changed || label_changed)
            {
                ::ui::i18n::set_label_text(item.label, current_name);
                any_changed = true;
            }
        }
    }

    if (s_desc_label != nullptr && menu_g != nullptr)
    {
        lv_obj_t* focused = lv_group_get_focused(menu_g);
        const int index = findMenuButtonIndex(focused);
        if (index >= 0 && static_cast<size_t>(index) < kMaxMenuApps)
        {
            const char* desc = s_menu_apps[index].name ? s_menu_apps[index].name : "";
            const char* existing = lv_label_get_text(s_desc_label);
            const bool label_changed = existing == nullptr || std::strcmp(existing, desc) != 0;
            if (locale_changed || label_changed)
            {
                ::ui::i18n::set_label_text(s_desc_label, desc);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
                appearance::focus_changed(focused);
#endif
                any_changed = true;
            }
        }
    }

    if (locale_changed)
    {
        ui::menu::dashboard::refresh_localized_text();
    }
    if (any_changed)
    {
        std::printf("[UI][Lifecycle] menu localized_refresh locale=%s locale_changed=%d\n",
                    locale_key.empty() ? "<none>" : locale_key.c_str(),
                    locale_changed ? 1 : 0);
    }
    s_last_refresh_locale = locale_key;
}

void set_bottom_bar_node_text(const char* text)
{
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::set_node_text(text);
    return;
#endif

    setBottomBarChipText(s_bottom_node_chip, text);
}

void set_bottom_bar_help_text(const char* text)
{
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::set_help_text(text);
    return;
#endif

    setBottomBarHelpText(text);
}

void set_bottom_bar_ram_text(const char* text)
{
#if defined(ARDUINO_T_DECK_PRO)
    (void)text;
    return;
#endif

    setBottomBarChipText(s_bottom_ram_chip, text);
}

void set_bottom_bar_psram_text(const char* text)
{
#if defined(ARDUINO_T_DECK_PRO)
    (void)text;
    return;
#endif

    setBottomBarChipText(s_bottom_psram_chip, text);
}

void set_bottom_bar_psram_visible(bool visible)
{
#if defined(ARDUINO_T_DECK_PRO)
    (void)visible;
    return;
#endif

    setBottomBarChipVisible(s_bottom_psram_chip, visible);
}

void setMenuVisible(bool visible)
{
    if (visible) cancelPendingLaunch();
#if defined(ARDUINO_T_DECK_PRO)
    ui::tdeck_pro::text_shell::set_visible(visible);
    ui::menu_runtime::setMenuActive(visible);
    ui::status::set_menu_active(visible);
    return;
#endif

    if (s_menu_panel != nullptr)
    {
        const bool was_visible = !lv_obj_has_flag(s_menu_panel, LV_OBJ_FLAG_HIDDEN);
        if (was_visible != visible)
        {
            std::printf("[UI][Lifecycle] menu visible=%d previous=%d\n",
                        visible ? 1 : 0,
                        was_visible ? 1 : 0);
        }
        if (visible)
        {
            lv_obj_clear_flag(s_menu_panel, LV_OBJ_FLAG_HIDDEN);
            ensureMenuFocus();
        }
        else
        {
            lv_obj_add_flag(s_menu_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }

    ui::menu_runtime::setMenuActive(visible);
    ui::status::set_menu_active(visible);
    ui::menu::dashboard::setActive(visible);
}

} // namespace menu_layout
} // namespace ui
