#include "screen_app_internal.h"

#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#if TRAIL_MATE_PHONE_UI
#include "ui/mono/screens/screen_240x320/action_menu.h"
#include "ui/mono/screens/screen_240x320/bottom_controls.h"
#include "ui/mono/screens/screen_240x320/page_layout.h"
#include <new>
#include <utility>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace ui::mono::screens::screen_240x320::detail
{

ScreenState s_state;
#if TRAIL_MATE_PHONE_UI
void create_root(lv_obj_t* parent, ScreenApp& adapter);

namespace
{
ActionMenu s_menu;
lv_obj_t* s_bar = nullptr;
lv_obj_t* s_anchor = nullptr;
bool s_menu_dirty = true;
ActionButton* s_primary = nullptr;
ActionButton* s_previous = nullptr;
ActionButton* s_next = nullptr;
// Retain the page's widget handles, never a copy of its domain model.
// Allocate this only for the duration of a single nested settings visit.
struct SettingsParent
{
    ScreenState page{};
    lv_obj_t* anchor = nullptr;
    lv_obj_t* bar = nullptr;
    lv_obj_t* focus = nullptr;
    lv_obj_t* controls[kMaxActions + 1]{}; // actions and an optional editor
    uint32_t count = 0;
    bool editing = false;
};
std::unique_ptr<SettingsParent> s_settings_parent;
} // namespace

PageKind settings_owner()
{
    if (s_settings_parent) return s_settings_parent->page.adapter->page_kind();
    return PageKind::Settings;
}
#endif

bool valid(const lv_obj_t* object)
{
    return object != nullptr && lv_obj_is_valid(const_cast<lv_obj_t*>(object));
}

void style_paper(lv_obj_t* object)
{
    lv_obj_set_style_bg_color(object, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(object, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(object, 0, LV_PART_MAIN);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* create_text(lv_obj_t* parent, lv_coord_t width, lv_text_align_t align)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, LV_FONT_DEFAULT, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_text_align(label, align, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
#if TRAIL_MATE_PHONE_UI
    lv_label_set_text(label, "");
#endif
    return label;
}

void set_text(lv_obj_t* label, const char* text)
{
    if (!valid(label))
    {
        return;
    }

    const char* const safe = text ? text : "";
    const char* const previous = lv_label_get_text(label);
    if (previous != nullptr && std::strcmp(previous, safe) == 0)
    {
        return;
    }
    lv_label_set_text(label, safe);
    ::ui::fonts::apply_localized_font(label, safe, LV_FONT_DEFAULT);
}

void set_line(size_t index, const char* text)
{
    if (index >= kMaxLines)
    {
        return;
    }
#if TRAIL_MATE_PHONE_UI
    auto* row = s_state.lines[index];
    if (!valid(row)) return;
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    if (lv_label_get_long_mode(row) == LV_LABEL_LONG_WRAP)
    {
        lv_label_set_long_mode(row, LV_LABEL_LONG_DOT);
        lv_obj_set_height(row, kLineHeight);
        lv_obj_set_style_text_line_space(row, 0, LV_PART_MAIN);
    }
    lv_obj_remove_state(row, static_cast<lv_state_t>(LV_STATE_CHECKED | LV_STATE_USER_1));
    if (auto* value = static_cast<lv_obj_t*>(lv_obj_get_user_data(row))) lv_obj_add_flag(value, LV_OBJ_FLAG_HIDDEN);
    set_text(row, text);
}

void set_section(size_t index, const char* text)
{
    set_line(index, text);
    if (index < kMaxLines) lv_obj_add_state(s_state.lines[index], LV_STATE_USER_1);
}

void set_field(size_t index, const char* caption, const char* value)
{
    if (index >= kMaxLines) return;
    set_line(index, caption);
    auto* row = s_state.lines[index];
    auto* detail = static_cast<lv_obj_t*>(lv_obj_get_user_data(row));
    if (!detail)
    {
        detail = create_text(row, kContentWidth - 80, LV_TEXT_ALIGN_RIGHT);
        lv_obj_set_user_data(row, detail);
        lv_obj_set_pos(detail, 80, 0);
        lv_obj_set_height(detail, 16);
        lv_label_set_long_mode(detail, LV_LABEL_LONG_DOT);
    }
    lv_obj_remove_flag(detail, LV_OBJ_FLAG_HIDDEN);
    set_text(detail, value);
}

void set_multiline(size_t index, size_t rows, const char* text)
{
    if (index >= kMaxLines || !rows || rows > kMaxLines - index) return;
    set_line(index, "");
    auto* row = s_state.lines[index];
    lv_obj_set_height(row, static_cast<lv_coord_t>(rows) * kLineHeight);
    lv_label_set_long_mode(row, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(row, 2, LV_PART_MAIN);
    set_text(row, text);
}

void set_list_item(size_t index, bool selected, const char* format, ...)
{
    if (index >= kMaxLines) return;
    va_list args;
    va_start(args, format);
    std::vsnprintf(s_state.scratch, sizeof(s_state.scratch), format, args);
    va_end(args);
    set_line(index, s_state.scratch);
    lv_obj_add_flag(s_state.lines[index], LV_OBJ_FLAG_CLICKABLE);
    if (selected) lv_obj_add_state(s_state.lines[index], LV_STATE_CHECKED);
}

size_t list_start(size_t selected, size_t visible)
{
    return selected < visible ? 0 : selected - visible + 1;
}

void set_list_position(size_t selected, size_t count)
{
    std::snprintf(s_state.scratch, sizeof(s_state.scratch), "%u/%u",
                  static_cast<unsigned>(selected + 1U), static_cast<unsigned>(count));
    set_text(s_state.subtitle, count ? s_state.scratch : "");
#else
    set_text(s_state.lines[index], text);
#endif
}

void set_linef(size_t index, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::vsnprintf(s_state.scratch, sizeof(s_state.scratch), format, args);
    va_end(args);
    set_line(index, s_state.scratch);
}

void clear_lines_from(size_t index)
{
    for (; index < kMaxLines; ++index)
    {
        set_line(index, "");
    }
}

void set_notice(const char* text)
{
    std::snprintf(s_state.notice, sizeof(s_state.notice), "%s", text ? text : "");
}

void set_action(size_t index, const char* label, Action action)
{
    if (index >= s_state.action_count)
    {
        return;
    }

    ActionButton& entry = s_state.actions[index];
#if TRAIL_MATE_PHONE_UI
    const char* caption = ::ui::i18n::tr(action == Action::Back && !std::strcmp(label, "BACK") ? "Back" : label);
    if (action != entry.action || std::strcmp(lv_label_get_text(entry.label), caption)) s_menu_dirty = true;
    entry.action = action;
    set_text(entry.label, caption);
#else
    entry.action = action;
    set_text(entry.label, ::ui::i18n::tr(label));
#endif
}

void set_action_visible(size_t index, bool visible)
{
    if (index >= s_state.action_count || !valid(s_state.actions[index].button))
    {
        return;
    }

    ActionButton& entry = s_state.actions[index];
#if TRAIL_MATE_PHONE_UI
    if (entry.available != visible) s_menu_dirty = true;
    entry.available = visible;
    if (visible && !entry.menu_only)
#else
    if (visible)
#endif
    {
        lv_obj_clear_flag(entry.button, LV_OBJ_FLAG_HIDDEN);
        if (app_g != nullptr && lv_obj_get_group(entry.button) != app_g)
        {
            lv_group_add_obj(app_g, entry.button);
        }
        return;
    }
    if (app_g != nullptr && lv_obj_get_group(entry.button) == app_g)
    {
        lv_group_remove_obj(entry.button);
    }
    lv_obj_add_flag(entry.button, LV_OBJ_FLAG_HIDDEN);
}

void focus_action(size_t index)
{
    if (index < s_state.action_count && valid(s_state.actions[index].button))
    {

        lv_group_focus_obj(s_state.actions[index].button);
    }
}

#if TRAIL_MATE_PHONE_UI
void run_action(Action action);
ActionButton* action_for(lv_obj_t* button);

namespace
{
char accelerator(Action action)
{
    switch (action)
    {
    case Action::Back:
    case Action::ProbeCancel:
    case Action::ExtensionsCancel:
    case Action::TeamLeaveCancel:
        return 'B';
    case Action::Refresh:
    case Action::ExtensionsRefresh:
    case Action::ProbeSync:
        return 'R';
    case Action::CenterOnSelf:
    case Action::ChatType:
    case Action::ContactsOpenChat:
    case Action::TeamChat:
    case Action::TeamCreate:
        return 'C';
    case Action::ZoomIn:
        return '+';
    case Action::ZoomOut:
        return '-';
    case Action::ToggleTerrain:
        return 'L';
    case Action::ToggleGps:
        return 'G';
    case Action::ToggleUsb:
        return 'U';
    case Action::ToggleWalkie:
    case Action::ToggleSstv:
    case Action::ToggleTracker:
    case Action::TeamMembers:
    case Action::ProbeStartStop:
        return 'T';
    case Action::ContactsToggleView:
    case Action::ToggleWalkieMonitor:
        return 'V';
    case Action::TeamJoin:
        return 'J';
    case Action::ProbePrevious:
    case Action::TeamMemberPrevious:
    case Action::ChatPrevious:
    case Action::ContactsPrevious:
    case Action::ExtensionsPrevious:
        return 'P';
    case Action::ProbeNext:
    case Action::TeamMemberNext:
    case Action::ChatNext:
    case Action::ContactsNext:
    case Action::ExtensionsNext:
        return 'N';
    case Action::ChatOpen:
    case Action::TeamMemberOpen:
        return 'O';
    case Action::ContactsDetails:
    case Action::ExtensionsDetails:
    case Action::ProbeDetails:
        return 'D';
    default:
        // Sending, clearing, changing settings and confirmations require a
        // deliberate selection. Never infer a shortcut from a translated label.
        return 0;
    }
}

void dispatch_menu_action(void* context)
{
    const auto& item = *static_cast<ActionButton*>(context);
    if (item.available) run_action(item.action);
}

void open_app_settings(void*)
{
    if (s_settings_parent || !valid(s_state.root) || !app_g || lv_group_get_default() != app_g) return;
    const auto count = lv_group_get_obj_count(app_g);
    if (count > kMaxActions + 1) return;
    s_settings_parent.reset(new (std::nothrow) SettingsParent);
    if (!s_settings_parent)
    {
        set_text(s_state.footer, "Not enough memory");
        return;
    }
    auto& parent = *s_settings_parent;
    parent.page = s_state;
    parent.anchor = s_anchor;
    parent.bar = s_bar;
    parent.count = count;
    parent.focus = lv_group_get_focused(app_g);
    parent.editing = lv_group_get_editing(app_g);
    for (uint32_t i = 0; i < count; ++i)
        parent.controls[i] = lv_group_get_obj_by_index(app_g, i);
    s_menu.reset();
    lv_group_remove_all_objs(app_g);
    lv_obj_add_flag(parent.page.root, LV_OBJ_FLAG_HIDDEN);
    static ScreenApp settings("settings", "Settings", PageKind::Settings);
    create_root(lv_obj_get_parent(parent.page.root), settings);
}

void close_app_settings(bool resume)
{
    auto parent = std::move(s_settings_parent);
    s_menu.reset();
    reset_settings_page_state();
    if (app_g) lv_group_remove_all_objs(app_g);
    if (valid(s_state.root)) lv_obj_delete(s_state.root);
    s_state = parent->page;
    s_anchor = parent->anchor;
    s_bar = parent->bar;
    s_menu_dirty = true;
    if (!resume || !valid(s_state.root)) return;
    lv_obj_remove_flag(s_state.root, LV_OBJ_FLAG_HIDDEN);
    for (uint32_t i = 0; i < parent->count; ++i)
        if (valid(parent->controls[i])) lv_group_add_obj(app_g, parent->controls[i]);

    // Preserve scroll position, selection and unsent text in the retained
    // views. Only live projections need to reread changed app preferences.
    switch (s_state.adapter->page_kind())
    {
    case PageKind::Map:
    case PageKind::SkyPlot:
    case PageKind::Network:
    case PageKind::Tracker:
    case PageKind::Walkie:
        refresh_page();
        break;
    default:
        layout_softkeys();
        break;
    }
    if (valid(parent->focus) && lv_obj_get_group(parent->focus) == app_g)
    {
        lv_group_focus_obj(parent->focus);
        lv_group_set_editing(app_g, parent->editing);
    }
}
void activate_list_item(lv_event_t* event)
{
    if (!s_previous || !s_next || !s_primary || s_menu.isOpen()) return;
    auto* row = lv_event_get_target_obj(event);
    size_t target = kMaxLines;
    size_t selected = kMaxLines;
    size_t stride = 0;
    for (size_t i = 0; i < kMaxLines; ++i)
    {
        if (s_state.lines[i] == row) target = i;
        if (lv_obj_has_state(s_state.lines[i], LV_STATE_CHECKED))
        {
            if (!stride) selected = i;
            ++stride;
        }
    }
    if (!stride || target == kMaxLines) return;
    // Chat uses a name and a preview per item. Walk the page's existing
    // selection commands, repainting only once after opening the chosen row.
    const size_t from = selected / stride;
    const size_t to = target / stride;
    const auto step = to < from ? s_previous->action : s_next->action;
    const size_t moves = to < from ? from - to : to - from;
    for (size_t i = 0; i < moves; ++i)
        if (!run_page_action(step)) return;
    run_action(s_primary->action);
}
} // namespace

void apply_subpage_layout(::ui::skin::Route route)
{
    if (page_layout::reposition_controls(s_state.root, s_bar, s_anchor, route)) s_menu_dirty = true;
}

void layout_softkeys()
{
    if (!s_state.adapter || !valid(s_state.root)) return;
    if (s_menu_dirty)
    {
        s_menu.init(s_state.root, s_anchor);
        s_primary = s_previous = s_next = nullptr;
        ActionButton* back = nullptr;
        bool confirmation = false;
        for (size_t i = 0; i < s_state.action_count; ++i)
        {
            auto& entry = s_state.actions[i];
            if (!entry.available) continue;
            s_menu.add(lv_label_get_text(entry.label), accelerator(entry.action), dispatch_menu_action, &entry);
            switch (entry.action)
            {
            case Action::ProbeCancel:
            case Action::ExtensionsCancel:
            case Action::TeamLeaveCancel:
                confirmation = true;
                back = &entry;
                break;
            case Action::Back:
                back = &entry;
                break;
            case Action::TeamMemberOpen:
            case Action::ChatOpen:
            case Action::ChatType:
            case Action::ContactsDetails:
            case Action::ExtensionsDetails:
            case Action::SettingsOpen:
            case Action::ProbeApply:
                if (i >= 2 && s_state.actions[1].action != Action::SettingsPrevious)
                {
                    s_previous = &s_state.actions[0];
                    s_next = &s_state.actions[1];
                }
                s_primary = &entry;
                break;
            case Action::ChatSend:
                s_primary = &entry;
                break;
            default:
                if (!s_primary) s_primary = &entry;
                break;
            }
        }
        if (settings_title(s_state.adapter->page_kind()))
            s_menu.add("Settings", 'G', open_app_settings, nullptr);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
        if (s_state.adapter->page_kind() == PageKind::Team)
        {
            using ::ui::skin::Route;
            const bool leaving = back && back->action == Action::TeamLeaveCancel;
            page_layout::reposition_controls(s_state.root, s_bar, s_anchor, leaving ? Route::TeamConfirm : Route::MonoTeam);
        }
#endif
        for (size_t i = 0; i < s_state.action_count; ++i)
        {
            auto& entry = s_state.actions[i];
            if (!entry.available) continue;
            entry.menu_only = &entry != s_primary && &entry != back;
            set_action_visible(i, true);
            if (!entry.menu_only)
                bottom_controls::place(s_bar, entry.button, entry.label, &entry == back ? bottom_controls::Slot::Back : bottom_controls::Slot::Primary);
        }
        // Editing and interruption groups own their focus. Confirmation pages
        // start on Cancel even if the action that opened them was focused.
        if (app_g && lv_group_get_default() == app_g && action_for(lv_group_get_focused(app_g)))
        {
            auto* initial = confirmation || !s_primary ? back : s_primary;
            if (initial) lv_group_focus_obj(initial->button);
        }
        s_menu_dirty = false;
    }
    if (s_state.adapter->page_kind() != PageKind::Map) set_text(s_state.footer, s_state.notice);
#else
void apply_button_focus(ActionButton& action, bool focused)
{
    if (!valid(action.button) || !valid(action.label))
    {
        return;
    }

    lv_obj_set_style_bg_color(action.button, focused ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_color(action.label, focused ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
#endif
}

ActionButton* action_for(lv_obj_t* button)
{
    for (size_t index = 0; index < s_state.action_count; ++index)
    {
        if (s_state.actions[index].button == button)
        {
            return &s_state.actions[index];
        }
    }
    return nullptr;
}

void run_action(Action action)
{
    if (action == Action::Refresh)
    {
#if TRAIL_MATE_PHONE_UI
        set_notice("Updated");
#else
        set_notice("UPDATED");
#endif
        refresh_page();
        return;
    }
    if (run_page_action(action))
    {
        refresh_page();
        return;
    }
    if (action == Action::Back)
    {
#if TRAIL_MATE_PHONE_UI
        if (s_settings_parent)
        {
            close_app_settings(true);
            return;
        }
#endif
        ui_request_exit_to_menu();
    }
}

void on_button_event(lv_event_t* event)
{
    lv_obj_t* button = lv_event_get_target_obj(event);
    ActionButton* action = action_for(button);
    if (action == nullptr)
    {
        return;
    }

    switch (lv_event_get_code(event))
    {
#if TRAIL_MATE_PHONE_UI

#else
    case LV_EVENT_FOCUSED:
        apply_button_focus(*action, true);
        break;
    case LV_EVENT_DEFOCUSED:
        apply_button_focus(*action, false);
        break;
#endif
    case LV_EVENT_CLICKED:
        run_action(action->action);
        break;
    case LV_EVENT_KEY:
    {
        const uint32_t key = lv_event_get_key(event);
#if TRAIL_MATE_PHONE_UI
        if (s_menu.handleKey(key))
        {
            lv_event_stop_processing(event);
        }
        else if (key == 'h' || key == 'H')
        {
            s_menu.open();
            lv_event_stop_processing(event);
        }
        else if (key == 'w' || key == 'W' || key == LV_KEY_UP || key == LV_KEY_LEFT)
        {
            if (s_previous) run_action(s_previous->action);
            else lv_group_focus_prev(app_g);
            lv_event_stop_processing(event);
        }
        else if (key == 's' || key == 'S' || key == LV_KEY_DOWN || key == LV_KEY_RIGHT)
        {
            if (s_next) run_action(s_next->action);
            else lv_group_focus_next(app_g);
#else
        if (key == 'w' || key == 'W')
        {
            lv_group_focus_prev(app_g);
            lv_event_stop_processing(event);
        }
        else if (key == 's' || key == 'S')
        {
            lv_group_focus_next(app_g);
#endif
            lv_event_stop_processing(event);
        }
        else if (key == LV_KEY_BACKSPACE || key == '\b' || key == LV_KEY_ESC)
        {
            run_action(Action::Back);
            lv_event_stop_processing(event);
        }
        break;
    }
    default:
        break;
    }
}

void add_action(const char* label, Action action, lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    if (s_state.action_count >= kMaxActions || !valid(s_state.root))
    {
        return;
    }

    ActionButton& entry = s_state.actions[s_state.action_count++];
    entry.action = action;
    entry.button = lv_btn_create(s_state.root);
#if TRAIL_MATE_PHONE_UI
    lv_obj_remove_style_all(entry.button);
    lv_obj_set_pos(entry.button, x, y);
    lv_obj_set_size(entry.button, width, y == kButtonTop ? kScreenHeight - kButtonTop : 20);
#else
    lv_obj_set_pos(entry.button, x, y);
    lv_obj_set_size(entry.button, width, 18);
#endif
    lv_obj_set_style_bg_color(entry.button, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(entry.button, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(entry.button, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(entry.button, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(entry.button, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(entry.button, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(entry.button, 0, LV_PART_MAIN);
    lv_obj_clear_flag(entry.button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(entry.button, on_button_event, LV_EVENT_ALL, nullptr);

    entry.label = create_text(entry.button, width - 2, LV_TEXT_ALIGN_CENTER);
#if TRAIL_MATE_PHONE_UI
    lv_obj_set_height(entry.label, 16);
    lv_label_set_long_mode(entry.label, LV_LABEL_LONG_CLIP);
#endif
    lv_obj_center(entry.label);
    set_text(entry.label, ::ui::i18n::tr(label));
    lv_group_add_obj(app_g, entry.button);
}

void create_root(lv_obj_t* parent, ScreenApp& adapter)
{
    s_state = ScreenState{};
    reset_page_state(adapter.page_kind());
    s_state.adapter = &adapter;
    s_state.root = lv_obj_create(parent);
    lv_obj_set_pos(s_state.root, 0, 0);
    lv_obj_set_size(s_state.root, kScreenWidth, kScreenHeight);
    style_paper(s_state.root);

#if TRAIL_MATE_PHONE_UI
    auto* header = lv_obj_create(s_state.root);
    style_paper(header);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_size(header, kScreenWidth, kHeaderRuleY);
    lv_obj_set_style_bg_color(header, lv_color_black(), LV_PART_MAIN);
    lv_obj_add_event_cb(
        header, [](lv_event_t*)
        { s_menu.open(); },
        LV_EVENT_CLICKED, nullptr);

    s_state.title = create_text(header, 136);
    lv_obj_set_pos(s_state.title, kMargin, 6);
    lv_obj_set_style_text_color(s_state.title, lv_color_white(), LV_PART_MAIN);
    set_text(s_state.title, adapter.name());

    s_state.subtitle = create_text(header, 80, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_state.subtitle, kScreenWidth - kMargin - 80, 6);
    lv_obj_set_style_text_color(s_state.subtitle, lv_color_white(), LV_PART_MAIN);

    for (size_t index = 0; index < kMaxLines; ++index)
    {
        auto* row = create_text(s_state.root, kContentWidth);
        s_state.lines[index] = row;
        lv_obj_set_pos(row, kMargin, kBodyTop + static_cast<lv_coord_t>(index) * kLineHeight);
        lv_obj_set_height(row, kLineHeight);
        lv_obj_set_style_pad_top(row, 2, LV_PART_MAIN);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_event_cb(row, activate_list_item, LV_EVENT_CLICKED, nullptr);
        lv_label_set_long_mode(row, LV_LABEL_LONG_DOT);
        lv_obj_set_style_bg_color(row, lv_color_black(), LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_CHECKED);
        lv_obj_set_style_text_color(row, lv_color_white(), LV_STATE_CHECKED);
        lv_obj_set_style_border_color(row, lv_color_black(), LV_STATE_USER_1);
        lv_obj_set_style_border_width(row, 1, LV_STATE_USER_1);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, LV_STATE_USER_1);
    }

    create_page_actions(adapter.page_kind());

    s_bar = page_layout::create_controls(s_state.root, page_layout::route(adapter.page_kind()));
    s_anchor = bottom_controls::add(s_bar, bottom_controls::Slot::Menu, "Menu");
    s_menu_dirty = true;
    s_state.footer = create_text(s_state.root, kContentWidth, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_state.footer, kMargin, kFooterTop + 2);
    lv_obj_set_height(s_state.footer, kLineHeight);
    lv_label_set_long_mode(s_state.footer, LV_LABEL_LONG_DOT);
    if (adapter.page_kind() != PageKind::Chat && adapter.page_kind() != PageKind::Team &&
        adapter.page_kind() != PageKind::Contacts && adapter.page_kind() != PageKind::Settings &&
        adapter.page_kind() != PageKind::Extensions && adapter.page_kind() != PageKind::ProtocolProbe)
    {
        add_action("Back", Action::Back, kMargin, kButtonTop, 58);
#else
    s_state.title = create_text(s_state.root, 160);
    lv_obj_set_pos(s_state.title, kMargin, kMargin);
    set_text(s_state.title, adapter.name());

    s_state.subtitle = create_text(s_state.root, 56, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_state.subtitle, kScreenWidth - kMargin - 56, kMargin);
    set_text(s_state.subtitle, "TEXT UI");

    lv_obj_t* rule = lv_obj_create(s_state.root);
    lv_obj_set_pos(rule, kMargin, kHeaderRuleY);
    lv_obj_set_size(rule, kContentWidth, 1);
    lv_obj_set_style_bg_color(rule, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(rule, 0, LV_PART_MAIN);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_SCROLLABLE);

    for (size_t index = 0; index < kMaxLines; ++index)
    {
        s_state.lines[index] = create_text(s_state.root, kContentWidth);
        lv_obj_set_pos(s_state.lines[index], kMargin, kBodyTop + static_cast<lv_coord_t>(index) * kLineHeight);
    }

    create_page_actions(adapter.page_kind());

    lv_obj_t* footer_rule = lv_obj_create(s_state.root);
    lv_obj_set_pos(footer_rule, kMargin, kFooterRuleY);
    lv_obj_set_size(footer_rule, kContentWidth, 1);
    lv_obj_set_style_bg_color(footer_rule, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(footer_rule, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(footer_rule, 0, LV_PART_MAIN);
    lv_obj_clear_flag(footer_rule, LV_OBJ_FLAG_SCROLLABLE);

    s_state.footer = create_text(s_state.root, kContentWidth);
    lv_obj_set_pos(s_state.footer, kMargin, kFooterTop);
    lv_obj_set_height(s_state.footer, kLineHeight);
    lv_obj_set_style_bg_color(s_state.footer, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_state.footer, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_state.footer, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_pad_left(s_state.footer, 2, LV_PART_MAIN);
    set_text(s_state.footer, "W/S ENT ACT  BKSP BACK");
    if (adapter.page_kind() != PageKind::Map && adapter.page_kind() != PageKind::Chat &&
        adapter.page_kind() != PageKind::Team && adapter.page_kind() != PageKind::Contacts &&
        adapter.page_kind() != PageKind::Settings &&
        adapter.page_kind() != PageKind::Extensions &&
        adapter.page_kind() != PageKind::ProtocolProbe)
    {
        add_action("BACK", Action::Back, kMargin, kButtonTop, 58);
#endif
    }

    if (s_state.action_count > 0)
    {
        lv_group_focus_obj(s_state.actions[0].button);
    }

    refresh_page();
}

void destroy_root(lv_obj_t* parent)
{
#if TRAIL_MATE_PHONE_UI
    if (s_settings_parent) close_app_settings(false);
    s_menu.reset();
    s_anchor = s_bar = nullptr;
    s_previous = s_next = s_primary = nullptr;
#endif
    if (s_state.adapter != nullptr && s_state.adapter->page_kind() == PageKind::Map)
    {
        // The map viewport owns a tile-loader timer and LVGL children.  It
        // must release both before the generic root is deleted.  Resetting
        // also releases its PSRAM-backed page snapshot.
        reset_map_page_state();
    }
    if (s_state.adapter != nullptr && s_state.adapter->page_kind() == PageKind::SkyPlot)
    {
        // The sky plot owns a live GNSS refresh timer and its polar-chart
        // children.  Release them before the generic root is deleted.
        destroy_sky_plot_page();
    }
    if (s_state.adapter != nullptr && s_state.adapter->page_kind() == PageKind::Chat)
    {
        reset_direct_chat_flow();
    }
    if (s_state.adapter != nullptr && s_state.adapter->page_kind() == PageKind::Team)
    {
        reset_team_page_state();
    }
    if (s_state.adapter != nullptr && s_state.adapter->page_kind() == PageKind::Settings)
    {
        reset_settings_page_state();
    }
    if (app_g != nullptr)
    {
        lv_group_remove_all_objs(app_g);
    }
    if (valid(s_state.root))
    {
        lv_obj_del(s_state.root);
    }
    s_state = ScreenState{};
    (void)parent;
}

} // namespace ui::mono::screens::screen_240x320::detail

namespace ui::mono::screens::screen_240x320
{

ScreenApp::ScreenApp(const char* stable_id,
                     const char* name,
                     PageKind page_kind,
                     ui::AppLaunchMode launch_mode)
    : stable_id_(stable_id ? stable_id : ""),
      name_(name ? name : ""),
      page_kind_(page_kind),
      launch_mode_(launch_mode)
{
}

const char* ScreenApp::stable_id() const
{
    return stable_id_;
}

const char* ScreenApp::name() const
{
    return name_;
}

const lv_image_dsc_t* ScreenApp::icon() const
{
    return nullptr;
}

ui::AppLaunchMode ScreenApp::launch_mode() const
{
    return launch_mode_;
}

void ScreenApp::enter(lv_obj_t* parent)
{
    if (parent == nullptr)
    {
        return;
    }
    if (app_g != nullptr)
    {
        lv_group_remove_all_objs(app_g);
        set_default_group(app_g);
    }
    detail::create_root(parent, *this);
}

void ScreenApp::exit(lv_obj_t* parent)
{
    // Protocol probing owns an active scan; stop it when its projection exits.
    if (page_kind_ == PageKind::ProtocolProbe)
    {
        if (::ui::mono::screens::screen_240x320::ProtocolProbePort* const port =
                ::ui::mono::screens::screen_240x320::protocolProbePort())
        {
            port->stop();
        }
    }
    detail::destroy_root(parent);
}

} // namespace ui::mono::screens::screen_240x320
