#if !defined(ARDUINO_T_WATCH_S3)
/**
 * @file chat_compose_layout.h
 * @brief Chat compose screen layout (structure only)
 *
 * Wireframe (structure only):
 *
 *  +----------------------------------------------+
 *  | TopBar: [Title]                      [RSSI] |
 *  +----------------------------------------------+
 *  | Content (grow)                               |
 *  |  +----------------------------------------+  |
 *  |  | TextArea (multi-line, grow)           |  |
 *  |  +----------------------------------------+  |
 *  +----------------------------------------------+
 *  | ActionBar: [Send] [Position] [Cancel] Len:x |
 *  +----------------------------------------------+
 *
 * Tree view:
 * - container(root, column)
 * - top_bar (widget host on container)
 * - content (column, grow=1, not scrollable)
 *   - textarea (grow=1)
 * - action_bar (row)
 *   - send_btn
 *   - send_label
 *   - position_btn
 *   - position_label
 *   - cancel_btn
 *   - cancel_label
 *   - len_label
 */
#include "ui/screens/chat/chat_compose_layout.h"

#include <algorithm>
#include <string>

#include "ui/assets/fonts/font_utils.h"
#include "ui/input/cardputer_softkeys.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"

namespace chat::ui::compose::layout
{

static lv_obj_t* create_btn_with_label(lv_obj_t* parent, int w, int h, const char* text)
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_size(btn, w, h);

    lv_obj_t* label = lv_label_create(btn);
    lv_obj_set_user_data(btn, label);
    ::ui::i18n::set_label_text(label, text);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x3A2A1A), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_center(label);
    return btn;
}

void create(lv_obj_t* parent, const Spec& spec, Widgets& w, ::ui::skin::Layout plan)
{
    const auto& profile = ::ui::page_profile::current();
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    (void)spec;
    const int button_height = 20;
    const int action_bar_height = 26;
    const int send_width = 50;
    const int position_width = 52;
    const int cancel_width = 54;
    const int content_pad = 4;
    const int content_row_pad = 3;
    const int action_pad_lr = 4;
    const int action_pad_tb = 2;
    const int button_gap = 4;
#else
    const int button_height = std::max(spec.btn_h, static_cast<int>(profile.filter_button_height));
    const int action_bar_height = std::max(spec.action_bar_h, button_height + 16);
    const int send_width = std::max(spec.send_w, profile.large_touch_hitbox ? 108 : spec.send_w);
    const int position_width = std::max(spec.position_w, profile.large_touch_hitbox ? 124 : spec.position_w);
    const int cancel_width = std::max(spec.cancel_w, profile.large_touch_hitbox ? 108 : spec.cancel_w);
    const int content_pad = std::max(spec.content_pad, static_cast<int>(profile.content_pad_left));
    const int content_row_pad = std::max(spec.content_row_pad, profile.large_touch_hitbox ? 8 : spec.content_row_pad);
    const int action_pad_lr = std::max(spec.action_pad_lr, profile.large_touch_hitbox ? 14 : spec.action_pad_lr);
    const int action_pad_tb = std::max(spec.action_pad_tb, profile.large_touch_hitbox ? 6 : spec.action_pad_tb);
    const int button_gap = std::max(spec.btn_gap, profile.large_touch_hitbox ? 12 : spec.btn_gap);
#endif

    w.container = lv_obj_create(parent);
    lv_obj_set_size(w.container, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(w.container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(w.container, plan.gap(), 0);

    ::ui::widgets::TopBarConfig top_bar_cfg{};
    top_bar_cfg.height = profile.top_bar_height;
    ::ui::widgets::top_bar_init(w.top_bar, w.container, top_bar_cfg);

    w.content = lv_obj_create(w.container);
    lv_obj_set_size(w.content, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(w.content, 1);
    lv_obj_set_flex_flow(w.content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(w.content, content_row_pad, 0);
    lv_obj_set_style_pad_all(w.content, content_pad, 0);
    lv_obj_clear_flag(w.content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(w.content, LV_SCROLLBAR_MODE_OFF);

    w.textarea = lv_textarea_create(w.content);
    lv_obj_set_width(w.textarea, LV_PCT(100));
    lv_obj_set_flex_grow(w.textarea, 1);
    if (const auto* design = ::ui::skin::design(); design && !plan.native())
    {
        // LVGL draws the caret as the left border, independent of the
        // textarea's text color. Keep it steady while the editor owns focus.
        const auto cursor = LV_PART_CURSOR | LV_STATE_FOCUSED;
        const int fill = lv_color_luminance(::ui::skin::pigment(design->focus.fill));
        auto ink = ::ui::skin::pigment(design->focus.ink);
        const int delta = lv_color_luminance(ink) - fill;
        if (delta > -96 && delta < 96) ink = fill < 128 ? lv_color_white() : lv_color_black();
        lv_obj_set_style_border_color(w.textarea, ink, cursor);
        lv_obj_set_style_border_width(w.textarea, 2, cursor);
        lv_obj_set_style_border_side(w.textarea, LV_BORDER_SIDE_LEFT, cursor);
        lv_obj_set_style_anim_duration(w.textarea, 0, cursor);
    }
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    lv_obj_set_style_pad_all(w.textarea, 4, 0);
    auto* keyboard_hint = lv_label_create(w.content);
    const auto mode = DraftMode(plan.interaction());
    if (mode == DraftMode::Standard)
        ::ui::i18n::set_label_text(keyboard_hint, "Ctrl+Enter Send / Tab controls");
    else
    {
        const auto* action = mode == DraftMode::Review ? ::ui::i18n::tr("Review") : ::ui::i18n::tr("Actions");
        ::ui::i18n::set_label_text_raw(keyboard_hint, (std::string("Ctrl+Enter ") + action).c_str());
    }
    lv_obj_set_style_text_font(keyboard_hint, ::ui::page_profile::resolve_tiny_font(), 0);
    lv_obj_set_style_text_color(keyboard_hint, lv_color_hex(0x6A5646), 0);
#endif

    w.action_bar = lv_obj_create(w.container);
    lv_obj_set_size(w.action_bar, LV_PCT(100), action_bar_height);
    lv_obj_set_style_pad_left(w.action_bar, action_pad_lr, 0);
    lv_obj_set_style_pad_right(w.action_bar, action_pad_lr, 0);
    lv_obj_set_style_pad_top(w.action_bar, action_pad_tb, 0);
    lv_obj_set_style_pad_bottom(w.action_bar, action_pad_tb, 0);

    lv_obj_set_flex_flow(w.action_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w.action_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    w.send_btn = create_btn_with_label(w.action_bar, send_width, button_height, "Send");
    lv_obj_set_style_pad_right(w.send_btn, button_gap, 0);

    w.position_btn = create_btn_with_label(w.action_bar, position_width, button_height, "Position");
    if (plan.interaction())
        lv_obj_set_style_pad_hor(w.position_btn, 2, 0);
    else
        lv_obj_set_style_pad_right(w.position_btn, button_gap, 0);

    w.cancel_btn = create_btn_with_label(w.action_bar, cancel_width, button_height, "Cancel");
    if (plan.reverse())
    {
        lv_obj_move_to_index(w.action_bar, lv_obj_get_index(w.content));
    }
    if (plan.rank(2) > plan.rank(3))
    {
        // Keep Position between the same two actions and leave focus order alone.
        const auto first = lv_obj_get_index(w.send_btn);
        lv_obj_move_to_index(w.send_btn, lv_obj_get_index(w.cancel_btn));
        lv_obj_move_to_index(w.cancel_btn, first);
    }
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    lv_obj_set_style_pad_column(w.action_bar, button_gap, 0);
    for (auto* button : {w.send_btn, w.position_btn, w.cancel_btn})
    {
        lv_obj_set_style_pad_left(button, 3, 0);
        lv_obj_set_style_pad_right(button, 3, 0);
        lv_obj_set_style_pad_top(button, 1, 0);
        lv_obj_set_style_pad_bottom(button, 1, 0);
        lv_obj_set_style_text_font(button, ::ui::page_profile::resolve_caption_font(), 0);
    }
#endif

    if (plan.native())
    {
        lv_obj_t* spacer = lv_obj_create(w.action_bar);
        lv_obj_set_size(spacer, 1, 1);
        lv_obj_set_flex_grow(spacer, 1);
        lv_obj_clear_flag(spacer, LV_OBJ_FLAG_SCROLLABLE);
    }

    w.len_label = lv_label_create(w.action_bar);
    ::ui::i18n::set_label_text_fmt(w.len_label, "Remain: %u", 233U);
    lv_obj_set_style_text_color(w.len_label, lv_color_hex(0x6A5646), 0);
    if (!plan.native())
    {
        // The optional Position/Voice button leaves little room at 320 px.
        // Let the counter occupy the spacer and wrap, preserving editor height.
        lv_obj_set_style_pad_column(w.action_bar, 4, 0);
#if !defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        lv_obj_set_width(w.len_label, 1);
        lv_obj_set_flex_grow(w.len_label, 1);
#endif
        lv_label_set_long_mode(w.len_label, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(w.len_label, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(w.len_label, ::ui::page_profile::resolve_tiny_font(), 0);
    }
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    ::ui::input::cardputer::softkeys::install_row(w.action_bar);
    ::ui::input::cardputer::softkeys::bind_button(w.action_bar, w.send_btn, 0);
    ::ui::input::cardputer::softkeys::bind_button(w.action_bar, w.position_btn, 1);
    ::ui::input::cardputer::softkeys::bind_button(w.action_bar, w.cancel_btn, 4);
    // Length is information, outside the physical action-key row.
    lv_obj_set_parent(w.len_label, w.content);
    // The editor stacks controls vertically. A horizontal spacer's width
    // and grow factor would turn the counter into a one-pixel column.
    lv_obj_set_size(w.len_label, LV_PCT(100), LV_SIZE_CONTENT);
    lv_label_set_long_mode(w.len_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(w.len_label, ::ui::page_profile::resolve_tiny_font(), 0);
#endif
}

} // namespace chat::ui::compose::layout

#endif
