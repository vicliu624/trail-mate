#include "cellular_page_internal.h"

#include "ui/app_runtime.h"
#include "ui/mono/screens/screen_240x320/cellular_page.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{

Button* buttonFor(lv_obj_t* object)
{
    State& current = state();
    for (size_t index = 0; index < current.button_count; ++index)
    {
        if (current.buttons[index].object == object)
        {
            return &current.buttons[index];
        }
    }
    return nullptr;
}

void applyButtonFocus(Button& button, bool focused)
{
    if (!valid(button.object) || !valid(button.label))
    {
        return;
    }
    lv_obj_set_style_bg_color(button.object, focused ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_color(button.label, focused ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
    if (button.secondary) lv_obj_set_style_text_color(button.secondary, focused ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
}

void setEditing(bool editing)
{
    State& current = state();
    current.editing_field = editing;
    if (app_g) lv_group_set_editing(app_g, editing);
    footerHint();
}

void onFieldEvent(lv_event_t* event)
{
    State& current = state();
    if (lv_event_get_code(event) == LV_EVENT_DEFOCUSED)
    {
        if (current.editing_field) setEditing(false);
        return;
    }
    const uint32_t key = lv_event_get_key(event);
    if (wantsNumberKeys() && handleNumberKey(key))
    {
        lv_event_stop_processing(event);
        return;
    }
    if (!current.editing_field && current.menu.handleKey(key))
    {
        lv_event_stop_processing(event);
        return;
    }
    if (current.page == Page::Phone && key == LV_KEY_ENTER)
    {
        lv_event_stop_processing(event);
        runAction(ButtonAction::Dial);
        return;
    }
    if (current.page == Page::Phone && key == LV_KEY_BACKSPACE && lv_textarea_get_text(current.fields[0].textarea)[0])
    {
        editNumber(key);
        lv_event_stop_processing(event);
        return;
    }
    if ((key == 'w' || key == 'W') && !current.editing_field)
    {
        lv_group_focus_prev(app_g);
        lv_event_stop_processing(event);
    }
    else if ((key == 's' || key == 'S') && !current.editing_field)
    {
        lv_group_focus_next(app_g);
        lv_event_stop_processing(event);
    }
    else if (key == LV_KEY_ENTER)
    {
        setEditing(!current.editing_field);
        lv_event_stop_processing(event);
    }
    else if (key == LV_KEY_ESC ||
             (!current.editing_field && (key == LV_KEY_BACKSPACE || key == '\b')))
    {
        if (current.editing_field)
        {
            setEditing(false);
        }
        else
        {
            runAction(ButtonAction::Back);
        }
        lv_event_stop_processing(event);
    }
    else if (!current.editing_field && current.page != Page::Phone)
    {
        lv_event_stop_processing(event);
    }
}

void onButtonEvent(lv_event_t* event)
{
    Button* button = buttonFor(lv_event_get_target_obj(event));
    if (button == nullptr)
    {
        return;
    }

    switch (lv_event_get_code(event))
    {
    case LV_EVENT_FOCUSED:
        if (lv_obj_get_parent(button->object) != state().bar) applyButtonFocus(*button, true);
        footerHint();
        break;
    case LV_EVENT_DEFOCUSED:
        if (lv_obj_get_parent(button->object) != state().bar) applyButtonFocus(*button, false);
        break;
    case LV_EVENT_CLICKED:
        state().selected_offset = button->offset;
        runAction(button->action);
        break;
    case LV_EVENT_KEY:
    {
        const uint32_t key = lv_event_get_key(event);
        if (state().menu.handleKey(key))
        {
            lv_event_stop_processing(event);
        }
        else if (key == 'w' || key == 'W')
        {
            lv_group_focus_prev(app_g);
            lv_event_stop_processing(event);
        }
        else if (key == 's' || key == 'S')
        {
            lv_group_focus_next(app_g);
            lv_event_stop_processing(event);
        }
        else if (key == LV_KEY_BACKSPACE || key == '\b' || key == LV_KEY_ESC)
        {
            runAction(ButtonAction::Back);
            lv_event_stop_processing(event);
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

bool valid(const lv_obj_t* object)
{
    return object != nullptr && lv_obj_is_valid(const_cast<lv_obj_t*>(object));
}

void copyText(char* destination, size_t capacity, const char* source)
{
    if (destination == nullptr || capacity == 0)
    {
        return;
    }
    std::snprintf(destination, capacity, "%s", source != nullptr ? source : "");
}

void stylePaper(lv_obj_t* object)
{
    lv_obj_set_style_bg_color(object, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(object, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(object, 0, LV_PART_MAIN);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* createText(lv_obj_t* parent, lv_coord_t width, lv_text_align_t alignment)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, LV_FONT_DEFAULT, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_text_align(label, alignment, LV_PART_MAIN);
    lv_obj_set_style_text_line_space(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(label, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(label, 16);
    lv_label_set_text(label, "");
    return label;
}

void setText(lv_obj_t* label, const char* text)
{
    if (!valid(label))
    {
        return;
    }
    const char* const safe = text != nullptr ? text : "";
    const char* const previous = lv_label_get_text(label);
    if (previous != nullptr && std::strcmp(previous, safe) == 0)
    {
        return;
    }
    lv_label_set_text(label, safe);
}

void setLine(size_t index, const char* format, ...)
{
    if (index >= kMaxLines)
    {
        return;
    }
    State& current = state();
    va_list args;
    va_start(args, format);
    std::vsnprintf(current.scratch, sizeof(current.scratch), format, args);
    va_end(args);
    setText(current.lines[index], current.scratch);
}

void lineAt(size_t index, int top, const char* text)
{
    lv_obj_set_pos(state().lines[index], kMargin, top);
    setText(state().lines[index], text);
}

lv_obj_t* titleTab(lv_obj_t* parent, const char* text, bool menu)
{
    // A title tap shares the footer menu's focus group and dismiss surface.
    const int width = static_cast<int>(std::strlen(text)) * 8 + (menu ? 20 : 14);
    auto* tab = lv_obj_create(parent);
    stylePaper(tab);
    lv_obj_set_pos(tab, 3, 2);
    lv_obj_set_size(tab, width, 25);
    lv_obj_set_style_bg_color(tab, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(tab, 5, LV_PART_MAIN);
    auto* caption = createText(tab, width - 8);
    lv_obj_set_pos(caption, 6, 4);
    lv_obj_set_style_text_color(caption, lv_color_white(), LV_PART_MAIN);
    setText(caption, text);
    if (menu)
    {
        lv_obj_add_flag(tab, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(tab, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        for (int y = 0; y < 4; ++y)
        {
            auto* marker = lv_obj_create(tab);
            stylePaper(marker);
            lv_obj_remove_flag(marker, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_pos(marker, width - 12 + y, 10 + y);
            lv_obj_set_size(marker, 7 - y * 2, 1);
        }
        lv_obj_add_event_cb(
            tab, [](lv_event_t*)
            { if (!pageTransitionPending()) state().menu.open(); },
            LV_EVENT_CLICKED, nullptr);
    }
    auto* line = lv_obj_create(parent);
    stylePaper(line);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(line, 3, 25);
    lv_obj_set_size(line, kScreenWidth - 6, 2);
    lv_obj_set_style_bg_color(line, lv_color_black(), LV_PART_MAIN);
    return caption;
}

void rule(int top)
{
    auto* line = lv_obj_create(state().root);
    stylePaper(line);
    lv_obj_set_pos(line, kMargin, top);
    lv_obj_set_size(line, kContentWidth, 1);
    lv_obj_set_style_bg_color(line, lv_color_black(), LV_PART_MAIN);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
}

void clearLinesFrom(size_t first)
{
    State& current = state();
    for (size_t index = first; index < kMaxLines; ++index)
    {
        setText(current.lines[index], "");
    }
}

void setNotice(const char* format, ...)
{
    State& current = state();
    va_list args;
    va_start(args, format);
    std::vsnprintf(current.notice_text, sizeof(current.notice_text), format, args);
    va_end(args);
    setText(current.notice, current.notice_text);
}

void storeFieldValues()
{
    State& current = state();
    for (size_t index = 0; index < current.field_count; ++index)
    {
        Field& field = current.fields[index];
        if (valid(field.textarea) && field.value != nullptr)
        {
            copyText(field.value, field.capacity, lv_textarea_get_text(field.textarea));
        }
    }
}

void restoreApplicationGroup()
{
    if (app_g != nullptr)
    {
        lv_group_remove_all_objs(app_g);
        lv_group_set_editing(app_g, false);
        set_default_group(app_g);
    }
}

void addField(const char* label,
              char* value,
              size_t capacity,
              lv_coord_t top,
              size_t max_length,
              bool password,
              const char* accepted_chars,
              lv_coord_t height)
{
    State& current = state();
    if (current.field_count >= kMaxFields || !valid(current.root))
    {
        return;
    }

    Field& field = current.fields[current.field_count++];
    field.value = value;
    field.capacity = capacity;

    const bool full = !label || !label[0];
    if (!full)
    {
        lv_obj_t* name = createText(current.root, 70);
        lv_obj_set_pos(name, kMargin, top + 5);
        setText(name, label);
    }

    field.textarea = lv_textarea_create(current.root);
    const bool multiline = height > kFieldHeight;
    lv_textarea_set_one_line(field.textarea, !multiline);
    lv_obj_set_pos(field.textarea, full ? kMargin : 80, top);
    lv_obj_set_size(field.textarea, full ? kContentWidth : 152, height);
    lv_obj_set_style_text_font(field.textarea, LV_FONT_DEFAULT, LV_PART_MAIN);
    lv_obj_set_style_text_color(field.textarea, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(field.textarea, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(field.textarea, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_outline_color(field.textarea, lv_color_black(), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(field.textarea, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(field.textarea, 0, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_opa(field.textarea, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(field.textarea, lv_color_black(), LV_PART_CURSOR);
    lv_obj_set_style_anim_duration(field.textarea, 0, LV_PART_CURSOR);
    lv_obj_set_style_border_width(field.textarea, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(field.textarea, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(field.textarea, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(field.textarea, 4, LV_PART_MAIN);
    lv_obj_set_style_text_line_space(field.textarea, 0, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(field.textarea, LV_SCROLLBAR_MODE_OFF);
    lv_textarea_set_max_length(field.textarea, max_length);
    lv_textarea_set_password_mode(field.textarea, password);
    if (accepted_chars != nullptr)
    {
        lv_textarea_set_accepted_chars(field.textarea, accepted_chars);
    }
    lv_textarea_set_text(field.textarea, value != nullptr ? value : "");
    // A normal KEY callback runs after LVGL has already inserted W/S or
    // deleted a character. Consume navigation before the textarea sees it.
    lv_obj_add_event_cb(field.textarea, onFieldEvent, static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS), nullptr);
    lv_obj_add_event_cb(field.textarea, onFieldEvent, LV_EVENT_DEFOCUSED, nullptr);
    lv_obj_add_event_cb(
        field.textarea, [](lv_event_t* e)
        {
            auto* input = lv_indev_active();
            if (state().page != Page::Phone && input && lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER)
            {
                lv_group_focus_obj(lv_event_get_target_obj(e));
                setEditing(true);
            } },
        LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(
        field.textarea, [](lv_event_t*)
        { footerHint(); },
        LV_EVENT_FOCUSED, nullptr);
    if (app_g != nullptr)
    {
        lv_group_add_obj(app_g, field.textarea);
    }
}

void addButton(const char* label, ButtonAction action, lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    State& current = state();
    if (current.button_count >= kMaxButtons || !valid(current.root))
    {
        return;
    }

    Button& button = current.buttons[current.button_count++];
    button = {};
    button.action = action;
    button.object = lv_btn_create(current.root);
    lv_obj_set_pos(button.object, x, y);
    lv_obj_set_size(button.object, width, 26);
    lv_obj_set_style_bg_color(button.object, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button.object, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(button.object, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(button.object, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(button.object, 8, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(button.object, 0, LV_PART_MAIN);
    lv_obj_set_style_outline_width(button.object, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_pad_all(button.object, 0, LV_PART_MAIN);
    lv_obj_clear_flag(button.object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(button.object, onButtonEvent, LV_EVENT_ALL, nullptr);
    button.label = createText(button.object, width - 2, LV_TEXT_ALIGN_CENTER);
    lv_obj_center(button.label);
    setText(button.label, label);
    if (app_g != nullptr)
    {
        lv_group_add_obj(app_g, button.object);
    }
    applyButtonFocus(button, app_g && lv_group_get_focused(app_g) == button.object);
}

void addSoftkey(const char* label, ButtonAction action)
{
    auto& current = state();
    if (current.button_count >= kMaxButtons) return;
    auto& button = current.buttons[current.button_count++];
    button = {};
    button.action = action;
    const auto slot = action == ButtonAction::Back ? bottom_controls::Slot::Back : bottom_controls::Slot::Primary;
    button.object = bottom_controls::add(current.bar, slot, label, nullptr, nullptr, true);
    button.label = static_cast<lv_obj_t*>(lv_obj_get_user_data(button.object));
    lv_obj_add_event_cb(button.object, onButtonEvent, LV_EVENT_ALL, nullptr);
    if (app_g) lv_group_add_obj(app_g, button.object);
}

void addRow(const char* label, ButtonAction action, int top, int height, size_t offset, bool stacked)
{
    auto& current = state();
    addButton(label, action, kMargin, top, kContentWidth);
    Button& row = current.buttons[current.button_count - 1];
    row.offset = offset;
    lv_obj_set_height(row.object, height);
    lv_obj_set_style_radius(row.object, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(row.object, 0, LV_PART_MAIN);
    if (stacked)
    {
        lv_obj_set_style_border_side(row.object, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
        lv_obj_set_style_border_width(row.object, 1, LV_PART_MAIN);
    }
    lv_obj_set_style_text_align(row.label, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    const int first = stacked ? 216 : (action == ButtonAction::Recall ? 72 : 144);
    lv_obj_set_width(row.label, first);
    lv_obj_align(row.label, LV_ALIGN_LEFT_MID, 4, stacked ? -8 : 0);
    row.secondary = createText(row.object, stacked ? 216 : 216 - first, stacked ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(row.secondary, LV_ALIGN_RIGHT_MID, -4, stacked ? 8 : 0);
    applyButtonFocus(row, app_g && lv_group_get_focused(app_g) == row.object);
}

void showRow(Button& row, bool visible)
{
    if (visible) lv_obj_remove_flag(row.object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(row.object, LV_OBJ_FLAG_HIDDEN);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
