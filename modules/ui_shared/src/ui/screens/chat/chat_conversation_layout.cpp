#if !defined(ARDUINO_T_WATCH_S3)
/**
 * @file chat_conversation_layout.cpp
 * @brief Layout (structure only) for ChatConversationScreen
 *
 * UI Wireframe / Layout Tree
 * --------------------------------------------------------------------
 *
 * Root Container (COLUMN, full screen)
 *
 *  +----------------------------------------------------------------+
 *  | TopBar widget (fixed height)                                   |
 *  | +------------------------------------------------------------+ |
 *  | | < Back     (Title)                     (Status/...)       | |
 *  | +------------------------------------------------------------+ |
 *  |                                                                |
 *  | BodyRow (ROW, flex-grow = 1)                                   |
 *  | +------------------------------------------------------------+ |
 *  | | Optional location map panel + RightColumn                   | |
 *  | | RightColumn: MsgList(grow=1) + ActionBar(fixed height)      | |
 *  | +------------------------------------------------------------+ |
 *  +----------------------------------------------------------------+
 *
 * Tree view:
 * Root(COL)
 * - TopBar(widget)    // created by top_bar_init(top_bar_, root)
 * - BodyRow(ROW, grow=1)
 *   - LocationPanel(optional)
 *   - RightColumn(COL, grow=1)
 *     - MsgList(COL, scroll V, grow=1)
 *       - MsgRow*(repeat, ROW, full)
 *         - Bubble(COL, content) -> TextLabel(WRAP)
 *     - ActionBar(ROW, fixed=30) -> ComposeBtn -> ComposeLabel
 *
 * Notes:
 * - Structure/layout only: create objects, set size/flex/align/flags.
 * - Visual style (colors/radius/padding) lives in styles.*.
 */

#include "ui/screens/chat/chat_conversation_layout.h"
#include "chat_interaction.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/input/cardputer_softkeys.h"
#include "ui/input/pager_navigation.h"
#include "ui/page/page_profile.h"
#include "ui/theme/design.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"
#include <cstdio>
#include <cstring>

namespace chat::ui::layout
{

static void make_non_scrollable(lv_obj_t* obj)
{
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
}

static void make_plain_container(lv_obj_t* obj)
{
    make_non_scrollable(obj);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
}

static lv_obj_t* create_action_bar_spacer(lv_obj_t* parent)
{
    lv_obj_t* spacer = lv_obj_create(parent);
    lv_obj_set_size(spacer, 0, LV_PCT(100));
    lv_obj_set_flex_grow(spacer, 1);
    make_plain_container(spacer);
    return spacer;
}

static void style_help_chip(lv_obj_t* chip,
                            const ::ui::page_profile::PageLayoutProfile& profile)
{
    lv_obj_set_size(chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(chip, lv_color_hex(0xFFE36E), 0);
    lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(chip, 1, 0);
    lv_obj_set_style_border_color(chip, lv_color_hex(0xC28700), 0);
    lv_obj_set_style_radius(chip, 10, 0);
    lv_obj_set_style_shadow_width(chip, 0, 0);
    lv_obj_set_style_pad_left(chip, profile.dense ? 6 : 8, 0);
    lv_obj_set_style_pad_right(chip, profile.dense ? 6 : 8, 0);
    lv_obj_set_style_pad_top(chip, profile.dense ? 2 : 3, 0);
    lv_obj_set_style_pad_bottom(chip, profile.dense ? 2 : 3, 0);
    lv_obj_set_style_min_height(
        chip,
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        18,
#else
        ::ui::page_profile::resolve_control_button_height() - (profile.dense ? 4 : 6),
#endif
        0);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    lv_obj_set_style_pad_top(chip, 1, 0);
    lv_obj_set_style_pad_bottom(chip, 1, 0);
    lv_obj_set_style_radius(chip, 3, 0);
#endif
    make_non_scrollable(chip);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_CLICKABLE);
}

static void fit_log_viewport(lv_event_t* event)
{
    auto* column = lv_event_get_current_target_obj(event);
    auto* list = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    auto* bar = static_cast<lv_obj_t*>(lv_obj_get_user_data(column));
    if (!list || !bar) return;
    const auto line = lv_font_get_line_height(::ui::fonts::ui_chrome_font());
    const auto available = lv_obj_get_content_height(column) - lv_obj_get_height(bar) -
                           lv_obj_get_style_pad_row(column, LV_PART_MAIN);
    if (!line || available < line) return;
    const auto height = available - available % line;
    if (height != lv_obj_get_style_max_height(list, LV_PART_MAIN))
        lv_obj_set_style_max_height(list, height, 0);
}

static void settle_card(lv_event_t* event)
{
    auto* list = lv_event_get_current_target_obj(event);
    if (lv_event_get_target_obj(event) != list) return;
    const auto* device = lv_indev_active();
    if (device && lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER) return;
    const auto current = lv_obj_get_scroll_y(list);
    const auto height = lv_obj_get_content_height(list);
    if (current <= 0 || height <= 0 || lv_obj_get_scroll_bottom(list) <= 0) return;

    // Snap only a viewport straddling two cards. Never snap away the
    // middle of a long, wrapped message while the reader is scrolling it.
    const auto count = lv_obj_get_child_count(list);
    for (uint32_t i = 1; i < count; ++i)
    {
        const auto top = lv_obj_get_y(lv_obj_get_child(list, i));
        if (top <= current) continue;
        if (top - current < height)
            lv_obj_scroll_to_y(list, top - current > height / 2 ? top - height : top, LV_ANIM_OFF);
        return;
    }
}

static void update_card_position(lv_event_t* event)
{
    auto* list = lv_event_get_current_target_obj(event);
    auto* position = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    const auto count = lv_obj_get_child_count(list);
    const auto y = lv_obj_get_scroll_y(list);
    const auto center = y + lv_obj_get_content_height(list) / 2;
    unsigned page = count;
    while (page > 1 && lv_obj_get_y(lv_obj_get_child(list, page - 1)) > center) --page;
    char text[36]{};
    if (count)
        std::snprintf(text, sizeof(text), "%s %u/%u %s", y > 0 ? LV_SYMBOL_UP : "",
                      page, static_cast<unsigned>(count), lv_obj_get_scroll_bottom(list) > 0 ? LV_SYMBOL_DOWN : "");
    if (std::strcmp(lv_label_get_text(position), text)) lv_label_set_text(position, text);
}

ConversationWidgets create_conversation_base(lv_obj_t* parent)
{
    ConversationWidgets w{};
    const auto& profile = ::ui::page_profile::current();

    // Root container (full screen, column)
    w.root = lv_obj_create(parent);
    lv_obj_set_size(w.root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(w.root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(w.root, 0, 0);
    make_non_scrollable(w.root);

    // Body row holds the optional location panel plus the message/actions column.
    w.body_row = lv_obj_create(w.root);
    lv_obj_set_width(w.body_row, LV_PCT(100));
    lv_obj_set_flex_grow(w.body_row, 1);
    lv_obj_set_flex_flow(w.body_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(w.body_row, 0, 0);
    lv_obj_set_style_pad_row(w.body_row, 0, 0);
    make_plain_container(w.body_row);

    w.right_column = lv_obj_create(w.body_row);
    lv_obj_set_width(w.right_column, 1);
    lv_obj_set_height(w.right_column, LV_PCT(100));
    lv_obj_set_flex_grow(w.right_column, 1);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatConversation);
    lv_obj_set_flex_flow(w.right_column, plan.reverse() ? LV_FLEX_FLOW_COLUMN_REVERSE : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(w.right_column, plan.gap(), 0);
    make_plain_container(w.right_column);

    // Msg list (scrollable, grow=1)
    w.msg_list = lv_obj_create(w.right_column);
    lv_obj_set_width(w.msg_list, LV_PCT(100));
    lv_obj_set_flex_grow(w.msg_list, 1);
    lv_obj_set_flex_flow(w.msg_list, LV_FLEX_FLOW_COLUMN);

    // Allow vertical scroll only
    lv_obj_set_scroll_dir(w.msg_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(w.msg_list, LV_SCROLLBAR_MODE_OFF);
    if (plan.interaction()) lv_obj_remove_flag(w.msg_list, LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    if (interaction::conversation() == interaction::Conversation::Cards)
        lv_obj_add_event_cb(w.msg_list, settle_card, LV_EVENT_SCROLL_END, nullptr);

    // Action bar (fixed height)
    w.action_bar = lv_obj_create(w.right_column);
    lv_obj_set_size(w.action_bar, LV_PCT(100),
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
                    24);
#else
                    ::ui::page_profile::resolve_control_button_height() +
                        (profile.dense ? 2 : 2));
#endif
    lv_obj_set_flex_grow(w.action_bar, 0);
    lv_obj_set_flex_flow(w.action_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(w.action_bar,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    make_non_scrollable(w.action_bar);
    if (interaction::conversation() == interaction::Conversation::Log)
    {
        lv_obj_set_user_data(w.right_column, w.action_bar);
        lv_obj_add_event_cb(w.right_column, fit_log_viewport, LV_EVENT_LAYOUT_CHANGED, w.msg_list);
    }

    w.help_chip = lv_obj_create(w.action_bar);
    style_help_chip(w.help_chip, profile);
    w.help_label = lv_label_create(w.help_chip);
    lv_obj_set_width(w.help_label, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(w.help_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(w.help_label, lv_color_hex(0x3A2A1A), 0);
    lv_obj_set_style_text_font(
        w.help_label,
        profile.caption_font ? profile.caption_font : ::ui::page_profile::resolve_caption_font(),
        0);
    lv_label_set_long_mode(w.help_label, LV_LABEL_LONG_CLIP);
    lv_label_set_recolor(w.help_label, true);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    lv_label_set_text(w.help_label, "Help");
#else
    // Inline recolor spans bypass the display's label color mapping.
    lv_label_set_text(w.help_label, ::ui::skin::design() ? "Help" : ::ui::skin::console() ? "#FFC766 H#elp"
                                                                                          : "#D00000 H#elp");
#endif
    lv_obj_center(w.help_label);

    if (interaction::conversation() == interaction::Conversation::Cards)
    {
        // Reuse the spacer's slot, keeping one indicator for the whole list.
        auto* position = lv_label_create(w.action_bar);
        lv_obj_set_width(position, 0);
        lv_obj_set_flex_grow(position, 1);
        lv_obj_set_style_text_align(position, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(position, LV_FONT_DEFAULT, 0);
        lv_label_set_long_mode(position, LV_LABEL_LONG_CLIP);
        lv_label_set_text(position, "");
        lv_obj_add_event_cb(w.msg_list, update_card_position, LV_EVENT_LAYOUT_CHANGED, position);
        lv_obj_add_event_cb(w.msg_list, update_card_position, LV_EVENT_SCROLL_END, position);
    }
    else
    {
        create_action_bar_spacer(w.action_bar);
    }

    // Primary compose button
    w.reply_btn = lv_btn_create(w.action_bar);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    lv_obj_set_size(w.reply_btn, 54, 20);
    lv_obj_set_style_pad_all(w.reply_btn, 2, 0);
    lv_obj_set_style_text_font(w.reply_btn, ::ui::page_profile::resolve_caption_font(), 0);
#else
    lv_obj_set_size(w.reply_btn,
                    profile.dense ? 74 : 96,
                    ::ui::page_profile::resolve_control_button_height());
#endif
    make_non_scrollable(w.reply_btn);

    w.reply_label = lv_label_create(w.reply_btn);
    lv_obj_center(w.reply_label);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    ::ui::input::cardputer::softkeys::install_row(w.action_bar);
    ::ui::input::cardputer::softkeys::bind_button(w.action_bar, w.reply_btn, 0);
    lv_obj_add_flag(w.help_chip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(
        w.help_chip, [](lv_event_t* event)
        {
        auto* chip = lv_event_get_target_obj(event);
        auto* group = lv_group_get_default();
        if (group) ::ui::input::pager::open_help(chip, group); },
        LV_EVENT_CLICKED, nullptr);
    ::ui::input::cardputer::softkeys::bind_button(w.action_bar, w.help_chip, 4);
#endif

    return w;
}

lv_obj_t* create_message_row(lv_obj_t* msg_list_parent)
{
    lv_obj_t* row = lv_obj_create(msg_list_parent);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    // A card occupies a viewport, but can grow to keep long text accessible.
    const bool card = interaction::conversation() == interaction::Conversation::Cards;
    if (card) lv_obj_set_style_min_height(row, LV_PCT(100), 0);
    // LVGL starts the cross axis of a content-sized row at zero. Put the
    // card on the main vertical axis so shorter messages can be centered.
    lv_obj_set_flex_flow(row, card ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    make_non_scrollable(row);
    return row;
}

lv_obj_t* create_bubble(lv_obj_t* row_parent)
{
    lv_obj_t* bubble = lv_obj_create(row_parent);
    lv_obj_set_user_data(row_parent, bubble);
    lv_obj_set_flex_flow(bubble, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(bubble, LV_SIZE_CONTENT);
    lv_obj_set_height(bubble, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(bubble, 0);
    return bubble;
}

lv_obj_t* create_bubble_text(lv_obj_t* bubble_parent)
{
    lv_obj_t* label = lv_label_create(bubble_parent);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, LV_SIZE_CONTENT);
    return label;
}

lv_obj_t* create_bubble_time(lv_obj_t* bubble_parent)
{
    lv_obj_t* label = lv_label_create(bubble_parent);
    lv_obj_set_width(label, LV_SIZE_CONTENT);
    return label;
}

void align_message_row(lv_obj_t* row, bool is_self)
{
    const auto mode = interaction::conversation();
    if (mode == interaction::Conversation::Cards)
    {
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    else if (is_self && mode != interaction::Conversation::Log)
    {
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
    }
    else
    {
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
    }
}

void set_bubble_max_width(lv_obj_t* bubble, lv_coord_t max_w)
{
    lv_obj_set_style_max_width(bubble, max_w, LV_PART_MAIN);
    const auto mode = interaction::conversation();
    if (mode == interaction::Conversation::Log || mode == interaction::Conversation::Cards)
        lv_obj_set_width(bubble, max_w);
}

lv_coord_t get_msg_list_content_width(lv_obj_t* msg_list)
{
    return lv_obj_get_content_width(msg_list);
}

} // namespace chat::ui::layout

#endif
