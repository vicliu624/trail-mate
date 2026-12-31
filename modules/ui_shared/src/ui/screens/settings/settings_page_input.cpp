/**
 * @file settings_page_input.cpp
 * @brief Settings input handling
 */

#include "ui/screens/settings/settings_page_input.h"

#include "ui/components/page_navigation.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/settings/settings_page_components.h"
#include "ui/screens/settings/settings_state.h"
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
#include "ui/theme/design_style.h"
#endif
#include "ui/theme/layout.h"
#include <algorithm>

namespace settings
{
namespace ui
{
namespace input
{
namespace
{

using Adapter = ::ui::components::page_navigation::Adapter;

static ::ui::components::page_navigation::Controller s_controller{};

enum class FilterMode : uint8_t
{
    Standard,
    Switcher,
    Tabs,
    Commands
};

static FilterMode filter_mode()
{
    return FilterMode(::ui::skin::layout(::ui::skin::Route::SettingsFilters).interaction());
}

static constexpr bool use_touch_first_settings_mode()
{
#if defined(ARDUINO_T_DECK)
    return true;
#else
    return false;
#endif
}

static lv_obj_t* get_key_target(void* /*ctx*/)
{
    return g_state.root ? g_state.root : g_state.list_panel;
}

static lv_obj_t* get_top_back_button(void* /*ctx*/)
{
    return g_state.top_bar.back_btn;
}

static size_t get_filter_count(void* /*ctx*/)
{
    return g_state.filter_count;
}

static lv_obj_t* get_filter_button(void* /*ctx*/, size_t index)
{
    return (index < g_state.filter_count) ? g_state.filter_buttons[index] : nullptr;
}

static int get_preferred_filter_index(void* /*ctx*/)
{
    return g_state.current_category;
}

static size_t get_list_count(void* /*ctx*/)
{
    return g_state.item_count;
}

static lv_obj_t* get_list_button(void* /*ctx*/, size_t index)
{
    return (index < g_state.item_count) ? g_state.item_widgets[index].btn : nullptr;
}

static int get_preferred_list_index(void* /*ctx*/)
{
    if ((filter_mode() != FilterMode::Tabs && filter_mode() != FilterMode::Switcher) ||
        g_state.current_category < 0) return -1;
    // Filter buttons have the page lifetime. Their stored option identifies
    // the catalog entry, never a possibly stale row or a filtered ordinal.
    const auto* saved = lv_obj_get_user_data(g_state.filter_buttons[g_state.current_category]);
    if (saved)
    {
        for (size_t i = 0; i < g_state.item_count; ++i)
            if (g_state.item_widgets[i].def == saved) return static_cast<int>(i);
    }
    return -1;
}

static lv_obj_t* get_list_back_button(void* /*ctx*/)
{
    return g_state.list_back_btn;
}

static bool handle_filter_activate(void* /*ctx*/, lv_obj_t* filter_button)
{
    return settings::ui::components::activate_filter_button(filter_button);
}

static bool handle_list_activate(void* /*ctx*/, lv_obj_t* list_button)
{
    return settings::ui::components::activate_list_button(list_button);
}

static bool handle_list_back_activate(void* /*ctx*/, lv_obj_t* back_button)
{
    return settings::ui::components::activate_list_back_button(back_button);
}

static lv_obj_t* category_at(int ordinal)
{
    for (size_t i = 0; i < g_state.filter_count; ++i)
    {
        auto* item = g_state.filter_buttons[i];
        if (!item || lv_obj_has_flag(item, LV_OBJ_FLAG_HIDDEN) || lv_obj_has_state(item, LV_STATE_DISABLED)) continue;
        if (ordinal-- == 0) return item;
    }
    return nullptr;
}

static void category_key(lv_event_t* event)
{
    if (!s_controller.menu().is_open() || g_state.modal_root) return;
    auto* button = lv_event_get_target_obj(event);
    if (button != lv_event_get_current_target_obj(event)) return;
    const auto mode = filter_mode();
    const auto key = lv_event_get_key(event);
    const bool direct = mode == FilterMode::Commands && key >= '1' && key <= '9';
    const bool vertical = key == LV_KEY_UP || key == LV_KEY_DOWN;
    if (!direct && !(vertical && mode == FilterMode::Tabs) && key != LV_KEY_LEFT && key != LV_KEY_RIGHT) return;
    int index = 0;
    while (auto* item = category_at(index))
    {
        if (item == button) break;
        ++index;
    }
    const int step = vertical ? 2 : 1;
    const bool previous = key == LV_KEY_LEFT || key == LV_KEY_UP;
    auto* next = category_at(direct ? static_cast<int>(key - '1') : index + (previous ? -step : step));
    if (!next && vertical) return; // Preserve access to the toolbar and Back at either edge.
    lv_event_stop_bubbling(event);
    lv_event_stop_processing(event);
    if (!next) return;
    lv_group_focus_obj(next);
    lv_obj_scroll_to_view(next, LV_ANIM_OFF);
    if (direct) lv_obj_send_event(next, LV_EVENT_CLICKED, nullptr);
}

static void category_accepted(lv_event_t*)
{
    // Only an actual category click (including Enter) commits a preview.
    lv_obj_set_user_data(g_state.filter_panel, nullptr);
}

static void snap_switcher(lv_event_t* event)
{
    auto* device = lv_indev_active();
    if (!device || lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER || !s_controller.menu().is_open()) return;
    auto* panel = lv_event_get_current_target_obj(event);
    if (panel != lv_event_get_target_obj(event)) return;
    auto* first = category_at(0);
    if (!first) return;
    const int pitch = lv_obj_get_width(first) + lv_obj_get_style_pad_column(panel, LV_PART_MAIN);
    const int x = lv_obj_get_scroll_x(panel);
    const int right = lv_obj_get_scroll_right(panel);
    if (pitch <= 0 || x <= 0 || right <= 0) return;
    const int nearest = std::min(x + right, (x + pitch / 2) / pitch * pitch);
    if (nearest != x) lv_obj_scroll_to_x(panel, nearest, LV_ANIM_OFF);
}

static void set_category_backdrop(lv_obj_t* panel, const lv_area_t& content, int width, int count)
{
    if (width <= 0 || g_state.current_category < 0 || !g_state.item_count) return;
    auto* category = g_state.filter_buttons[g_state.current_category];
    const auto* saved = lv_obj_get_user_data(category);
    const auto* option = g_state.item_widgets[0].def;
    for (size_t i = 0; i < g_state.item_count; ++i)
        if (g_state.item_widgets[i].def == saved) option = g_state.item_widgets[i].def;
    if (!option) return;

    // The existing outside-click layer owns this caption. Show only names,
    // never copy an edited value or password into the chooser.
    auto* caption = lv_label_create(lv_obj_get_parent(panel));
    lv_obj_remove_flag(caption, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_background(caption);
    lv_obj_set_width(caption, width);
    lv_obj_set_style_text_font(caption, width < 136 ? ::ui::page_profile::resolve_caption_font() : &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_hor(caption, 5, 0);
    lv_obj_set_style_bg_opa(caption, LV_OPA_COVER, 0);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    ::ui::skin::mark_header(caption);
#endif
    lv_label_set_text_fmt(caption, LV_SYMBOL_SETTINGS "  %s\n%s\n\n1-%d  %s\nEsc  %s",
                          lv_label_get_text(lv_obj_get_child_by_type(category, 0, &lv_label_class)), ::ui::i18n::tr(option->label), count,
                          ::ui::i18n::tr("Select"), ::ui::i18n::tr("Back"));
    lv_obj_update_layout(caption);
    const int height = lv_area_get_height(&content);
    const int inset = std::max(0, (height - lv_obj_get_height(caption)) / 2);
    lv_obj_set_style_pad_top(caption, inset, 0);
    lv_obj_set_height(caption, height);
    lv_obj_set_pos(caption, content.x1, content.y1);
}

static void category_changed(void*, bool open)
{
    const auto mode = filter_mode();
    auto* panel = g_state.filter_panel;
    auto* anchor = s_controller.menu().button();
    if (mode == FilterMode::Standard || !panel || !anchor) return;
    if (g_state.list_panel) lv_obj_invalidate(g_state.list_panel);
    if (!open)
    {
        auto* saved = static_cast<lv_obj_t*>(lv_obj_get_user_data(panel));
        lv_obj_set_user_data(panel, nullptr);
        if (mode == FilterMode::Switcher && saved && g_state.current_category >= 0 &&
            saved != g_state.filter_buttons[g_state.current_category] &&
            settings::ui::components::activate_filter_button(saved))
        {
            // Refresh may temporarily focus Back as the preview rows are
            // destroyed. Resolve the saved option against the rebuilt list.
            s_controller.focus_content();
            if (auto* row = lv_group_get_focused(s_controller.group())) lv_obj_scroll_to_view(row, LV_ANIM_OFF);
        }
        return;
    }

    // Only change placement after Menu has installed the real dismiss layer,
    // prepared Back/M dispatch and measured the translated captions.
    lv_area_t content{}, root{};
    lv_obj_get_coords(g_state.content, &content);
    lv_obj_get_coords(g_state.root, &root);
    const bool strip = mode == FilterMode::Switcher;
    const bool tiles = mode == FilterMode::Tabs;
    int count = 0;
    while (category_at(count)) ++count;
    const int full = lv_area_get_width(&content);
    int width = full;
    if (mode == FilterMode::Commands)
    {
        lv_area_t button{};
        lv_obj_get_coords(anchor, &button);
        width = std::min(width, std::max(152, width / 2));
        const bool right = button.x1 - root.x1 > lv_area_get_width(&root) / 2;
        lv_area_t context = content;
        context.x1 += (right ? 0 : width) - root.x1;
        context.y1 -= root.y1;
        context.y2 -= root.y1;
        set_category_backdrop(panel, context, full - width, count);
        if (right) content.x1 = content.x2 - width + 1;
    }
    if (strip && g_state.current_category >= 0)
        lv_obj_set_user_data(panel, g_state.filter_buttons[g_state.current_category]);
    int top = content.y1;
    if (strip)
    {
        // Start on a row boundary so an inline strip never cuts a value.
        top = std::max<int>(top, content.y2 - 45);
        for (size_t i = 0; i < g_state.item_count; ++i)
        {
            lv_area_t row{};
            lv_obj_get_coords(g_state.item_widgets[i].btn, &row);
            if (row.y1 <= top && row.y2 >= top) top = std::max<int>(content.y1, row.y1 - 1);
        }
    }
    const int room = content.y2 - top + 1;
    lv_obj_set_style_max_width(panel, width, 0);
    lv_obj_set_style_max_height(panel, room, 0);
    lv_obj_set_size(panel, width, room);
    lv_obj_set_pos(panel, content.x1 - root.x1, top - root.y1);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_pad_all(panel, 2, 0);
    lv_obj_set_style_pad_column(panel, 2, 0);
    lv_obj_set_flex_flow(panel, strip ? LV_FLEX_FLOW_ROW : (tiles ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_COLUMN));
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(panel, strip ? LV_DIR_HOR : LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
    ::ui::skin::mark_input_panel(panel);
#endif
    const int rows = strip ? 1 : std::max(1, tiles ? (count + 1) / 2 : count);
    const int columns = strip ? std::max(1, std::min(count, (width - 2) / 96)) : (tiles ? 2 : 1);
    const int height = std::max(22, (room - 2) / rows - 2);
    for (int i = 0; i < count; ++i)
    {
        auto* item = category_at(i);
        lv_obj_set_size(item, (width - 2) / columns - 2, height);
        lv_obj_set_style_pad_left(item, strip || tiles ? 4 : 24, 0);
        lv_obj_set_style_pad_right(item, 4, 0);
        auto* label = lv_obj_get_child_by_type(item, 0, &lv_label_class);
        lv_obj_set_style_text_align(label, strip || tiles ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
        const bool current = g_state.current_category >= 0 && item == g_state.filter_buttons[g_state.current_category];
        lv_obj_set_style_text_decor(label, current && !strip ? LV_TEXT_DECOR_UNDERLINE : LV_TEXT_DECOR_NONE, 0);
        if (!strip) lv_obj_remove_state(item, LV_STATE_CHECKED);
    }
    lv_obj_update_layout(panel);
    lv_obj_scroll_to(panel, 0, 0, LV_ANIM_OFF);
    if (auto* focus = lv_group_get_focused(s_controller.group())) lv_obj_scroll_to_view(focus, LV_ANIM_OFF);
    if (strip && g_state.item_count) refresh_option_status(g_state.item_widgets[0].btn);
}

static void status_pressed(lv_event_t* event)
{
    if (!s_controller.content_active() || g_state.modal_root) return;
    auto* focused = lv_group_get_focused(s_controller.group());
    if (!focused || lv_obj_get_parent(focused) != g_state.visible_list_content) return;
    auto* label = lv_event_get_current_target_obj(event);
    lv_point_t tap{};
    auto* device = lv_indev_active();
    if (!device || lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER) return;
    lv_indev_get_point(device, &tap);
    lv_area_t bounds{};
    lv_obj_get_coords(label, &bounds);
    uint32_t key = ::ui::skin::layout(::ui::skin::Route::SettingsList).interaction() == 1
                       ? ' '
                       : (tap.x < (bounds.x1 + bounds.x2) / 2 ? '[' : ']');
    lv_obj_send_event(focused, LV_EVENT_KEY, &key);
}

static Adapter make_adapter()
{
    Adapter adapter{};
    adapter.filter_panel = g_state.filter_panel;
    adapter.get_key_target = get_key_target;
    adapter.get_top_back_button = get_top_back_button;
    adapter.get_filter_count = get_filter_count;
    adapter.get_filter_button = get_filter_button;
    adapter.get_preferred_filter_index = get_preferred_filter_index;
    adapter.get_list_count = get_list_count;
    adapter.get_list_button = get_list_button;
    adapter.get_preferred_list_index = get_preferred_list_index;
    adapter.get_list_back_button = get_list_back_button;
    if (filter_mode() != FilterMode::Standard) adapter.on_menu_changed = category_changed;
    if (use_touch_first_settings_mode())
    {
        adapter.handle_filter_activate = handle_filter_activate;
        adapter.handle_list_activate = handle_list_activate;
        adapter.handle_list_back_activate = handle_list_back_activate;
    }
    adapter.content_back_first = true;
    return adapter;
}

} // namespace

void refresh_option_status(lv_obj_t* row)
{
    if (g_state.current_category < 0 || !g_state.list_panel || !row) return;
    auto* category = g_state.filter_buttons[g_state.current_category];
    const auto mode = ::ui::skin::layout(::ui::skin::Route::SettingsList).interaction();
    if (!category || (!mode && filter_mode() == FilterMode::Standard)) return;
    for (size_t i = 0; i < g_state.item_count; ++i)
    {
        const auto& widget = g_state.item_widgets[i];
        if (widget.btn != row || !widget.def) continue;
        if (!s_controller.menu().is_open() && filter_mode() != FilterMode::Standard)
            lv_obj_set_user_data(category, const_cast<SettingItem*>(widget.def));
        auto* status = static_cast<lv_obj_t*>(lv_obj_get_user_data(g_state.list_panel));
        if (!status) return;
        const auto* name = lv_label_get_text(lv_obj_get_child_by_type(category, 0, &lv_label_class));
        const unsigned position = static_cast<unsigned>(i + 1);
        const unsigned count = static_cast<unsigned>(g_state.item_count);
        if (s_controller.menu().is_open())
            lv_label_set_text_fmt(status, "%s  (%u)", name, count);
        else if (mode == 1)
        {
            const char* hint = widget.def->type == SettingType::Text     ? "Edit"
                               : widget.def->type == SettingType::Toggle ? "Toggle"
                               : widget.def->type == SettingType::Enum   ? "Select"
                               : widget.def->type == SettingType::Info   ? "Info"
                                                                         : "Open";
            lv_label_set_text_fmt(status, "%s  %u/%u   %s %s", name, position, count,
                                  lv_obj_has_state(row, LV_STATE_USER_2) ? LV_SYMBOL_RIGHT : LV_SYMBOL_DOWN,
                                  ::ui::i18n::tr(hint));
        }
        else if (mode == 2 || mode == 3)
            lv_label_set_text_fmt(status, LV_SYMBOL_LEFT "   %s   %u/%u   " LV_SYMBOL_RIGHT, name, position, count);
        else lv_label_set_text_fmt(status, "%s  %u/%u", name, position, count);
        return;
    }
}

void init()
{
    if (filter_mode() == FilterMode::Switcher)
        lv_obj_add_event_cb(g_state.filter_panel, snap_switcher, LV_EVENT_SCROLL_END, nullptr);
    if (filter_mode() != FilterMode::Standard)
    {
        for (size_t i = 0; i < g_state.filter_count; ++i)
        {
            lv_obj_add_event_cb(g_state.filter_buttons[i], category_key,
                                static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS), nullptr);
            if (filter_mode() == FilterMode::Switcher)
                lv_obj_add_event_cb(g_state.filter_buttons[i], category_accepted,
                                    static_cast<lv_event_code_t>(LV_EVENT_CLICKED | LV_EVENT_PREPROCESS), nullptr);
        }
    }
    s_controller.init(make_adapter());
    const auto plan = ::ui::skin::layout(::ui::skin::Route::SettingsFilters);
    const auto options = ::ui::skin::layout(::ui::skin::Route::SettingsList).interaction();
    auto* anchor = s_controller.menu().button();
    if (!plan.native() && anchor && (!plan.interaction() || options))
    {
        // The menu positions itself relative to this button when opened.
        auto* bar = lv_obj_get_parent(anchor);
        lv_obj_set_flex_align(bar, plan.reverse() ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_END,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_hor(bar, plan.gap(), LV_PART_MAIN);
    }
    if (anchor && options)
    {
        auto* status = lv_label_create(lv_obj_get_parent(anchor));
        lv_obj_set_user_data(g_state.list_panel, status);
        if (!plan.reverse()) lv_obj_move_to_index(status, lv_obj_get_index(anchor));
        lv_obj_set_flex_grow(status, 1);
        lv_obj_set_height(status, ::ui::components::bottom_bar::kButtonHeight);
        lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(status, &lv_font_montserrat_14, 0);
        lv_label_set_long_mode(status, LV_LABEL_LONG_DOT);
        lv_label_set_text(status, "");
        lv_obj_add_flag(status, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(status, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(status, status_pressed, LV_EVENT_CLICKED, nullptr);
        refresh_option_status(lv_group_get_focused(s_controller.group()));
    }
}

void cleanup()
{
    if (g_state.list_panel && lv_obj_is_valid(g_state.list_panel)) lv_obj_set_user_data(g_state.list_panel, nullptr);
    s_controller.cleanup();
}

void on_ui_refreshed()
{
    s_controller.on_ui_refreshed();
}

void focus_to_filter()
{
    s_controller.open_menu();
}

void focus_to_list()
{
    s_controller.focus_content();
}

lv_group_t* get_group()
{
    return s_controller.group();
}

} // namespace input
} // namespace ui
} // namespace settings
