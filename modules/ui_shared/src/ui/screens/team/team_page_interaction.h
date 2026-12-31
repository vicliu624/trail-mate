#pragma once

#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/team/team_page_input.h"
#include "ui/screens/team/team_page_lvgl_renderer.h"
#include "ui/screens/team/team_page_styles.h"
#include "ui/theme/design_style.h"
#include <algorithm>
#include <cstdint>
#include <string>

namespace team::ui::interaction
{
using Mode = TeamInteraction;

inline Mode resolve(TeamPage page, uint8_t code)
{
    if (page == TeamPage::Members)
    {
        if (code == 1) return Mode::Preview;
        if (code == 2) return Mode::Tiles;
        if (code == 3) return Mode::Ledger;
    }
    if (page == TeamPage::StatusInTeam || page == TeamPage::TeamHome ||
        page == TeamPage::StatusNotInTeam || page == TeamPage::MemberDetail)
    {
        if (code == 1) return Mode::Inspect;
        if (code == 2) return Mode::Pages;
        if (code == 3) return Mode::Commands;
    }
    return Mode::Native;
}

inline void settle_tiles(lv_event_t* event)
{
    auto* body = lv_event_get_current_target_obj(event);
    if (lv_event_get_target_obj(event) != body || lv_obj_get_child_count(body) < 5) return;
    auto* device = lv_indev_active();
    if (device && lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER) return;
    auto* tile = lv_obj_get_child_by_type(body, 0, &lv_button_class);
    if (!tile) return;
    const int page = lv_obj_get_height(tile) * 2;
    const int current = lv_obj_get_scroll_y(body);
    const int remaining = lv_obj_get_scroll_bottom(body);
    if (page <= 0 || current <= 0 || remaining <= 0) return;
    const int previous = current % page;
    const int next = std::min(page - previous, remaining);
    if (previous) lv_obj_scroll_to_y(body, current + (previous < next ? -previous : next), LV_ANIM_OFF);
}

inline void prepare(TeamPageLvglRendererContext& view, Mode mode, bool reverse)
{
    auto* body = view.body;
    auto* actions = view.actions;
    if (lv_obj_has_flag(body, ::ui::skin::kInputPanel))
    {
        // The same two containers also host unthemed system and confirmation pages.
        const auto& profile = ::ui::page_profile::current();
        lv_obj_remove_event_cb(body, settle_tiles);
        lv_obj_remove_flag(body, ::ui::skin::kInputPanel);
        lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLL_WITH_ARROW);
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_height(body, 0);
        lv_obj_remove_flag(actions, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        const auto height = std::max<int>(profile.list_item_height, ::ui::page_profile::resolve_control_button_height());
        lv_obj_set_size(actions, LV_PCT(100), height + (profile.dense ? 2 : 8));
    }
    if (mode == Mode::Native) return;
    ::ui::skin::mark_input_panel(body);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    if (mode == Mode::Preview || mode == Mode::Tiles || mode == Mode::Ledger)
        lv_obj_add_flag(actions, LV_OBJ_FLAG_HIDDEN);
    if (mode == Mode::Tiles)
    {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_add_event_cb(body, settle_tiles, LV_EVENT_SCROLL_END, nullptr);
    }
    if (mode == Mode::Commands)
    {
        lv_obj_set_height(body, LV_PCT(100));
        lv_obj_set_flex_flow(lv_obj_get_parent(body), reverse ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_size(actions, LV_PCT(43), LV_PCT(100));
    }
}

inline void show_section(lv_obj_t* button, bool second)
{
    auto* body = lv_obj_get_parent(button);
    const auto split = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button));
    const bool pages = lv_obj_get_index(button) == 0;
    for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i)
    {
        auto* child = lv_obj_get_child(body, i);
        if (child == button) continue;
        const bool visible = i > split ? second : !pages || !second;
        if (visible) lv_obj_remove_flag(child, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(child, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_state(button, LV_STATE_USER_1, second);
    for (uint32_t i = 0; i < lv_obj_get_child_count(button); ++i)
    {
        auto* label = lv_obj_get_child(button, i);
        if (bool(lv_obj_get_user_data(label)) == second) lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
    lv_obj_scroll_to_view(button, LV_ANIM_OFF);
}

inline void change_section(lv_event_t* event)
{
    auto* button = lv_event_get_current_target_obj(event);
    const bool next = lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED && lv_event_get_param(event)
                          ? *static_cast<bool*>(lv_event_get_param(event))
                          : !lv_obj_has_state(button, LV_STATE_USER_1);
    show_section(button, next);
}

inline void change_commands(lv_event_t* event)
{
    auto* button = lv_event_get_current_target_obj(event);
    auto* body = lv_obj_get_parent(button);
    auto* actions = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    auto* roster = static_cast<lv_obj_t*>(lv_obj_get_user_data(button));
    const bool open = lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED && lv_event_get_param(event)
                          ? *static_cast<bool*>(lv_event_get_param(event))
                          : lv_obj_has_flag(actions, LV_OBJ_FLAG_HIDDEN);
    if (open)
    {
        if (roster) lv_obj_add_flag(roster, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(actions, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        if (roster) lv_obj_remove_flag(roster, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(actions, LV_OBJ_FLAG_HIDDEN);
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(button); ++i)
    {
        auto* label = lv_obj_get_child(button, i);
        if (bool(lv_obj_get_user_data(label)) == open) lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
}

inline void add_command_drawer(TeamPageLvglRendererContext& view, TeamPage page)
{
    // Keep destructive commands out of the initial focus path, including
    // after cancelling a confirmation. The button also works without keys.
    auto* roster = page == TeamPage::TeamHome ? view.roster : nullptr;
    auto* button = lv_btn_create(view.body);
    style::apply_button_secondary(button);
    ::ui::skin::mark_card(button);
    lv_obj_set_size(button, LV_PCT(100), ::ui::page_profile::current().large_touch_hitbox ? 46 : 28);
    lv_obj_set_style_pad_all(button, 2, 0);
    lv_obj_move_to_index(button, 0);
    lv_obj_set_user_data(button, roster);
    for (bool open : {false, true})
    {
        auto* label = lv_label_create(button);
        const char* symbol = open ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT;
        lv_obj_set_user_data(label, open ? button : nullptr);
        if (open) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        const auto text = std::string(symbol) + "  " + ::ui::i18n::tr("Actions");
        ::ui::i18n::set_label_text_raw(label, text.c_str());
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 4, 0);
    }
    lv_obj_add_event_cb(button, change_commands, LV_EVENT_CLICKED, view.actions);
    lv_obj_add_event_cb(button, change_commands, LV_EVENT_VALUE_CHANGED, view.actions);

    lv_obj_add_flag(view.actions, LV_OBJ_FLAG_HIDDEN);
    view.focusables->insert(view.focusables->begin(), button);
    *view.default_focus = button;
}

inline void add_section(TeamPageLvglRendererContext& view, TeamPage page, bool pages)
{
    auto* body = view.body;
    const bool detail = page == TeamPage::MemberDetail;
    auto split = detail ? 3u : 2u;
    // Pairing availability belongs with the overview, not inside the roster.
    if (page == TeamPage::TeamHome && view.pairing_notice)
        lv_obj_move_to_index(view.pairing_notice, split++);
    if (lv_obj_get_child_count(body) <= split) return;
    const char* summary = ::ui::i18n::tr(detail ? "Member" : "Team Status");
    const char* more = ::ui::i18n::tr(page == TeamPage::TeamHome ? "Preview" : "Info");
    lv_obj_set_style_pad_row(body, pages ? 9 : 2, 0);
    if (pages && detail)
    {
        for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i)
        {
            auto* child = lv_obj_get_child(body, i);
            lv_obj_set_style_text_align(child, LV_TEXT_ALIGN_CENTER, 0);
        }
    }
    auto* button = lv_btn_create(body);
    style::apply_button_secondary(button);
    ::ui::skin::mark_card(button);
    lv_obj_set_size(button, LV_PCT(100), ::ui::page_profile::current().large_touch_hitbox ? 46 : (pages ? 32 : 28));
    lv_obj_set_style_pad_hor(button, 4, 0);
    lv_obj_set_style_pad_ver(button, 1, 0);
    lv_obj_move_to_index(button, pages ? 0 : split);
    lv_obj_set_user_data(button, reinterpret_cast<void*>(static_cast<uintptr_t>(split)));
    for (bool second : {false, true})
    {
        auto* label = lv_label_create(button);
        lv_obj_set_user_data(label, second ? button : nullptr);
        std::string text;
        if (pages)
            text = std::string(LV_SYMBOL_LEFT "  ") + (second ? "2/2  " : "1/2  ") +
                   (second ? more : summary) + "  " LV_SYMBOL_RIGHT;
        else
            text = std::string(second ? LV_SYMBOL_DOWN "  " : LV_SYMBOL_RIGHT "  ") + more;
        ::ui::i18n::set_label_text_raw(label, text.c_str());
        lv_obj_center(label);
    }
    lv_obj_add_event_cb(button, change_section, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(button, change_section, LV_EVENT_VALUE_CHANGED, nullptr);
    view.focusables->insert(view.focusables->begin(), button);
    *view.default_focus = button;
    show_section(button, false);
}

inline void finish(TeamPageLvglRendererContext& view, TeamPage page, Mode mode)
{
    if (mode == Mode::Native) return;
    lv_obj_set_style_pad_ver(view.body, 1, 0);
    if (mode == Mode::Ledger || mode == Mode::Tiles || mode == Mode::Commands)
        lv_obj_set_style_pad_row(view.body, 0, 0);
    if (mode == Mode::Inspect || mode == Mode::Pages)
        add_section(view, page, mode == Mode::Pages);
    if (mode == Mode::Commands) add_command_drawer(view, page);
    for (size_t i = 0; i < view.action_btn_count; ++i)
    {
        auto* button = view.action_btns[i];
        if (!button) continue;
        ::ui::skin::mark_card(button);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        // Keep the 1 px inset of the fixed-width physical key cells.
        if (mode == Mode::Commands) lv_obj_set_style_pad_hor(button, 4, 0);
#else
        lv_obj_set_style_pad_hor(button, 4, 0);
#endif
        lv_obj_set_style_opa(button, LV_OPA_40, LV_STATE_DISABLED);
        if (mode != Mode::Commands) continue;
        auto* label = lv_obj_get_child_by_type(button, 0, &lv_label_class);
        std::string text(1, static_cast<char>('1' + i));
        text += "  ";
        text += lv_label_get_text(label);
        ::ui::i18n::set_label_text_raw(label, text.c_str());
        lv_obj_set_width(label, LV_PCT(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_size(button, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_min_height(button, ::ui::page_profile::current().large_touch_hitbox ? 44 : 32, 0);
        lv_obj_set_style_pad_ver(button, 4, 0);
    }
    lv_obj_update_layout(view.body);
    lv_obj_scroll_to_y(view.body, 0, LV_ANIM_OFF);
}
} // namespace team::ui::interaction
