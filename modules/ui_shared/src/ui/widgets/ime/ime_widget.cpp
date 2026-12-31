/**
 * @file ime_widget.cpp
 * @brief IME UI widget (toggle + buffer + candidates)
 */

#include "ui/widgets/ime/ime_widget.h"

#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/theme/layout.h"
#include "ui/widgets/ime/ime_input_mode_descriptor.h"
#include "ui_lvgl_ux_packs/common/touch_text_editor.h"

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
#include "ui/theme/design_style.h"
#include "ui/widgets/text_candidate_picker.h"
#include <new>
#endif

#if UI_SHARED_TOUCH_IME_ENABLED
#include "ui/LV_Helper.h"
#endif

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ui
{
namespace widgets
{
namespace
{

ImeWidget* s_active_ime = nullptr;
static constexpr int kCompactCandidatesPerPage = 7;
static constexpr lv_coord_t kCompactImeRowHeight = 22;
static constexpr lv_coord_t kCompactImeControlHeight = 18;

using KeyboardLayoutDescriptor = ::ui::widgets::ime::KeyboardLayoutDescriptor;
using ScriptInputDescriptor = ::ui::widgets::ime::ScriptInputDescriptor;
using ScriptInputKind = ::ui::widgets::ime::ScriptInputKind;

const ::ui::i18n::ImeInfo* active_ime_info()
{
    const char* active_id = ::ui::i18n::active_ime_pack_id();
    if (!active_id || active_id[0] == '\0')
    {
        return nullptr;
    }

    const std::size_t count = ::ui::i18n::ime_count();
    for (std::size_t index = 0; index < count; ++index)
    {
        const ::ui::i18n::ImeInfo* ime = ::ui::i18n::ime_at(index);
        if (ime != nullptr && ime->id != nullptr && std::strcmp(ime->id, active_id) == 0)
        {
            return ime;
        }
    }
    return nullptr;
}

void append_unique_script_input(std::vector<ScriptInputDescriptor>& inputs,
                                const ::ui::i18n::ImeInfo* ime)
{
    ScriptInputDescriptor descriptor = ::ui::widgets::ime::describe_script_input(ime);
    if (descriptor.kind == ScriptInputKind::None || descriptor.ime_id == nullptr)
    {
        return;
    }
    const char* ime_id = descriptor.ime_id;
    const auto existing = std::find_if(
        inputs.begin(),
        inputs.end(),
        [&](const ScriptInputDescriptor& input)
        {
            return input.ime_id != nullptr && std::strcmp(input.ime_id, ime_id) == 0;
        });
    if (existing == inputs.end())
    {
        inputs.push_back(descriptor);
    }
}

std::vector<ScriptInputDescriptor> available_script_inputs()
{
    std::vector<ScriptInputDescriptor> inputs;
    append_unique_script_input(inputs, active_ime_info());

    const std::size_t count = ::ui::i18n::ime_count();
    for (std::size_t index = 0; index < count; ++index)
    {
        const ::ui::i18n::ImeInfo* ime = ::ui::i18n::ime_at(index);
        if (ime == nullptr || ime->id == nullptr || !::ui::i18n::ime_enabled(ime->id))
        {
            continue;
        }
        append_unique_script_input(inputs, ime);
    }
    return inputs;
}

ScriptInputDescriptor selected_script_input(int script_input_index)
{
    const std::vector<ScriptInputDescriptor> inputs = available_script_inputs();
    if (inputs.empty())
    {
        return {};
    }
    if (script_input_index < 0 || script_input_index >= static_cast<int>(inputs.size()))
    {
        script_input_index = 0;
    }
    return inputs[static_cast<std::size_t>(script_input_index)];
}

ScriptInputKind selected_script_input_kind(int script_input_index)
{
    return selected_script_input(script_input_index).kind;
}

const KeyboardLayoutDescriptor* selected_keyboard_layout(int script_input_index)
{
    const ScriptInputDescriptor input = selected_script_input(script_input_index);
    return input.kind == ScriptInputKind::DirectKeyboard ? input.keyboard_layout : nullptr;
}

bool script_mode(ImeWidget::Mode mode)
{
    return mode == ImeWidget::Mode::SCRIPT;
}

bool hardware_keyboard_available()
{
#if UI_SHARED_TOUCH_IME_ENABLED
    return lv_get_keyboard_indev() != nullptr;
#else
    return false;
#endif
}

#if UI_SHARED_TOUCH_IME_ENABLED
static const char* const kTouchEnMap[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "Bksp", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "Enter", "\n",
    "z", "x", "c", "v", "b", "n", "m", ",", ".", "?", "\n",
    "Space", ""};

static const char* const kCompactTouchEnMap[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "Shift", "z", "x", "c", "v", "b", "n", "m", "Bksp", "\n",
    ",", ".", "Space", "?", "Enter", ""};

static const char* const kCompactTouchUpperMap[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "Shift", "Z", "X", "C", "V", "B", "N", "M", "Bksp", "\n",
    ",", ".", "Space", "?", "Enter", ""};

static const char* const kCompactTouchNumMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "@", "#", "$", "%", "&", "*", "-", "_", "=", "\n",
    "Shift", "/", ":", ";", "(", ")", "+", "!", "Bksp", "\n",
    "'", "\"", "Space", ".", "Enter", ""};

static const char* const kCompactTouchSymbolMap[] = {
    "[", "]", "{", "}", "<", ">", "\\", "|", "~", "^", "\n",
    "@", "#", "$", "%", "&", "*", "-", "_", "=", "\n",
    "Shift", "/", ":", ";", "(", ")", "+", "!", "Bksp", "\n",
    "'", "`", "Space", ".", "Enter", ""};

static const char* const kTouchNumMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Bksp", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", "Enter", "\n",
    ".", ",", "?", "!", "'", "\"", "%", "+", "\n",
    "Space", ""};

#endif

std::string make_candidates_text(const std::vector<std::string>& candidates,
                                 int active_idx,
                                 int max_show,
                                 const char* separator = "  ")
{
    std::string out;
    int total = static_cast<int>(candidates.size());
    if (total <= 0) return out;
    if (active_idx < 0) active_idx = 0;
    if (active_idx >= total) active_idx = total - 1;

    int start = 0;
    if (total > max_show)
    {
        start = active_idx - (max_show / 2);
        if (start < 0) start = 0;
        if (start + max_show > total) start = total - max_show;
    }

    for (int i = start; i < total && i < start + max_show; ++i)
    {
        if (!out.empty() && separator) out += separator;
        if (i == active_idx)
        {
            out += '[';
            out += candidates[i];
            out += ']';
        }
        else
        {
            out += candidates[i];
        }
    }
    return out;
}

void erase_last_utf8_char(std::string& text)
{
    if (text.empty())
    {
        return;
    }
    size_t pos = text.size() - 1;
    while (pos > 0)
    {
        uint8_t c = static_cast<uint8_t>(text[pos]);
        if ((c & 0xC0) != 0x80)
        {
            break;
        }
        --pos;
    }
    text.erase(pos);
}

#if UI_SHARED_TOUCH_IME_ENABLED
void set_button_label(lv_obj_t* button, const char* text)
{
    if (!button)
    {
        return;
    }
    auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(button));
    if (!label)
    {
        label = lv_label_create(button);
        lv_obj_set_user_data(button, label);
    }
    lv_obj_set_style_text_color(label, lv_color_hex(0x3A2A1A), 0);
    ::ui::i18n::set_content_label_text_raw(label, text ? text : "");
    lv_obj_center(label);
}

void apply_candidate_button_style(lv_obj_t* button, bool active)
{
    if (!button)
    {
        return;
    }
    lv_obj_set_style_bg_color(button, active ? lv_color_hex(0xEBA341) : lv_color_hex(0xFFF7E9), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, active ? lv_color_hex(0xC98118) : lv_color_hex(0xD9B06A), LV_PART_MAIN);
    lv_obj_set_style_radius(button, 8, LV_PART_MAIN);
    lv_obj_set_style_outline_width(button, 0, static_cast<lv_style_selector_t>(static_cast<unsigned>(LV_PART_MAIN) | static_cast<unsigned>(LV_STATE_FOCUSED)));
}

bool translate_touch_token(const char* token, uint32_t& key)
{
    if (!token || !token[0])
    {
        return false;
    }
    if (std::strcmp(token, "Bksp") == 0)
    {
        key = LV_KEY_BACKSPACE;
        return true;
    }
    if (std::strcmp(token, "Enter") == 0)
    {
        key = LV_KEY_ENTER;
        return true;
    }
    if (std::strcmp(token, "Space") == 0)
    {
        key = ' ';
        return true;
    }
    if (token[1] == '\0')
    {
        key = static_cast<uint8_t>(token[0]);
        return true;
    }
    return false;
}

bool touch_token_is_action(const char* token)
{
    return token != nullptr &&
           (std::strcmp(token, "Bksp") == 0 ||
            std::strcmp(token, "Enter") == 0 ||
            std::strcmp(token, "Prev") == 0 ||
            std::strcmp(token, "Next") == 0 ||
            std::strcmp(token, "Pick") == 0 ||
            std::strcmp(token, "Space") == 0);
}

bool resolve_touch_button_id(lv_event_t* e, lv_obj_t* matrix, uint32_t& button_id)
{
    if (!matrix)
    {
        return false;
    }

    const auto* event_button_id = static_cast<const uint32_t*>(lv_event_get_param(e));
    if (event_button_id)
    {
        button_id = *event_button_id;
    }
    else
    {
        button_id = lv_btnmatrix_get_selected_btn(matrix);
    }

    return button_id != LV_BUTTONMATRIX_BUTTON_NONE;
}
#endif

void refresh_textarea_content_font(lv_obj_t* textarea)
{
    if (!textarea)
    {
        return;
    }

    const char* text = lv_textarea_get_text(textarea);
    ::ui::fonts::apply_content_font(textarea, text ? text : "", ::ui::fonts::ui_chrome_font());
}

void set_candidates_label_text(lv_obj_t* label, const char* text)
{
    ::ui::i18n::set_content_label_text_raw(label, text ? text : "");
}

#include "input_tools.inc"

} // namespace

extern "C" void ui_ime_toggle_mode()
{
    if (s_active_ime)
    {
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
        auto* toggle = s_active_ime->toggle_btn();
        if (toggle && lv_obj_is_valid(toggle) && lv_obj_get_user_data(toggle))
        {
            if (lv_obj_is_visible(toggle)) lv_obj_send_event(toggle, LV_EVENT_CLICKED, nullptr);
            return;
        }
#endif
        s_active_ime->cycleMode();
    }
}

extern "C" bool ui_ime_is_active()
{
    return s_active_ime != nullptr;
}

bool ime_owns_text_focus(lv_obj_t* object)
{
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    if (s_active_ime && object && lv_obj_check_type(object, &lv_buttonmatrix_class))
    {
        auto* tools = ImeTools::current(s_active_ime->focus_obj());
        return tools && tools->matrix == object;
    }
#endif
    return object && s_active_ime && s_active_ime->focus_obj() == object;
}

void ImeWidget::init(lv_obj_t* parent, lv_obj_t* textarea, bool force_touch_keyboard)
{
    editor_keyboard_ = force_touch_keyboard;
    touch_shift_ = false;
    textarea_ = textarea;
    ime_.setEnabled(false);
    mode_ = Mode::EN;
    committed_text_.clear();
    if (textarea_)
    {
        const char* cur = lv_textarea_get_text(textarea_);
        committed_text_ = cur ? std::string(cur) : std::string();
        refresh_textarea_content_font(textarea_);
    }
    s_active_ime = this;

    const auto& profile = ::ui::page_profile::current();
    candidate_window_start_ = 0;

#if UI_SHARED_TOUCH_IME_ENABLED
    touch_keyboard_enabled_ =
        (profile.large_touch_hitbox || force_touch_keyboard) && profile.ime_keyboard_height > 0 && !hardware_keyboard_available();
    if (touch_keyboard_enabled_)
    {
        init_touch_ui(parent);
    }
    else
#endif
    {
        touch_keyboard_enabled_ = false;
        init_compact_ui(parent);
    }

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    // A field created as a secret stays outside this feature even when the
    // host temporarily unmasks it. Leave numeric/PIN filters untouched too.
    if (textarea_ && input_interaction() != InputInteraction::Default &&
        !lv_textarea_get_password_mode(textarea_) && !lv_textarea_get_accepted_chars(textarea_))
    {
        lv_obj_set_user_data(toggle_btn_, textarea_);
        lv_obj_add_event_cb(toggle_btn_, on_toggle_clicked, LV_EVENT_KEY, this);
        if (!top_row_) lv_obj_add_event_cb(container_, fit_ime_toolbar, LV_EVENT_LAYOUT_CHANGED, toggle_btn_);
    }
#endif
    refresh_labels();
    if (!editor_keyboard_) attach_touch_text_editor(textarea_, this);
}

void ImeWidget::activate() { s_active_ime = this; }

void ImeWidget::init_compact_ui(lv_obj_t* parent)
{
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Input);
    container_ = lv_obj_create(parent);
    lv_obj_set_width(container_, LV_PCT(100));
    lv_obj_set_height(container_, kCompactImeRowHeight);
    lv_obj_set_flex_flow(container_, plan.reverse() ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(container_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(container_, 0, 0);
    lv_obj_set_style_pad_bottom(container_, 0, 0);
    lv_obj_set_style_pad_left(container_, 4, 0);
    lv_obj_set_style_pad_right(container_, 4, 0);
    lv_obj_set_style_pad_column(container_, plan.native() ? 4 : plan.gap(), 0);
    lv_obj_set_style_bg_color(container_, lv_color_hex(0xFFF0D3), 0);
    lv_obj_set_style_bg_opa(container_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    toggle_btn_ = lv_btn_create(container_);
    lv_obj_set_size(toggle_btn_, 42, kCompactImeControlHeight);
    lv_obj_set_style_radius(toggle_btn_, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(toggle_btn_, lv_color_hex(0xFFF7E9), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(toggle_btn_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(toggle_btn_, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(toggle_btn_, lv_color_hex(0xD9B06A), LV_PART_MAIN);
    lv_obj_add_event_cb(toggle_btn_, on_toggle_clicked, LV_EVENT_CLICKED, this);

    toggle_label_ = lv_label_create(toggle_btn_);
    lv_label_set_text(toggle_label_, "EN");
    lv_obj_set_style_text_font(toggle_label_, ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()), 0);
    lv_obj_set_style_text_color(toggle_label_, lv_color_hex(0x3A2A1A), 0);
    lv_obj_center(toggle_label_);

    focus_proxy_ = lv_btn_create(container_);
    lv_obj_set_size(focus_proxy_, 1, 1);
    lv_obj_add_flag(focus_proxy_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(focus_proxy_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(focus_proxy_, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(focus_proxy_, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(
        focus_proxy_, [](lv_event_t* e)
        {
            ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
            if (!self) return;
            self->handle_key(e); },
        LV_EVENT_KEY, this);

    candidates_label_ = lv_label_create(container_);
    set_candidates_label_text(candidates_label_, "");
    lv_obj_set_width(candidates_label_, 0);
    lv_obj_set_height(candidates_label_, kCompactImeControlHeight);
    lv_obj_set_style_text_color(candidates_label_, lv_color_hex(0x3A2A1A), 0);
    lv_obj_set_style_text_line_space(candidates_label_, 0, 0);
    lv_obj_set_flex_grow(candidates_label_, 1);
    lv_label_set_long_mode(candidates_label_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(candidates_label_, LV_TEXT_ALIGN_LEFT, 0);
}

#if UI_SHARED_TOUCH_IME_ENABLED
// Match the width units used by LVGL's button matrix.
static uint32_t key_units(const char* key, bool expand)
{
    return std::strcmp(key, "Shift") == 0 || std::strcmp(key, "Bksp") == 0 ||
                   (expand && (std::strcmp(key, "Space") == 0 || std::strcmp(key, "Enter") == 0))
               ? 2U
               : 1U;
}

// Measure each row including key borders and the gaps between adjacent keys.
static bool keys_fit(lv_obj_t* matrix, const char* const* map, const lv_font_t* font,
                     bool expand)
{
    const int width = lv_obj_get_content_width(matrix);
    const int gap = lv_obj_get_style_pad_column(matrix, LV_PART_MAIN);
    const int border = lv_obj_get_style_border_width(matrix, LV_PART_ITEMS);
    const int spacing = lv_obj_get_style_text_letter_space(matrix, LV_PART_ITEMS);
    int units = 0;
    int count = 0;
    int unit_width = 0;
    for (size_t i = 0;; ++i)
    {
        const char* key = map[i];
        if (!key[0] || std::strcmp(key, "\n") == 0)
        {
            if (units * unit_width + (count - 1) * gap > width)
            {
                return false;
            }
            if (!key[0])
            {
                return true;
            }
            units = count = unit_width = 0;
            continue;
        }
        lv_point_t size{};
        lv_text_get_size(&size, key, font, spacing, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const int weight = key_units(key, expand);
        unit_width = std::max(unit_width, (size.x + 2 * border + weight - 1) / weight);
        units += weight;
        ++count;
    }
}

// Start with the theme and original key weights on each map or size change.
static void fit_compact_keys(lv_obj_t* matrix)
{
    const auto* map = lv_buttonmatrix_get_map(matrix);
    if (!map)
    {
        return;
    }
    lv_obj_remove_local_style_prop(matrix, LV_STYLE_PAD_COLUMN, LV_PART_MAIN);
    lv_obj_remove_local_style_prop(matrix, LV_STYLE_PAD_ROW, LV_PART_MAIN);
    bool expand = false;
    if (map == kCompactTouchEnMap || map == kCompactTouchUpperMap ||
        map == kCompactTouchNumMap || map == kCompactTouchSymbolMap)
    {
        const lv_font_t* font = ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font());
        if (!keys_fit(matrix, map, font, false))
        {
            lv_obj_set_style_pad_column(matrix, 2, LV_PART_MAIN);
            lv_obj_set_style_pad_row(matrix, 2, LV_PART_MAIN);
            expand = !keys_fit(matrix, map, font, false);
            if (expand && !keys_fit(matrix, map, font, true))
            {
                font = &lv_font_montserrat_14;
#if LV_FONT_MONTSERRAT_12
                if (!keys_fit(matrix, map, font, true))
                {
                    font = &lv_font_montserrat_12;
                }
#endif
            }
        }
        lv_obj_set_style_text_font(matrix, font, LV_PART_ITEMS);
    }
    uint32_t button = 0;
    for (size_t i = 0; map[i][0]; ++i)
    {
        if (std::strcmp(map[i], "\n") != 0)
        {
            lv_buttonmatrix_set_button_width(matrix, button++, key_units(map[i], expand));
        }
    }
}

void ImeWidget::init_touch_ui(lv_obj_t* parent)
{
    const auto& profile = ::ui::page_profile::current();
    const bool compact = profile.compact_touch_keyboard;
    const lv_coord_t nav_button_width = compact ? 24 : std::max<lv_coord_t>(48, ::ui::page_profile::resolve_compact_button_min_width());

    container_ = lv_obj_create(parent);
    lv_obj_set_size(container_, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(container_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(container_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(container_, 0, 0);
    lv_obj_set_style_pad_row(container_, compact ? 2 : 8, 0);
    lv_obj_set_style_bg_opa(container_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    top_row_ = lv_obj_create(container_);
    lv_obj_set_size(top_row_, LV_PCT(100), profile.ime_bar_height);
    lv_obj_set_flex_flow(top_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(top_row_, compact ? 2 : 8, 0);
    lv_obj_set_style_pad_right(top_row_, compact ? 2 : 8, 0);
    lv_obj_set_style_pad_column(top_row_, compact ? 3 : 10, 0);
    lv_obj_set_style_bg_color(top_row_, lv_color_hex(0xFFF0D3), 0);
    lv_obj_set_style_bg_opa(top_row_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(top_row_, 1, 0);
    lv_obj_set_style_border_color(top_row_, lv_color_hex(0xE7C98F), 0);
    lv_obj_set_style_radius(top_row_, 10, 0);
    lv_obj_clear_flag(top_row_, LV_OBJ_FLAG_SCROLLABLE);

    toggle_btn_ = lv_btn_create(top_row_);
    lv_obj_set_size(toggle_btn_, profile.ime_toggle_width, std::max(profile.ime_toggle_height, profile.ime_bar_height - 8));
    lv_obj_set_style_radius(toggle_btn_, 8, LV_PART_MAIN);
    lv_obj_set_style_bg_color(toggle_btn_, lv_color_hex(0xFFF7E9), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(toggle_btn_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(toggle_btn_, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(toggle_btn_, lv_color_hex(0xD9B06A), LV_PART_MAIN);
    lv_obj_add_event_cb(toggle_btn_, on_toggle_clicked, LV_EVENT_CLICKED, this);

    toggle_label_ = lv_label_create(toggle_btn_);
    lv_label_set_text(toggle_label_, "EN");
    lv_obj_set_style_text_font(toggle_label_, ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()), 0);
    lv_obj_set_style_text_color(toggle_label_, lv_color_hex(0x3A2A1A), 0);
    lv_obj_center(toggle_label_);

    focus_proxy_ = lv_btn_create(top_row_);
    lv_obj_set_size(focus_proxy_, 1, 1);
    lv_obj_add_flag(focus_proxy_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(focus_proxy_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(focus_proxy_, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(focus_proxy_, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(
        focus_proxy_, [](lv_event_t* e)
        {
            ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
            if (!self) return;
            self->handle_key(e); },
        LV_EVENT_KEY, this);

    candidates_label_ = lv_label_create(top_row_);
    set_candidates_label_text(candidates_label_, ::ui::i18n::tr("English keyboard"));
    lv_obj_set_flex_grow(candidates_label_, 1);
    lv_obj_set_style_text_align(candidates_label_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_color(candidates_label_, lv_color_hex(0x6B4A1E), 0);

    candidate_row_ = lv_obj_create(container_);
    lv_obj_set_size(candidate_row_, LV_PCT(100), profile.ime_candidate_button_height);
    lv_obj_set_flex_flow(candidate_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(candidate_row_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(candidate_row_, 0, 0);
    lv_obj_set_style_pad_column(candidate_row_, compact ? 2 : 8, 0);
    lv_obj_set_style_bg_opa(candidate_row_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(candidate_row_, 0, 0);
    lv_obj_clear_flag(candidate_row_, LV_OBJ_FLAG_SCROLLABLE);

    candidate_prev_btn_ = lv_btn_create(candidate_row_);
    lv_obj_set_size(candidate_prev_btn_, nav_button_width, profile.ime_candidate_button_height);
    set_button_label(candidate_prev_btn_, "<");
    apply_candidate_button_style(candidate_prev_btn_, false);
    lv_obj_add_event_cb(candidate_prev_btn_, on_candidate_nav_clicked, LV_EVENT_CLICKED, this);

    for (size_t i = 0; i < candidate_btns_.size(); ++i)
    {
        candidate_btns_[i] = lv_btn_create(candidate_row_);
        lv_obj_set_height(candidate_btns_[i], profile.ime_candidate_button_height);
        lv_obj_set_flex_grow(candidate_btns_[i], 1);
        set_button_label(candidate_btns_[i], "");
        apply_candidate_button_style(candidate_btns_[i], false);
        lv_obj_add_event_cb(candidate_btns_[i], on_candidate_clicked, LV_EVENT_CLICKED, this);
        lv_obj_set_style_text_font(
            candidate_btns_[i], ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()), LV_PART_MAIN);
    }

    candidate_next_btn_ = lv_btn_create(candidate_row_);
    lv_obj_set_size(candidate_next_btn_, nav_button_width, profile.ime_candidate_button_height);
    set_button_label(candidate_next_btn_, ">");
    apply_candidate_button_style(candidate_next_btn_, false);
    lv_obj_add_event_cb(candidate_next_btn_, on_candidate_nav_clicked, LV_EVENT_CLICKED, this);

    keyboard_matrix_ = lv_btnmatrix_create(container_);
    lv_obj_set_size(keyboard_matrix_, LV_PCT(100), profile.ime_keyboard_height);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Input);
    if (!plan.native())
    {
        lv_obj_set_style_pad_row(container_, plan.gap(), 0);
        if (plan.reverse()) lv_obj_move_to_index(keyboard_matrix_, 0);
    }
    lv_obj_set_style_radius(keyboard_matrix_, 10, LV_PART_MAIN);
    lv_obj_set_style_bg_color(keyboard_matrix_, lv_color_hex(0xFFF7E9), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(keyboard_matrix_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(keyboard_matrix_, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(keyboard_matrix_, lv_color_hex(0xD9B06A), LV_PART_MAIN);
    lv_obj_set_style_pad_all(keyboard_matrix_, compact ? 2 : 6, LV_PART_MAIN);
    lv_obj_set_style_pad_row(keyboard_matrix_, compact ? 2 : 6, LV_PART_ITEMS);
    lv_obj_set_style_pad_column(keyboard_matrix_, compact ? 2 : 6, LV_PART_ITEMS);
    lv_obj_set_style_text_font(
        keyboard_matrix_, ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font()), LV_PART_ITEMS);
    lv_obj_set_style_text_color(keyboard_matrix_, lv_color_hex(0x3A2A1A), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keyboard_matrix_, lv_color_hex(0xFFF7E9), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keyboard_matrix_, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_border_width(keyboard_matrix_, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(keyboard_matrix_, lv_color_hex(0xD9B06A), LV_PART_ITEMS);
    lv_obj_set_style_radius(keyboard_matrix_, 8, LV_PART_ITEMS);
    lv_obj_clear_flag(keyboard_matrix_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(keyboard_matrix_, on_touch_key_event, LV_EVENT_VALUE_CHANGED, this);
    if (compact)
    {

        lv_obj_add_event_cb(
            keyboard_matrix_, [](lv_event_t* event)
            { fit_compact_keys(static_cast<lv_obj_t*>(lv_event_get_target(event))); },
            LV_EVENT_SIZE_CHANGED, nullptr);
    }

    refresh_touch_keyboard();
    refresh_touch_candidates();
}
#endif

void ImeWidget::detach()
{
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    if (auto* tools = ImeTools::current(focus_proxy_); tools && tools->owner == this) tools->close(false);
#endif
    if (!editor_keyboard_ && textarea_ && lv_obj_is_valid(textarea_))
        attach_touch_text_editor(textarea_, nullptr);
    container_ = nullptr;
    top_row_ = nullptr;
    toggle_btn_ = nullptr;
    toggle_label_ = nullptr;
    focus_proxy_ = nullptr;
    candidates_label_ = nullptr;
    candidate_row_ = nullptr;
    candidate_prev_btn_ = nullptr;
    candidate_btns_.fill(nullptr);
    candidate_next_btn_ = nullptr;
    keyboard_matrix_ = nullptr;
    textarea_ = nullptr;
    touch_keyboard_enabled_ = false;
    candidate_window_start_ = 0;
    if (s_active_ime == this)
    {
        s_active_ime = nullptr;
    }
}

void ImeWidget::setMode(Mode mode)
{
    const std::vector<ScriptInputDescriptor> script_inputs = available_script_inputs();
    if (script_input_index_ < 0 ||
        script_input_index_ >= static_cast<int>(script_inputs.size()))
    {
        script_input_index_ = 0;
    }
    const ScriptInputKind requested_kind =
        script_inputs.empty() ? ScriptInputKind::None
                              : script_inputs[static_cast<std::size_t>(script_input_index_)].kind;
    if (script_mode(mode) && requested_kind == ScriptInputKind::None)
    {
        mode = Mode::EN;
    }

    mode_ = mode;
    const bool use_pinyin = script_mode(mode_) && requested_kind == ScriptInputKind::Pinyin;
    ime_.setEnabled(use_pinyin);
    if (textarea_)
    {
        const char* cur = lv_textarea_get_text(textarea_);
        committed_text_ = cur ? std::string(cur) : std::string();
        if (use_pinyin)
        {
            ime_.reset();
            lv_textarea_set_accepted_chars(textarea_, "");
        }
        else
        {
            lv_textarea_set_accepted_chars(textarea_, nullptr);
        }
        refresh_textarea_content_font(textarea_);
    }
    candidate_window_start_ = 0;
    refresh_labels();
}

ImeWidget::Mode ImeWidget::mode() const
{
    return mode_;
}

bool ImeWidget::pinyin_mode() const
{
    return script_mode(mode_) &&
           selected_script_input_kind(script_input_index_) == ScriptInputKind::Pinyin;
}

bool ImeWidget::direct_keyboard_mode() const
{
    return script_mode(mode_) &&
           selected_script_input_kind(script_input_index_) == ScriptInputKind::DirectKeyboard;
}

void ImeWidget::cycleMode()
{
    const std::vector<ScriptInputDescriptor> script_inputs = available_script_inputs();
    if (script_inputs.empty())
    {
        setMode(mode_ == Mode::EN ? Mode::NUM : Mode::EN);
        return;
    }

    if (mode_ == Mode::EN)
    {
        script_input_index_ = 0;
        setMode(Mode::SCRIPT);
    }
    else if (script_mode(mode_))
    {
        if ((script_input_index_ + 1) < static_cast<int>(script_inputs.size()))
        {
            ++script_input_index_;
            setMode(Mode::SCRIPT);
        }
        else
        {
            setMode(Mode::NUM);
        }
    }
    else
    {
        setMode(Mode::EN);
    }
}

bool ImeWidget::commit_candidate(int candidate_index)
{
    std::string out;
    if (!ime_.commitCandidate(candidate_index, out))
    {
        return false;
    }
    committed_text_ += out;
    candidate_window_start_ = 0;
    sync_textarea();
    refresh_labels();
    return true;
}

bool ImeWidget::handle_key_code(uint32_t key)
{
    if (!textarea_)
    {
        return false;
    }

    bool consumed = false;
    bool update_text = false;

    if (pinyin_mode())
    {
        if (key == LV_KEY_BACKSPACE)
        {
            if (ime_.hasBuffer())
            {
                ime_.backspace();
                consumed = true;
            }
            else
            {
                erase_last_utf8_char(committed_text_);
                update_text = true;
                consumed = true;
            }
        }
        else if (key == LV_KEY_UP || key == LV_KEY_LEFT)
        {
            if (ime_.hasBuffer())
            {
                ime_.moveCandidate(-1);
                consumed = true;
            }
        }
        else if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT)
        {
            if (ime_.hasBuffer())
            {
                ime_.moveCandidate(1);
                consumed = true;
            }
        }
        else if (key == LV_KEY_ENTER)
        {
            if (ime_.hasBuffer())
            {
                std::string out;
                if (ime_.commitActive(out))
                {
                    committed_text_ += out;
                    update_text = true;
                }
                consumed = true;
            }
            else
            {
                committed_text_ += "\n";
                update_text = true;
                consumed = true;
            }
        }
        else if (key == ' ')
        {
            if (ime_.hasBuffer())
            {
                std::string out;
                if (ime_.commitActive(out))
                {
                    committed_text_ += out;
                    update_text = true;
                }
                consumed = true;
            }
            else
            {
                committed_text_ += " ";
                update_text = true;
                consumed = true;
            }
        }
        else if (key >= 32 && key <= 126)
        {
            char c = static_cast<char>(key);
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
            if (c >= 'a' && c <= 'z')
            {
                ime_.appendLetter(c);
                consumed = true;
            }
            else
            {
                if (ime_.hasBuffer())
                {
                    std::string out;
                    if (ime_.commitActive(out))
                    {
                        committed_text_ += out;
                    }
                }
                committed_text_.push_back(c);
                update_text = true;
                consumed = true;
            }
        }
    }
    else
    {
        if (key == LV_KEY_BACKSPACE)
        {
            lv_textarea_delete_char(textarea_);
            consumed = true;
        }
        else if (key == LV_KEY_ENTER)
        {
            lv_textarea_add_text(textarea_, "\n");
            consumed = true;
        }
        else if (key == ' ')
        {
            lv_textarea_add_text(textarea_, " ");
            consumed = true;
        }
        else if (key >= 32 && key <= 126)
        {
            const char text[] = {static_cast<char>(key), '\0'};
            lv_textarea_add_text(textarea_, text);
            consumed = true;
        }
        if (consumed)
        {
            committed_text_ = lv_textarea_get_text(textarea_);
            refresh_textarea_content_font(textarea_);
        }
    }

    if (consumed && update_text)
    {
        sync_textarea();
    }
    if (consumed)
    {
        refresh_labels();
    }
    return consumed;
}

bool ImeWidget::handle_text_token(const char* token)
{
    if (!textarea_ || !token || token[0] == '\0' ||
        !direct_keyboard_mode())
    {
        return false;
    }

    lv_textarea_add_text(textarea_, token);
    committed_text_ = lv_textarea_get_text(textarea_);
    refresh_textarea_content_font(textarea_);
    refresh_labels();
    return true;
}

bool ImeWidget::handle_key(lv_event_t* e)
{
    if (!textarea_ || !e)
    {
        return false;
    }

    const uint32_t key = lv_event_get_key(e);
    if (!pinyin_mode() && lv_event_get_target(e) == textarea_)
    {
        // The textarea class has already applied this physical key, including
        // cursor movement and character constraints. Do not append it again
        // through the proxy/touch path or reset the cursor to the end.
        committed_text_ = lv_textarea_get_text(textarea_);
        refresh_textarea_content_font(textarea_);
        refresh_labels();
        const bool text_key = key == LV_KEY_BACKSPACE || key == LV_KEY_ENTER || (key >= 32 && key <= 126);
        if (text_key) lv_event_stop_processing(e);
        return text_key;
    }
    const bool consumed = handle_key_code(key);
    if (consumed)
    {
        lv_event_stop_processing(e);
    }
    return consumed;
}

void ImeWidget::sync_textarea()
{
    if (!textarea_)
    {
        return;
    }
    lv_textarea_set_text(textarea_, committed_text_.c_str());
    // LVGL enforces the field's length and accepted-character constraints.
    // Keep composition state equal to that accepted text, so Backspace does
    // not consume an invisible rejected character.
    committed_text_ = lv_textarea_get_text(textarea_);
    refresh_textarea_content_font(textarea_);
    lv_textarea_set_cursor_pos(textarea_, LV_TEXTAREA_CURSOR_LAST);
    lv_obj_add_state(textarea_, LV_STATE_FOCUSED);
    if (lv_group_get_default())
    {
        lv_group_focus_obj(textarea_);
    }
    lv_obj_send_event(textarea_, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_invalidate(textarea_);
}

void ImeWidget::setText(const char* text)
{
    if (!textarea_) return;
    committed_text_ = text ? std::string(text) : std::string();
    sync_textarea();
    if (pinyin_mode())
    {
        ime_.reset();
    }
    refresh_labels();
}

bool ImeWidget::captureEditState(char* text, std::size_t capacity, ImeEditState& out) const
{
    if (!textarea_ || (!text && capacity)) return false;
    const char* accepted = lv_textarea_get_text(textarea_);
    const auto bytes = std::strlen(accepted);
    if ((text && bytes >= capacity) || ime_.buffer().size() >= sizeof(out.composition)) return false;
    out = {};
    out.cursor = lv_textarea_get_cursor_pos(textarea_);
    out.script_index = script_input_index_;
    out.candidate_index = ime_.candidateIndex();
    out.candidate_window = candidate_window_start_;
    out.mode = static_cast<uint8_t>(mode_);
    out.shift = touch_shift_;
    if (pinyin_mode()) std::strcpy(out.composition, ime_.buffer().c_str());
    if (text) std::memcpy(text, accepted, bytes + 1);
    return true;
}

bool ImeWidget::restoreEditState(const char* text, const ImeEditState& state)
{
    if (!textarea_ || !text || state.mode > static_cast<uint8_t>(Mode::NUM) ||
        !std::memchr(state.composition, '\0', sizeof(state.composition))) return false;
    // text may alias textarea_'s buffer; setMode can replace that buffer.
    // Take ownership through setText before changing input mode.
    setText(text);
    script_input_index_ = state.script_index;
    setMode(static_cast<Mode>(state.mode)); // Validates the available script list.
    if (pinyin_mode())
    {
        for (const char* letter = state.composition; *letter; ++letter) ime_.appendLetter(*letter);
        if (state.candidate_index >= 0) ime_.moveCandidate(state.candidate_index);
        candidate_window_start_ = std::max(0, std::min(state.candidate_window,
                                                       static_cast<int>(ime_.candidates().size())));
    }
    touch_shift_ = state.shift;
    refresh_labels();
    lv_textarea_set_cursor_pos(textarea_, static_cast<int32_t>(state.cursor));
    return true;
}

#if UI_SHARED_TOUCH_IME_ENABLED
void ImeWidget::refresh_touch_keyboard()
{
    if (!touch_keyboard_enabled_ || !keyboard_matrix_)
    {
        return;
    }
    const char* const* map = kTouchEnMap;
    const bool compact = ::ui::page_profile::current().compact_touch_keyboard;
    if (compact) map = touch_shift_ && mode_ == Mode::EN ? kCompactTouchUpperMap : kCompactTouchEnMap;
    const lv_font_t* font = ::ui::fonts::localized_font(::ui::fonts::ui_chrome_font());
    if (mode_ == Mode::NUM)
    {
        map = compact ? (touch_shift_ ? kCompactTouchSymbolMap : kCompactTouchNumMap) : kTouchNumMap;
    }
    else if (direct_keyboard_mode())
    {
        const KeyboardLayoutDescriptor* layout = selected_keyboard_layout(script_input_index_);
        if (layout != nullptr && layout->touch_map != nullptr)
        {
            map = layout->touch_map;
        }
        if (layout != nullptr &&
            layout->font_probe_text != nullptr &&
            layout->font_probe_text[0] != '\0')
        {
            font = ::ui::fonts::content_font(layout->font_probe_text,
                                             ::ui::fonts::ui_chrome_font());
        }
    }
    lv_obj_set_style_text_font(keyboard_matrix_, font, LV_PART_ITEMS);
    lv_btnmatrix_set_map(keyboard_matrix_, map);
    if (compact)
    {
        fit_compact_keys(keyboard_matrix_);
    }
}

void ImeWidget::refresh_touch_candidates()
{
    if (!touch_keyboard_enabled_ || !candidate_row_)
    {
        return;
    }

    const bool show_candidates = pinyin_mode() && ime_.hasBuffer();
    const auto& profile = ::ui::page_profile::current();
    if (profile.compact_touch_keyboard && keyboard_matrix_)
    {
        const auto plan = ::ui::skin::layout(::ui::skin::Route::Input);
        const lv_coord_t gap = plan.native() ? 2 : plan.gap();
        // Preserve the compact editor's total keyboard height as the
        // candidate strip appears, disappears or changes spacing.
        lv_obj_set_height(keyboard_matrix_, profile.ime_keyboard_height +
                                                (show_candidates ? 2 : 1) * (2 - gap) +
                                                (show_candidates ? 0 : profile.ime_candidate_button_height + 2));
    }
    if (!show_candidates)
    {
        lv_obj_add_flag(candidate_row_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(candidate_row_, LV_OBJ_FLAG_HIDDEN);

    const auto& candidates = ime_.candidates();
    const int total = static_cast<int>(candidates.size());
    int active = ime_.candidateIndex();
    if (active < 0 || active >= total)
    {
        active = 0;
    }
    const int visible_count = static_cast<int>(candidate_btns_.size());

    if (total <= 0)
    {
        candidate_window_start_ = 0;
        for (auto* btn : candidate_btns_)
        {
            if (btn)
            {
                set_button_label(btn, "");
                lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
                apply_candidate_button_style(btn, false);
            }
        }
        if (candidate_prev_btn_)
        {
            lv_obj_add_state(candidate_prev_btn_, LV_STATE_DISABLED);
        }
        if (candidate_next_btn_)
        {
            lv_obj_add_state(candidate_next_btn_, LV_STATE_DISABLED);
        }
        return;
    }

    int start = active - 1;
    if (start < 0) start = 0;
    if (start + visible_count > total)
    {
        start = std::max(0, total - visible_count);
    }
    candidate_window_start_ = start;

    if (candidate_prev_btn_)
    {
        if (start > 0) lv_obj_clear_state(candidate_prev_btn_, LV_STATE_DISABLED);
        else lv_obj_add_state(candidate_prev_btn_, LV_STATE_DISABLED);
    }
    if (candidate_next_btn_)
    {
        if (start + visible_count < total) lv_obj_clear_state(candidate_next_btn_, LV_STATE_DISABLED);
        else lv_obj_add_state(candidate_next_btn_, LV_STATE_DISABLED);
    }

    for (int slot = 0; slot < visible_count; ++slot)
    {
        lv_obj_t* btn = candidate_btns_[slot];
        if (!btn)
        {
            continue;
        }
        const int index = start + slot;
        if (index < total)
        {
            set_button_label(btn, candidates[static_cast<std::size_t>(index)].c_str());
            lv_obj_clear_flag(btn, LV_OBJ_FLAG_HIDDEN);
            apply_candidate_button_style(btn, index == active);
        }
        else
        {
            set_button_label(btn, "");
            lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
            apply_candidate_button_style(btn, false);
        }
    }
}
#endif

void ImeWidget::refresh_labels()
{
    if (!toggle_label_ || !candidates_label_)
    {
        return;
    }

    if (script_mode(mode_) && selected_script_input_kind(script_input_index_) == ScriptInputKind::None)
    {
        mode_ = Mode::EN;
        ime_.setEnabled(false);
    }

    if (textarea_)
    {
        if (pinyin_mode() && ime_.hasBuffer())
        {
            if (lv_group_t* g = lv_group_get_default())
            {
                if (focus_proxy_)
                {
                    lv_group_focus_obj(focus_proxy_);
                }
                lv_group_set_editing(g, true);
            }
        }
        else
        {
            if (lv_group_t* g = lv_group_get_default())
            {
                lv_group_set_editing(g, false);
            }
        }
    }

    const char* tools = input_hint(toggle_btn_, textarea_);
    if (mode_ == Mode::EN)
    {
        lv_label_set_text(toggle_label_, "EN");
#if UI_SHARED_TOUCH_IME_ENABLED
        if (touch_keyboard_enabled_)
        {
            set_candidates_label_text(candidates_label_, tools ? tools : ::ui::i18n::tr("English keyboard"));
            refresh_touch_keyboard();
            refresh_touch_candidates();
            return;
        }
#endif
        set_candidates_label_text(candidates_label_, tools);
        return;
    }

    if (mode_ == Mode::NUM)
    {
        lv_label_set_text(toggle_label_, "123");
#if UI_SHARED_TOUCH_IME_ENABLED
        if (touch_keyboard_enabled_)
        {
            set_candidates_label_text(candidates_label_, tools ? tools : ::ui::i18n::tr("Number keyboard"));
            refresh_touch_keyboard();
            refresh_touch_candidates();
            return;
        }
#endif
        set_candidates_label_text(candidates_label_, tools);
        return;
    }

    const ScriptInputKind script_kind = selected_script_input_kind(script_input_index_);
    if (script_kind == ScriptInputKind::DirectKeyboard)
    {
        const KeyboardLayoutDescriptor* layout = selected_keyboard_layout(script_input_index_);
        lv_label_set_text(toggle_label_,
                          layout != nullptr && layout->mode_label != nullptr
                              ? layout->mode_label
                              : "IM");
#if UI_SHARED_TOUCH_IME_ENABLED
        if (touch_keyboard_enabled_)
        {
            const ScriptInputDescriptor input = selected_script_input(script_input_index_);
            const char* hint =
                layout != nullptr && layout->touch_hint_key != nullptr
                    ? ::ui::i18n::tr(layout->touch_hint_key)
                    : input.display_name;
            set_candidates_label_text(candidates_label_, tools ? tools : hint);
            refresh_touch_keyboard();
            refresh_touch_candidates();
            return;
        }
#endif
        set_candidates_label_text(candidates_label_, tools);
        return;
    }

    lv_label_set_text(toggle_label_, "CN");
#if UI_SHARED_TOUCH_IME_ENABLED
    if (touch_keyboard_enabled_)
    {
        std::string hint = ime_.hasBuffer()
                               ? ::ui::i18n::format("Pinyin: %s", ime_.buffer().c_str())
                               : std::string(::ui::i18n::tr("Pinyin keyboard"));
        set_candidates_label_text(candidates_label_, tools && !ime_.hasBuffer() ? tools : hint.c_str());
        refresh_touch_keyboard();
        refresh_touch_candidates();
        return;
    }
#endif

    refresh_candidates();
}

void ImeWidget::refresh_candidates()
{
    if (!candidates_label_)
    {
        return;
    }
    if (!pinyin_mode() || !ime_.hasBuffer())
    {
        set_candidates_label_text(candidates_label_, input_hint(toggle_btn_, textarea_));
        return;
    }
    std::string text =
        make_candidates_text(ime_.candidates(), ime_.candidateIndex(), kCompactCandidatesPerPage, " ");
    set_candidates_label_text(candidates_label_, text.c_str());
}

void ImeWidget::on_toggle_clicked(lv_event_t* e)
{
    ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
    if (!self) return;

    lv_event_code_t code = lv_event_get_code(e);
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    if (code == LV_EVENT_KEY)
    {
        // A physical Enter on the mode button generates CLICKED on release.
        // Do not let the compose page also insert that key as a newline.
        if (lv_event_get_key(e) == LV_KEY_ENTER) lv_event_stop_processing(e);
        return;
    }
    if (input_hint(self->toggle_btn_, self->textarea_))
    {
        if (self->ime_.hasBuffer())
        {
            // Preserve an unconfirmed composition and its candidate window.
            lv_group_focus_obj(self->textarea_);
            self->refresh_labels();
            return;
        }
        ImeTools::open(self, self->textarea_);
        return;
    }
#endif
    if (code == LV_EVENT_CLICKED)
    {
        self->cycleMode();
        return;
    }
    if (code == LV_EVENT_KEY)
    {
        uint32_t key = lv_event_get_key(e);
        if (key == LV_KEY_ENTER)
        {
            return;
        }
        self->cycleMode();
    }
}

#if UI_SHARED_TOUCH_IME_ENABLED
void ImeWidget::on_touch_key_event(lv_event_t* e)
{
    ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
    if (!self || !self->keyboard_matrix_)
    {
        return;
    }

    uint32_t button_id = LV_BUTTONMATRIX_BUTTON_NONE;
    if (!resolve_touch_button_id(e, self->keyboard_matrix_, button_id))
    {
        return;
    }

    const char* token = lv_btnmatrix_get_btn_text(self->keyboard_matrix_, button_id);
    if (token && std::strcmp(token, "Shift") == 0)
    {
        self->touch_shift_ = !self->touch_shift_;
        self->refresh_touch_keyboard();
        return;
    }
    if (self->direct_keyboard_mode() && !touch_token_is_action(token))
    {
        (void)self->handle_text_token(token);
        return;
    }

    uint32_t key = 0;
    if (!translate_touch_token(token, key))
    {
        return;
    }
    self->handle_key_code(key);
}

void ImeWidget::on_candidate_clicked(lv_event_t* e)
{
    ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
    if (!self)
    {
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    for (size_t i = 0; i < self->candidate_btns_.size(); ++i)
    {
        if (self->candidate_btns_[i] == target)
        {
            const int candidate_index = self->candidate_window_start_ + static_cast<int>(i);
            self->commit_candidate(candidate_index);
            return;
        }
    }
}

void ImeWidget::on_candidate_nav_clicked(lv_event_t* e)
{
    ImeWidget* self = static_cast<ImeWidget*>(lv_event_get_user_data(e));
    if (!self)
    {
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    if (target == self->candidate_prev_btn_)
    {
        self->handle_key_code(LV_KEY_LEFT);
    }
    else if (target == self->candidate_next_btn_)
    {
        self->handle_key_code(LV_KEY_RIGHT);
    }
}
#endif

} // namespace widgets
} // namespace ui
