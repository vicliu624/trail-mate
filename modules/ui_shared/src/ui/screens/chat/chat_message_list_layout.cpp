#if !defined(ARDUINO_T_WATCH_S3)
/**
 * @file chat_message_list_layout.cpp
 * @brief Layout (structure only) for ChatMessageListScreen
 */

#include "ui/screens/chat/chat_message_list_layout.h"
#include "chat_interaction.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/info_card.h"
#include "ui/components/page_layout.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/chat/chat_message_list_styles.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace chat::ui::layout
{
namespace
{

constexpr int kPanelGap = 0;

struct Metrics
{
    int filter_panel_width = 80;
    int filter_button_height = 28;
    int list_item_height = 28;
    int name_x = 10;
    int name_width = 96;
    int preview_x = 112;
    int preview_width = 112;
    int unread_x = 42;
    int unread_width = 28;
    int time_x = 10;
    int time_width = 38;
};

Metrics current_metrics()
{
    const auto& profile = ::ui::page_profile::current();
    Metrics metrics{};
    metrics.filter_panel_width = profile.filter_panel_width;
    metrics.filter_button_height = profile.filter_button_height;
    metrics.list_item_height = profile.list_item_height;
    if (profile.large_touch_hitbox)
    {
        metrics.name_x = 16;
        metrics.name_width = 146;
        metrics.preview_x = 170;
        metrics.preview_width = 236;
        metrics.unread_x = 72;
        metrics.unread_width = 44;
        metrics.time_x = 16;
        metrics.time_width = 52;
    }
    else
    {
        metrics.filter_panel_width =
            ::ui::page_profile::is_dense()
                ? metrics.filter_panel_width
                : std::max(metrics.filter_panel_width, 104);
    }
    return metrics;
}

const char* broadcast_filter_text()
{
    return ::ui::page_profile::current().large_touch_hitbox ? "Broadcast" : "Bcast";
}

std::string truncate_preview(const std::string& text)
{
    std::string one_line = text;
    for (char& ch : one_line)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t')
        {
            ch = ' ';
        }
    }

    const size_t kMaxPreviewBytes = interaction::inbox() == interaction::Inbox::Preview
                                        ? 64U
                                        : (::ui::page_profile::current().large_touch_hitbox ? 42U : 24U);
    if (one_line.size() <= kMaxPreviewBytes)
    {
        return one_line;
    }

    auto utf8_char_bytes = [](unsigned char lead) -> size_t
    {
        if ((lead & 0x80U) == 0)
        {
            return 1;
        }
        if ((lead & 0xE0U) == 0xC0U)
        {
            return 2;
        }
        if ((lead & 0xF0U) == 0xE0U)
        {
            return 3;
        }
        if ((lead & 0xF8U) == 0xF0U)
        {
            return 4;
        }
        return 1;
    };

    size_t safe_len = 0;
    while (safe_len < one_line.size())
    {
        const size_t next = utf8_char_bytes(static_cast<unsigned char>(one_line[safe_len]));
        if (safe_len + next > kMaxPreviewBytes)
        {
            break;
        }
        safe_len += next;
    }
    if (safe_len == 0)
    {
        safe_len = kMaxPreviewBytes;
    }

    std::string out = one_line.substr(0, safe_len);
    out.append("...");
    return out;
}

void replace_all(std::string& text, const char* from, const char* to)
{
    if (!from || !to || !*from)
    {
        return;
    }

    std::string::size_type pos = 0;
    const std::string from_text(from);
    const std::string to_text(to);
    while ((pos = text.find(from_text, pos)) != std::string::npos)
    {
        text.replace(pos, from_text.size(), to_text);
        pos += to_text.size();
    }
}

std::string compact_list_name(const std::string& name)
{
    std::string compact = name;
    for (char& ch : compact)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t')
        {
            ch = ' ';
        }
    }

    if (!::ui::components::info_card::use_tdeck_layout())
    {
        return compact;
    }

    replace_all(compact, ::ui::i18n::tr("Broadcast"), ::ui::i18n::tr("Bcast"));
    replace_all(compact, "Primary", "Pri");
    replace_all(compact, "Secondary", "Sec");
    return compact;
}

std::string build_list_title(const chat::ConversationMeta& conv)
{
    return compact_list_name(conv.name);
}

void style_filter_label(lv_obj_t* label)
{
    if (!label)
    {
        return;
    }

    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    ::ui::fonts::apply_localized_font(label, lv_label_get_text(label), ::ui::fonts::ui_chrome_font());
    lv_obj_set_style_text_color(label, lv_color_hex(0x3A2A1A), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
}

void apply_single_line(lv_obj_t* label)
{
    if (!label)
    {
        return;
    }

    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    ::ui::components::info_card::apply_single_line_label(label);
}

lv_obj_t* create_root(lv_obj_t* parent)
{
    return ::ui::components::page_layout::create_root(parent);
}

lv_obj_t* create_content(lv_obj_t* parent)
{
    return ::ui::components::page_layout::create_content_row(parent);
}

lv_obj_t* create_filter_panel(lv_obj_t* parent,
                              lv_obj_t** direct_btn,
                              lv_obj_t** broadcast_btn,
                              lv_obj_t** team_btn)
{
    const auto& profile = ::ui::page_profile::current();
    const Metrics metrics = current_metrics();

    ::ui::components::page_layout::MenuPanelSpec panel_spec;
    panel_spec.width = metrics.filter_panel_width;
    panel_spec.pad_row = profile.filter_panel_pad_row;
    lv_obj_t* panel = ::ui::components::page_layout::create_menu_panel(parent, panel_spec);

    lv_obj_t* direct = lv_btn_create(panel);
    lv_obj_set_size(direct, LV_PCT(100), metrics.filter_button_height);
    ::ui::components::page_layout::make_non_scrollable(direct);
    lv_obj_t* direct_label = lv_label_create(direct);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    ::ui::i18n::set_label_text(direct_label, "All");
#else
    ::ui::i18n::set_label_text(direct_label, "Direct");
#endif
    style_filter_label(direct_label);
    lv_obj_center(direct_label);
    chat::ui::message_list::styles::apply_filter_label(direct_label);

    lv_obj_t* broadcast = lv_btn_create(panel);
    lv_obj_set_size(broadcast, LV_PCT(100), metrics.filter_button_height);
    ::ui::components::page_layout::make_non_scrollable(broadcast);
    lv_obj_t* broadcast_label = lv_label_create(broadcast);
    ::ui::i18n::set_label_text(broadcast_label, broadcast_filter_text());
    style_filter_label(broadcast_label);
    lv_obj_center(broadcast_label);
    chat::ui::message_list::styles::apply_filter_label(broadcast_label);

    lv_obj_t* team = lv_btn_create(panel);
    lv_obj_set_size(team, LV_PCT(100), metrics.filter_button_height);
    ::ui::components::page_layout::make_non_scrollable(team);
    lv_obj_t* team_label = lv_label_create(team);
    ::ui::i18n::set_label_text(team_label, "Team");
    style_filter_label(team_label);
    lv_obj_center(team_label);
    chat::ui::message_list::styles::apply_filter_label(team_label);
    lv_obj_add_flag(team, LV_OBJ_FLAG_HIDDEN);

    if (direct_btn) *direct_btn = direct;
    if (broadcast_btn) *broadcast_btn = broadcast;
    if (team_btn) *team_btn = team;
    return panel;
}

void settle_tile_page(lv_event_t* event)
{
    auto* panel = lv_event_get_current_target_obj(event);
    if (lv_event_get_target_obj(event) != panel || lv_obj_get_child_count(panel) < 5) return;
    const auto* device = lv_indev_active();
    if (device && lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER) return;

    // Align a drag with the nearest two-row page, including a short last page.
    // LV_SCROLL_SNAP_START snaps every focused row and splits a keyboard page.
    auto* tile = lv_obj_get_child_by_type(panel, 0, &lv_obj_class);
    if (!tile) return;
    const auto height = lv_obj_get_height(tile) * 2;
    const auto current = lv_obj_get_scroll_y(panel);
    const auto remaining = lv_obj_get_scroll_bottom(panel);
    if (height <= 0 || current <= 0 || remaining <= 0) return;
    const auto previous = current % height;
    const auto next = std::min(height - previous, remaining);
    if (previous) lv_obj_scroll_to_y(panel, current + (previous < next ? -previous : next), LV_ANIM_OFF);
}

int ledger_row_height(lv_obj_t* panel)
{
    const int minimum = ::ui::page_profile::current().large_touch_hitbox ? 44 : 27;
    const int available = lv_obj_get_content_height(panel);
    return std::max(minimum, available / std::max(1, available / minimum));
}

void fit_ledger_rows(lv_event_t* event)
{
    auto* panel = lv_event_get_current_target_obj(event);
    if (lv_event_get_target_obj(event) != panel) return;
    const auto height = ledger_row_height(panel);
    const auto count = lv_obj_get_child_count(panel);
    for (uint32_t i = 0; i < count; ++i)
    {
        auto* item = lv_obj_get_child(panel, i);
        if (lv_obj_check_type(item, &lv_obj_class) && lv_obj_has_flag(item, LV_OBJ_FLAG_CLICKABLE))
            lv_obj_set_style_min_height(item, height, 0);
    }
}

lv_obj_t* create_list_panel(lv_obj_t* parent)
{
    const auto& profile = ::ui::page_profile::current();

    ::ui::components::page_layout::MainPanelSpec panel_spec;
    panel_spec.pad_all = profile.large_touch_hitbox ? 6 : 3;
    panel_spec.pad_row = profile.list_panel_pad_row;
    panel_spec.pad_left = profile.list_panel_pad_left;
    panel_spec.pad_right = profile.list_panel_pad_right;
    panel_spec.scrollbar_mode = LV_SCROLLBAR_MODE_AUTO;
    auto* panel = ::ui::components::page_layout::create_main_panel(parent, panel_spec);
    const auto mode = interaction::inbox();
    if (mode != interaction::Inbox::Default) ::ui::skin::mark_input_panel(panel);
    if (mode == interaction::Inbox::Preview) lv_obj_set_style_pad_row(panel, 2, 0);
    if (mode == interaction::Inbox::Tiles)
    {
        lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_column(panel, 0, 0);
        lv_obj_set_scroll_dir(panel, LV_DIR_VER);
        lv_obj_add_event_cb(panel, settle_tile_page, LV_EVENT_SCROLL_END, nullptr);
    }
    if (mode == interaction::Inbox::Tiles || mode == interaction::Inbox::Ledger)
        lv_obj_set_style_pad_row(panel, 0, 0);
    if (mode == interaction::Inbox::Ledger)
        lv_obj_add_event_cb(panel, fit_ledger_rows, LV_EVENT_SIZE_CHANGED, nullptr);
    return panel;
}

} // namespace

MessageListLayout create_layout(lv_obj_t* parent)
{
    MessageListLayout w{};
    w.root = create_root(parent);
    w.content = create_content(w.root);
    w.filter_panel = create_filter_panel(w.content, &w.direct_btn, &w.broadcast_btn, &w.team_btn);
    w.list_panel = create_list_panel(w.content);
    return w;
}

MessageItemWidgets create_message_item(lv_obj_t* parent)
{
    const Metrics metrics = current_metrics();

    MessageItemWidgets w{};
    w.btn = lv_obj_create(parent);
    lv_obj_add_flag(w.btn, LV_OBJ_FLAG_CLICKABLE);
    const auto mode = interaction::inbox();
    if (mode != interaction::Inbox::Default)
    {
        const bool tiles = mode == interaction::Inbox::Tiles;
        const bool ledger = mode == interaction::Inbox::Ledger;
        ::ui::components::page_layout::make_non_scrollable(w.btn);
        ::ui::skin::mark_card(w.btn);
        lv_obj_set_size(w.btn, tiles ? LV_PCT(50) : LV_PCT(100), tiles ? LV_PCT(50) : LV_SIZE_CONTENT);
        if (!tiles)
        {
            const auto height = ledger ? ledger_row_height(parent)
                                       : (::ui::page_profile::current().large_touch_hitbox ? 44 : 30);
            lv_obj_set_style_min_height(w.btn, height, 0);
        }
        lv_obj_set_style_pad_hor(w.btn, tiles ? 4 : 6, 0);
        lv_obj_set_style_pad_ver(w.btn, ledger ? 1 : 4, 0);
        lv_obj_set_style_pad_row(w.btn, tiles ? 5 : 2, 0);
        lv_obj_set_style_pad_column(w.btn, 4, 0);
        lv_obj_set_flex_flow(w.btn, ledger ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(w.btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        w.name_label = lv_label_create(w.btn);
        w.preview_label = lv_label_create(w.btn);
        w.time_label = lv_label_create(w.btn);
        w.unread_label = lv_label_create(w.btn);
        for (auto* label : {w.name_label, w.preview_label, w.time_label, w.unread_label})
            lv_obj_add_flag(label, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_flag(w.time_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(w.name_label, ledger ? LV_PCT(32) : LV_PCT(100));
        lv_obj_set_width(w.preview_label, ledger ? 0 : LV_PCT(100));
        if (ledger)
        {
            lv_obj_set_flex_grow(w.preview_label, 1);
        }
        else
        {
            lv_obj_add_flag(w.unread_label, LV_OBJ_FLAG_IGNORE_LAYOUT);
            lv_obj_align(w.unread_label, LV_ALIGN_TOP_RIGHT, 0, 0);
        }
        if (mode == interaction::Inbox::Preview) lv_obj_add_flag(w.preview_label, LV_OBJ_FLAG_HIDDEN);
        ::ui::skin::mark_data_color(w.unread_label);
    }
    else if (::ui::components::info_card::use_tdeck_layout())
    {
        ::ui::components::info_card::ContentOptions options{};
        options.header_meta = true;
        options.body_meta = true;
        ::ui::components::info_card::configure_item(w.btn, metrics.list_item_height);
        // A two-line card must also fit the unread badge at the active font size.
        if (!::ui::skin::layout(::ui::skin::Route::ChatInbox).native())
        {
            lv_obj_set_height(w.btn, LV_SIZE_CONTENT);
        }
        const auto slots = ::ui::components::info_card::create_content(w.btn, options);
        w.name_label = slots.header_main_label;
        w.time_label = slots.header_meta_label;
        w.preview_label = slots.body_main_label;
        w.unread_label = slots.body_meta_label;
        if (w.time_label)
        {
            lv_obj_add_flag(w.time_label, LV_OBJ_FLAG_HIDDEN);
        }
    }
    else
    {
        lv_obj_set_size(w.btn, LV_PCT(100), metrics.list_item_height);
        ::ui::components::page_layout::make_non_scrollable(w.btn);
        lv_obj_set_flex_flow(w.btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(w.btn,
                              LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_left(w.btn, metrics.name_x, LV_PART_MAIN);
        lv_obj_set_style_pad_right(w.btn, 6, LV_PART_MAIN);
        lv_obj_set_style_pad_column(w.btn, 6, LV_PART_MAIN);

        w.name_label = lv_label_create(w.btn);
        lv_obj_add_flag(w.name_label, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_width(w.name_label, metrics.name_width);
        apply_single_line(w.name_label);

        w.preview_label = lv_label_create(w.btn);
        lv_obj_add_flag(w.preview_label, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_width(w.preview_label, 0);
        lv_obj_set_flex_grow(w.preview_label, 1);
        apply_single_line(w.preview_label);

        w.time_label = lv_label_create(w.btn);
        lv_obj_add_flag(w.time_label, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_flag(w.time_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(w.time_label, 0);
        lv_obj_set_style_text_align(w.time_label, LV_TEXT_ALIGN_RIGHT, 0);
        apply_single_line(w.time_label);

        w.unread_label = lv_label_create(w.btn);
        lv_obj_add_flag(w.unread_label, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_width(w.unread_label, LV_SIZE_CONTENT);
        lv_obj_set_style_text_align(w.unread_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(w.unread_label, LV_LABEL_LONG_CLIP);
    }

    return w;
}

void populate_message_item(const MessageItemWidgets& widgets,
                           const chat::ConversationMeta& conv)
{
    const bool use_info_card = ::ui::components::info_card::use_tdeck_layout();

    const std::string title = build_list_title(conv);
    lv_label_set_text(widgets.name_label, title.c_str());
    ::ui::fonts::apply_chat_content_font(widgets.name_label, title.c_str());
    if (use_info_card)
    {
        ::ui::components::info_card::apply_single_line_label(widgets.name_label);
    }
    else
    {
        apply_single_line(widgets.name_label);
    }

    const std::string preview = truncate_preview(conv.preview);
    lv_label_set_text(widgets.preview_label, preview.c_str());
    ::ui::fonts::apply_chat_content_font(widgets.preview_label, preview.c_str());
    const auto mode = interaction::inbox();
    if (mode == interaction::Inbox::Preview)
    {
        lv_label_set_long_mode(widgets.preview_label, LV_LABEL_LONG_WRAP);
        lv_obj_set_height(widgets.preview_label, LV_SIZE_CONTENT);
    }
    else if (use_info_card)
    {
        ::ui::components::info_card::apply_single_line_label(widgets.preview_label);
    }
    else
    {
        apply_single_line(widgets.preview_label);
    }

    if (widgets.time_label)
    {
        lv_label_set_text(widgets.time_label, "");
        lv_obj_add_flag(widgets.time_label, LV_OBJ_FLAG_HIDDEN);
    }

    if (conv.unread > 0)
    {
        if (mode != interaction::Inbox::Default)
        {
            if (const auto* design = ::ui::skin::design())
            {
                // Use the package's contrast-checked alert pair on any card state.
                lv_obj_set_style_bg_color(widgets.unread_label, ::ui::skin::pigment(design->failed.fill), 0);
                lv_obj_set_style_text_color(widgets.unread_label, ::ui::skin::pigment(design->failed.ink), 0);
            }
        }
        char unread_str[16];
        std::snprintf(unread_str, sizeof(unread_str), "%d", conv.unread);
        lv_label_set_text(widgets.unread_label, unread_str);
        lv_obj_clear_flag(widgets.unread_label, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_label_set_text(widgets.unread_label, "");
        lv_obj_add_flag(widgets.unread_label, LV_OBJ_FLAG_HIDDEN);
    }
    ::ui::fonts::apply_localized_font(
        widgets.unread_label, lv_label_get_text(widgets.unread_label), ::ui::fonts::ui_chrome_font());
    lv_label_set_long_mode(widgets.unread_label, LV_LABEL_LONG_CLIP);
    if (mode == interaction::Inbox::Preview || mode == interaction::Inbox::Tiles)
    {
        // Reserve the badge's measured width even for multi-digit unread counts.
        const auto* font = lv_obj_get_style_text_font(widgets.unread_label, LV_PART_MAIN);
        lv_point_t badge{};
        if (conv.unread > 0)
            lv_text_get_size(&badge, lv_label_get_text(widgets.unread_label), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const auto reserve = conv.unread > 0 ? badge.x + 16 : 0;
        if (mode == interaction::Inbox::Tiles)
        {
            // The title and its count share a baseline. The vertical stack
            // is centered, so the preview height determines the title offset.
            const auto* preview = lv_obj_get_style_text_font(widgets.preview_label, LV_PART_MAIN);
            const auto gap = lv_obj_get_style_pad_row(widgets.btn, LV_PART_MAIN);
            lv_obj_align(widgets.unread_label, LV_ALIGN_LEFT_MID, 0, -(lv_font_get_line_height(preview) + gap) / 2);
            lv_obj_set_style_pad_left(widgets.name_label, reserve, 0);
        }
        else
        {
            lv_obj_set_style_pad_right(widgets.name_label, reserve, 0);
        }
    }
}

lv_obj_t* create_placeholder(lv_obj_t* parent)
{
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
    return label;
}

} // namespace chat::ui::layout

#endif
