#include "ui/screens/team/team_page_lvgl_renderer.h"

#include "ui/input/cardputer_softkeys.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/team/team_page_styles.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"

#include <cstdio>
#include <cstring>
#include <utility>

extern "C" const lv_image_dsc_t team_topbar;

namespace team
{
namespace ui
{
namespace
{
constexpr int kActionBtnHeight = 28;
constexpr int kActionBtnPadH = 10;

int actionButtonHeight()
{
    const auto& profile = ::ui::page_profile::current();
    if (profile.dense)
    {
        return ::ui::page_profile::resolve_control_button_height();
    }
    return profile.large_touch_hitbox ? profile.list_item_height : kActionBtnHeight;
}

int actionButtonPadH()
{
    return ::ui::page_profile::is_dense() ? 7 : kActionBtnPadH;
}

int listItemHeight()
{
    return ::ui::page_profile::current().list_item_height;
}

int memberListItemHeight()
{
    return listItemHeight() + (::ui::page_profile::is_dense() ? 10 : 18);
}

void roster_jump(lv_event_t* event)
{
    auto* button = lv_event_get_current_target_obj(event);
    auto* target = static_cast<lv_obj_t*>(lv_obj_get_user_data(button));
    if (!target) return;
    auto* group = lv_obj_get_group(target);
    if (!group) return;
    if (::ui::skin::layout(::ui::skin::Route::TeamMembers).interaction() == 2)
    {
        auto* body = lv_obj_get_parent(target);
        auto* current = lv_group_get_focused(group);
        if (current && lv_obj_get_parent(current) == body)
        {
            const auto count = lv_obj_get_child_count(body);
            const auto start = lv_obj_get_index(current);
            for (unsigned i = 1; i <= count; ++i)
            {
                auto* item = lv_obj_get_child(body, (start + i) % count);
                if (lv_obj_get_user_data(lv_obj_get_child_by_type(item, -1, &lv_label_class)))
                {
                    target = item;
                    break;
                }
            }
        }
    }
    // Never send a click to a member. The existing detail and confirmation
    // handlers are the only route to an operation on the selected identity.
    lv_group_focus_obj(target);
}

void applyMemberTagStyle(lv_obj_t* label, uint8_t color_index)
{
    lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(
        label,
        lv_color_hex(team_color_from_index(color_index)),
        0);
    lv_obj_set_style_pad_hor(label, 5, 0);
    lv_obj_set_style_pad_ver(label, 3, 0);
    lv_obj_set_style_radius(label, 6, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label,
                                color_index == 3 ? lv_color_black() : lv_color_white(),
                                0);
}

void addSummaryRow(lv_obj_t* parent, const char* left, const char* right)
{
    auto* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    auto* badge = lv_image_create(row);
    lv_image_set_src(badge, &team_topbar);
    for (const char* text : {left, right})
    {
        auto* label = lv_label_create(row);
        lv_obj_set_width(label, 0);
        lv_obj_set_flex_grow(label, 1);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        ::ui::i18n::set_label_text_raw(label, text);
        style::apply_meta_label(label);
    }
}

} // namespace

TeamPageLvglRenderer::TeamPageLvglRenderer(uint32_t now_s)
    : now_s_(now_s)
{
}

void TeamPageLvglRenderer::render(
    TeamPageLvglRendererContext& context,
    const TeamPageLvglRendererInput& input,
    const TeamPageLvglRendererHandlers& requested_handlers,
    const ITeamPageLvglNameResolver& names) const
{
    auto handlers = requested_handlers;
    if (!input.pairing_available)
    {
        handlers.create_team = nullptr;
        handlers.join_team = nullptr;
        handlers.invite = nullptr;
        handlers.join_retry = nullptr;
        handlers.kicked_join = nullptr;
    }
    clearContent(context);
    context.roster = nullptr;
    context.pairing_notice = nullptr;
    // A previous roster shortcut is no longer valid after clearContent().
    if (context.actions) lv_obj_set_user_data(context.actions, nullptr);
    if (context.body)
    {
        lv_obj_set_user_data(context.body, context.actions);
        lv_obj_set_style_translate_y(context.body, 0, 0);
        const lv_coord_t pad = ::ui::page_profile::is_dense() ? 3 : 6;
        const lv_coord_t row = ::ui::page_profile::is_dense() ? 2 : 6;
        lv_obj_set_style_pad_top(context.body, pad, 0);
        lv_obj_set_style_pad_bottom(context.body, pad, 0);
        lv_obj_set_style_pad_left(context.body, pad, 0);
        lv_obj_set_style_pad_right(context.body, pad, 0);
        lv_obj_set_style_pad_row(context.body, row, 0);
    }

    switch (input.page)
    {
    case TeamPage::StatusNotInTeam:
        renderStatusNotInTeam(context, handlers, input.pairing_available);
        break;
    case TeamPage::StatusInTeam:
        renderStatusInTeam(context, input.read_model, handlers);
        break;
    case TeamPage::TeamHome:
        renderTeamHome(context, input.read_model, handlers);
        break;
    case TeamPage::JoinPending:
        renderJoinPending(context, input, handlers, names);
        break;
    case TeamPage::Members:
        renderMembers(context, input.read_model, handlers);
        break;
    case TeamPage::MemberDetail:
        renderMemberDetail(context, input.read_model, handlers);
        break;
    case TeamPage::KickConfirm:
        renderKickConfirm(context, input.read_model, handlers);
        break;
    case TeamPage::KickedOut:
        renderKickedOut(context, handlers);
        break;
    default:
        renderStatusNotInTeam(context, handlers, input.pairing_available);
        break;
    }
    if (!input.pairing_available &&
        (input.page == TeamPage::TeamHome || input.page == TeamPage::JoinPending ||
         input.page == TeamPage::KickedOut))
    {
        context.pairing_notice = addLabel(context.body, ::ui::i18n::tr("Team pairing is unavailable on this device"), false, true);
    }
}

void TeamPageLvglRenderer::clearContent(
    TeamPageLvglRendererContext& context) const
{
    if (context.body)
    {
        lv_obj_clean(context.body);
    }
    if (context.actions)
    {
        lv_obj_clean(context.actions);
    }
    if (context.list_items)
    {
        context.list_items->clear();
    }
    for (std::size_t i = 0; context.action_btns && i < context.action_btn_count; ++i)
    {
        context.action_btns[i] = nullptr;
    }
    for (std::size_t i = 0; context.action_labels && i < context.action_label_count; ++i)
    {
        context.action_labels[i] = nullptr;
    }
    if (context.detail_label)
    {
        *context.detail_label = nullptr;
    }
    if (context.focusables)
    {
        context.focusables->clear();
    }
    if (context.default_focus)
    {
        *context.default_focus = nullptr;
    }
}

void TeamPageLvglRenderer::registerFocus(
    TeamPageLvglRendererContext& context,
    lv_obj_t* obj,
    bool is_default) const
{
    if (!obj || !context.focusables || lv_obj_has_state(obj, LV_STATE_DISABLED))
    {
        return;
    }
    context.focusables->push_back(obj);
    if (context.default_focus &&
        (is_default || *context.default_focus == nullptr))
    {
        *context.default_focus = obj;
    }
}

void TeamPageLvglRenderer::updateTopBarTitle(
    TeamPageLvglRendererContext& context,
    const char* title) const
{
    if (!context.top_bar || !title)
    {
        return;
    }
    ::ui::widgets::top_bar_set_title(*context.top_bar, title);
}

lv_obj_t* TeamPageLvglRenderer::addLabel(lv_obj_t* parent,
                                         const char* text,
                                         bool section,
                                         bool meta) const
{
    lv_obj_t* label = lv_label_create(parent);
    ::ui::i18n::set_label_text_raw(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, LV_PCT(100));
    if (section)
    {
        style::apply_section_label(label);
    }
    else if (meta)
    {
        style::apply_meta_label(label);
    }
    return label;
}

lv_obj_t* TeamPageLvglRenderer::createFittedButton(
    lv_obj_t* parent,
    const char* text,
    lv_event_cb_t cb) const
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_height(btn, actionButtonHeight());
    style::apply_button_secondary(btn);
    const lv_coord_t pad_h = actionButtonPadH();
    lv_obj_set_style_pad_hor(btn, pad_h, LV_PART_MAIN);
    lv_obj_t* label = lv_label_create(btn);
    ::ui::i18n::set_label_text(label, text);
    lv_obj_update_layout(label);
    lv_coord_t width = lv_obj_get_width(label) + (pad_h * 2);
    if (width < ::ui::page_profile::resolve_compact_button_min_width())
    {
        width = ::ui::page_profile::resolve_compact_button_min_width();
    }
    lv_obj_set_width(btn, width);
    lv_obj_center(label);
    if (cb)
    {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
    }
    else
    {
        lv_obj_add_state(btn, LV_STATE_DISABLED);
    }
    return btn;
}

lv_obj_t* TeamPageLvglRenderer::createActionButton(
    TeamPageLvglRendererContext& context,
    const char* text,
    lv_event_cb_t cb) const
{
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    // A numbered drawer owns a vertical flex column and its 1..3 focus
    // shortcuts. Binding these buttons to the fixed 4..8 row would stack
    // every command at the same height when the drawer opens.
    const bool drawer = lv_obj_get_style_flex_flow(context.actions, LV_PART_MAIN) == LV_FLEX_FLOW_COLUMN;
    if (!drawer && std::strcmp(text, "Members") == 0) text = "List";
    // Compact captions fit the physical key's cell; the action and its full
    // description remain unchanged on the other platforms.
    for (const auto& caption : {std::pair{"Create Team", "Create"},
                                std::pair{"Join Team", "Join"},
                                std::pair{"View Team", "Roster"},
                                std::pair{"Pair Member", "Pair"},
                                std::pair{"Request Keys", "Keys"},
                                std::pair{"Transfer Leader", "Lead"},
                                std::pair{"Confirm Kick", "Confirm"},
                                std::pair{"Pair Again", "Pair"}})
        if (std::strcmp(text, caption.first) == 0)
        {
            text = caption.second;
            break;
        }
#endif
    auto* button = createFittedButton(context.actions, text, cb);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    if (drawer) return button;
#endif
    ::ui::input::cardputer::softkeys::bind_button(context.actions, button);
    return button;
}

lv_obj_t* TeamPageLvglRenderer::createListItem(
    TeamPageLvglRendererContext& context,
    const char* left,
    const char* right) const
{
    lv_obj_t* btn = lv_btn_create(context.body);
    lv_obj_set_size(btn, LV_PCT(100), listItemHeight());
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    style::apply_list_item(btn);

    lv_obj_t* left_label = lv_label_create(btn);
    ::ui::i18n::set_content_label_text_raw(left_label, left);
    lv_obj_set_width(left_label, LV_PCT(70));
    lv_label_set_long_mode(left_label, LV_LABEL_LONG_CLIP);

    lv_obj_t* right_label = lv_label_create(btn);
    ::ui::i18n::set_label_text(right_label, right);
    lv_obj_set_width(right_label, LV_PCT(30));
    lv_label_set_long_mode(right_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(right_label, LV_TEXT_ALIGN_RIGHT, 0);

    if (context.list_items)
    {
        context.list_items->push_back(btn);
    }
    return btn;
}

lv_obj_t* TeamPageLvglRenderer::createMemberListItem(
    TeamPageLvglRendererContext& context,
    const TeamMemberRowView& member) const
{
    lv_obj_t* btn = lv_btn_create(context.body);
    const auto mode = ::ui::skin::layout(::ui::skin::Route::TeamMembers).interaction();
    if (mode)
    {
        const bool tiles = mode == 2;
        const bool ledger = mode == 3;
        const auto height = ::ui::page_profile::current().large_touch_hitbox ? 46 : (ledger ? 28 : 30);
        style::apply_list_item(btn);
        ::ui::skin::mark_card(btn);
        lv_obj_set_size(btn, tiles ? LV_PCT(50) : LV_PCT(100), tiles ? LV_PCT(50) : LV_SIZE_CONTENT);
        if (!tiles) lv_obj_set_style_min_height(btn, height, 0);
        lv_obj_set_style_pad_hor(btn, 6, 0);
        lv_obj_set_style_pad_ver(btn, ledger ? 2 : tiles ? 1
                                                         : 5,
                                 0);
        lv_obj_set_style_pad_row(btn, 3, 0);
        lv_obj_set_style_pad_column(btn, 4, 0);
        lv_obj_set_flex_flow(btn, ledger ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
        auto* name = lv_label_create(btn);
        lv_obj_set_user_data(name, reinterpret_cast<void*>(static_cast<uintptr_t>(member.node_id)));
        ::ui::i18n::set_content_label_text_raw(name, member.name.c_str());
        lv_obj_set_width(name, ledger ? LV_PCT(36) : LV_PCT(100));
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        const auto seen = formatLastSeen(member.last_seen);
        auto* info = lv_label_create(btn);
        std::string description = member.leader ? ::ui::i18n::tr("Leader") : mode == 1 ? ::ui::i18n::tr("Member")
                                                                                       : "";
        if (member.self)
        {
            if (!description.empty()) description += "  ";
            description += ::ui::i18n::tr("Me");
        }
        if (!member.self)
        {
            if (!description.empty()) description += "  ";
            description += seen;
        }
        if (!ledger && !member.self)
        {
            char id[16];
            std::snprintf(id, sizeof(id), "#%08lX", static_cast<unsigned long>(member.node_id));
            if (!description.empty()) description += "\n";
            description += id;
        }
        ::ui::i18n::set_label_text_raw(info, description.c_str());
        style::apply_meta_label(info);
        lv_obj_set_width(info, ledger ? 0 : LV_PCT(100));
        if (ledger)
        {
            lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_flex_grow(info, 1);
            lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_RIGHT, 0);
            lv_label_set_long_mode(info, LV_LABEL_LONG_DOT);
        }
        if (tiles)
        {
            lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
        }
        if (mode == 1)
        {
            lv_obj_add_flag(info, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(btn, LV_OBJ_FLAG_CLICK_FOCUSABLE);
            lv_obj_add_event_cb(
                btn, [](lv_event_t* event)
                {
                auto* button = lv_event_get_current_target_obj(event);
                auto* preview = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
                const auto* device = lv_indev_active();
                if (device && lv_indev_get_type(device) == LV_INDEV_TYPE_POINTER &&
                    lv_obj_has_flag(preview, LV_OBJ_FLAG_HIDDEN))
                {
                    lv_group_focus_obj(button);
                    lv_obj_remove_flag(preview, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_scroll_to_view(button, LV_ANIM_OFF);
                    lv_event_stop_processing(event);
                } },
                LV_EVENT_CLICKED, info);
        }
        if (context.list_items) context.list_items->push_back(btn);
        return btn;
    }
    lv_obj_set_size(btn, LV_PCT(100), memberListItemHeight());
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(btn, ::ui::page_profile::is_dense() ? 2 : 4, 0);
    style::apply_list_item(btn);

    lv_obj_t* name_row = lv_obj_create(btn);
    lv_obj_set_width(name_row, LV_PCT(100));
    lv_obj_set_height(name_row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(name_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(name_row, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(name_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(name_row, 0, 0);
    lv_obj_set_style_pad_all(name_row, 0, 0);
    lv_obj_set_style_pad_column(name_row, 6, 0);
    lv_obj_clear_flag(name_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* name_label = lv_label_create(name_row);
    ::ui::i18n::set_content_label_text_raw(name_label, member.name.c_str());
    lv_label_set_long_mode(name_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(name_label, LV_SIZE_CONTENT);
    applyMemberTagStyle(name_label, member.color_index);

    if (member.leader)
    {
        lv_obj_t* role = lv_label_create(name_row);
        ::ui::i18n::set_label_text(role, "Leader");
        lv_label_set_long_mode(role, LV_LABEL_LONG_DOT);
        lv_obj_set_width(role, LV_SIZE_CONTENT);
        style::apply_meta_label(role);
    }

    if (!member.self)
    {
        lv_obj_t* seen_label = lv_label_create(btn);
        const std::string seen = formatLastSeen(member.last_seen);
        ::ui::i18n::set_label_text_raw(seen_label, seen.c_str());
        lv_label_set_long_mode(seen_label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(seen_label, LV_PCT(100));
        style::apply_meta_label(seen_label);
    }

    if (context.list_items)
    {
        context.list_items->push_back(btn);
    }
    return btn;
}

void TeamPageLvglRenderer::renderMemberChipRow(
    TeamPageLvglRendererContext& context,
    const std::vector<TeamMemberRowView>& rows) const
{
    // Pairing also uses this renderer, but only the new home controls mark
    // their viewport. Keep the compact preview legible below its disclosure.
    const auto mode = lv_obj_has_flag(context.body, ::ui::skin::kInputPanel)
                          ? ::ui::skin::layout(::ui::skin::Route::Team).interaction()
                          : 0;
    lv_obj_t* row = lv_obj_create(context.body);
    context.roster = row;
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_row(row, mode ? 1 : 4, 0);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    for (const auto& member : rows)
    {
        lv_obj_t* member_row = lv_obj_create(row);
        lv_obj_set_width(member_row, LV_PCT(48));
        lv_obj_set_height(member_row, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(member_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(member_row, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_bg_color(member_row, lv_color_hex(0xFFF7E9), 0);
        lv_obj_set_style_bg_opa(member_row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(member_row, 0, 0);
        lv_obj_set_style_pad_all(member_row, mode ? 0 : 3, 0);
        lv_obj_set_style_pad_column(member_row, 6, 0);
        lv_obj_clear_flag(member_row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(member_row);
        ::ui::i18n::set_content_label_text_raw(label, member.name.c_str());
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_width(label, LV_SIZE_CONTENT);
        applyMemberTagStyle(label, member.color_index);
        if (mode) lv_obj_set_style_pad_ver(label, 0, 0);

        if (!member.self)
        {
            lv_obj_t* seen = lv_label_create(member_row);
            const std::string seen_text = formatLastSeen(member.last_seen);
            ::ui::i18n::set_label_text_raw(seen, seen_text.c_str());
            lv_label_set_long_mode(seen, LV_LABEL_LONG_DOT);
            lv_obj_set_width(seen, 0);
            lv_obj_set_flex_grow(seen, 1);
            style::apply_meta_label(seen);
        }
    }
}

void TeamPageLvglRenderer::renderMemberChipsOrEmpty(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input) const
{
    const auto rows = TeamPageReadModel(now_s_).buildMemberRows(input.members);
    if (rows.empty())
    {
        context.roster = addLabel(context.body, ::ui::i18n::tr("No members yet"), false, true);
        return;
    }
    renderMemberChipRow(context, rows);
}

void TeamPageLvglRenderer::renderStatusNotInTeam(
    TeamPageLvglRendererContext& context,
    const TeamPageLvglRendererHandlers& handlers,
    bool pairing_available) const
{
    updateTopBarTitle(context, ::ui::i18n::tr("Team"));

    addLabel(context.body, ::ui::i18n::tr("You are not in a team"), true, false);
    addLabel(context.body, ::ui::i18n::tr("- No shared map\n- No team awareness"), false, true);
    addLabel(context.body,
             ::ui::i18n::tr(pairing_available ? "Keep devices within 5m" : "Team pairing is unavailable on this device"),
             false, false);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Create Team", handlers.create_team);
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, "Join Team", handlers.join_team);
        registerFocus(context, context.action_btns[1]);
    }
}

void TeamPageLvglRenderer::renderStatusInTeam(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input,
    const TeamPageLvglRendererHandlers& handlers) const
{
    updateTopBarTitle(context, ::ui::i18n::tr("Team Status"));

    const auto summary = TeamPageReadModel(now_s_).buildSummary(input);
    addLabel(context.body,
             summary.team_name.c_str(),
             true,
             false);
    const char* role = summary.self_is_leader ? ::ui::i18n::tr("Leader") : "";
    char members[20];
    std::snprintf(members, sizeof(members), LV_SYMBOL_LIST " %u", static_cast<unsigned>(summary.member_count));
    addSummaryRow(context.body, role, members);
    if (!summary.has_security_round)
    {
        addLabel(context.body, ::ui::i18n::tr("Security: OK (Round --)"), false, true);
    }
    else
    {
        addLabel(context.body,
                 ::ui::i18n::format("Security: OK (Round %u)",
                                    static_cast<unsigned>(summary.security_round))
                     .c_str(),
                 false,
                 true);
    }
    if (summary.waiting_new_keys)
    {
        addLabel(context.body, ::ui::i18n::tr("Waiting for new keys..."), false, true);
    }

    std::string last_update = formatLastUpdate(summary.last_update);
    addLabel(context.body, last_update.c_str(), false, true);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "View Team", handlers.view_team);
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            input.self_is_leader
                ? createActionButton(context, "Pair Member", handlers.invite)
                : createActionButton(context, "Request Keys", handlers.request_keys);
        registerFocus(context, context.action_btns[1]);
    }
    if (context.action_btns && context.action_btn_count > 2)
    {
        context.action_btns[2] =
            createActionButton(context, "Leave", handlers.leave);
        registerFocus(context, context.action_btns[2]);
    }
}

void TeamPageLvglRenderer::renderTeamHome(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input,
    const TeamPageLvglRendererHandlers& handlers) const
{
    const auto summary = TeamPageReadModel(now_s_).buildSummary(input);
    updateTopBarTitle(context, summary.team_name.c_str());

    char member_count[20];
    std::snprintf(member_count, sizeof(member_count), LV_SYMBOL_LIST " %u", static_cast<unsigned>(summary.member_count));
    const char* role = summary.self_is_leader ? ::ui::i18n::tr("Leader") : "";
    addSummaryRow(context.body, role, member_count);
    if (!summary.has_security_round)
    {
        addLabel(context.body, ::ui::i18n::tr("Security Round: --"), false, true);
    }
    else
    {
        addLabel(context.body,
                 ::ui::i18n::format("Security Round: %u",
                                    static_cast<unsigned>(summary.security_round))
                     .c_str(),
                 false,
                 true);
    }

    renderMemberChipsOrEmpty(context, input);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Pair Member", handlers.invite);
        registerFocus(context, context.action_btns[0],
                      context.default_focus && *context.default_focus == nullptr);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, ::ui::skin::layout(::ui::skin::Route::Team).interaction() ? "Members" : LV_SYMBOL_SETTINGS, handlers.manage);
        registerFocus(context, context.action_btns[1]);
    }
    if (context.action_btns && context.action_btn_count > 2)
    {
        context.action_btns[2] =
            createActionButton(context, "Leave", handlers.leave);
        registerFocus(context, context.action_btns[2]);
    }
}

void TeamPageLvglRenderer::renderJoinPending(
    TeamPageLvglRendererContext& context,
    const TeamPageLvglRendererInput& input,
    const TeamPageLvglRendererHandlers& handlers,
    const ITeamPageLvglNameResolver& names) const
{
    lv_obj_set_style_translate_y(context.body, -5, 0);
    lv_obj_set_style_pad_top(context.body, 2, 0);
    lv_obj_set_style_pad_bottom(context.body, 2, 0);
    lv_obj_set_style_pad_row(context.body, 2, 0);

    const auto pending =
        TeamPageReadModel(now_s_).buildJoinPending(input.read_model);
    updateTopBarTitle(context, ::ui::i18n::tr(pending.title));

    addLabel(context.body, ::ui::i18n::tr("Pairing in progress"), true, false);
    addLabel(context.body, ::ui::i18n::tr("Keep devices within 5m"), false, true);
    if (pending.show_leader_members)
    {
        addLabel(context.body, ::ui::i18n::tr("Members"), true, false);
        renderMemberChipsOrEmpty(context, input.read_model);
        if (input.pairing_peer_id != 0)
        {
            const std::string name = names.resolveNodeName(input.pairing_peer_id);
            const std::string paired =
                ::ui::i18n::format("Last paired: %s", name.c_str());
            addLabel(context.body, paired.c_str(), false, true);
        }
    }
    if (!pending.target_team_name.empty())
    {
        const std::string line =
            ::ui::i18n::format("Target: %s", pending.target_team_name.c_str());
        addLabel(context.body, line.c_str(), false, true);
    }

    addLabel(context.body, ::ui::i18n::tr(pending.state_line), false, true);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Cancel", handlers.join_cancel);
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, "Retry", handlers.join_retry);
        registerFocus(context, context.action_btns[1]);
    }
}

void TeamPageLvglRenderer::renderMembers(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input,
    const TeamPageLvglRendererHandlers& handlers) const
{
    updateTopBarTitle(context, ::ui::i18n::tr("Members"));
    const auto rows = TeamPageReadModel(now_s_).buildMemberRows(input.members);
    const auto mode = ::ui::skin::layout(::ui::skin::Route::TeamMembers).interaction();
    lv_obj_t* target = nullptr;
    uint32_t oldest = 0;
    unsigned recent = 0;
    unsigned reported = 0;

    if (rows.empty())
    {
        addLabel(context.body, ::ui::i18n::tr("No members yet"), false, true);
    }
    for (const auto& member : rows)
    {
        lv_obj_t* item = createMemberListItem(context, member);
        lv_obj_set_user_data(item, (void*)(intptr_t)member.source_index);
        lv_obj_add_event_cb(item, handlers.member_clicked, LV_EVENT_CLICKED, nullptr);
        registerFocus(context,
                      item,
                      context.default_focus && (*context.default_focus == nullptr ||
                                                (mode && input.selected_member_index == static_cast<int>(member.source_index))));
        if (!mode) continue;
        if (mode == 1 && member.leader) target = item;
        const auto seen = input.members[member.source_index].last_seen_s;
        if (member.self || member.last_seen.kind == TeamRelativeTimeKind::Unknown || seen > now_s_) continue;
        if (mode == 2 && now_s_ - seen < 300)
        {
            ++recent;
            if (!target) target = item;
            auto* info = lv_obj_get_child_by_type(item, -1, &lv_label_class);
            lv_obj_set_user_data(info, item);
            auto* name = lv_obj_get_child_by_type(item, 0, &lv_label_class);
            lv_obj_set_style_text_decor(name, LV_TEXT_DECOR_UNDERLINE, 0);
        }
        if (mode == 3)
        {
            ++reported;
            if (!target || seen < oldest)
            {
                target = item;
                oldest = seen;
            }
        }
    }
    if (mode && !rows.empty() && context.actions)
    {
        char label[72];
        if (!target)
        {
            const auto* unavailable = mode == 1 ? "No leader" : mode == 2 ? "None seen in 5m"
                                                                          : "No reports";
            std::snprintf(label, sizeof(label), LV_SYMBOL_CLOSE "   %s", unavailable);
        }
        else if (mode == 1)
        {
            const auto& leader = rows[lv_obj_get_index(target)];
            std::snprintf(label, sizeof(label), "L   %s     %s", ::ui::i18n::tr("Leader"),
                          leader.self ? ::ui::i18n::tr("Me") : leader.name.c_str());
        }
        else if (mode == 2) std::snprintf(label, sizeof(label), "N   Next < 5m     %u / %u", recent, static_cast<unsigned>(rows.size()));
        else
        {
            const auto seen = formatLastSeen(TeamPageReadModel(now_s_).buildLastSeen(oldest));
            std::snprintf(label, sizeof(label), "O   Oldest   %s     %u/%u reported",
                          seen.c_str(), reported, static_cast<unsigned>(rows.size()));
        }
        lv_obj_remove_flag(context.actions, LV_OBJ_FLAG_HIDDEN);
        auto* button = createFittedButton(context.actions, label, target ? roster_jump : nullptr);
        lv_obj_set_user_data(context.actions, button);
        ::ui::skin::mark_card(button);
        lv_obj_set_width(button, LV_PCT(100));
        lv_obj_set_style_pad_all(button, 1, 0);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_set_user_data(button, target);
    }
}

void TeamPageLvglRenderer::renderMemberDetail(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input,
    const TeamPageLvglRendererHandlers& handlers) const
{
    const auto detail = TeamPageReadModel(now_s_).buildSelectedMember(input);
    if (!detail.valid)
    {
        return;
    }

    const std::string title =
        ::ui::i18n::format("Member: %s", detail.member.name.c_str());
    updateTopBarTitle(context, title.c_str());

    const std::string status = formatLastSeen(detail.last_seen);
    char line[64];
    if (::ui::skin::layout(::ui::skin::Route::Member).interaction())
    {
        std::snprintf(line, sizeof(line), "#%08lX", static_cast<unsigned long>(detail.member.node_id));
        addLabel(context.body, detail.member.self ? detail.member.name.c_str() : line, true, false);
    }
    std::snprintf(line,
                  sizeof(line),
                  "%s",
                  status.c_str());
    addLabel(context.body, line, true, false);
    std::snprintf(line,
                  sizeof(line),
                  "%s",
                  ::ui::i18n::format(
                      "Role: %s",
                      ::ui::i18n::tr(detail.member.leader ? "Leader" : "Member"))
                      .c_str());
    addLabel(context.body, line, false, true);
    addLabel(context.body,
             ::ui::i18n::format("Device: %s", "Pager").c_str(),
             false,
             true);
    addLabel(context.body, ::ui::i18n::tr("Capability:"), true, false);
    const std::string capabilities =
        std::string("- ") + ::ui::i18n::tr("Position") +
        "\n- " + ::ui::i18n::tr("Waypoint");
    addLabel(context.body, capabilities.c_str(), false, true);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Kick", handlers.kick);
        if (!detail.management_actions_enabled)
        {
            lv_obj_add_state(context.action_btns[0], LV_STATE_DISABLED);
        }
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, "Transfer Leader", handlers.transfer_leader);
        if (!detail.management_actions_enabled)
        {
            lv_obj_add_state(context.action_btns[1], LV_STATE_DISABLED);
        }
        registerFocus(context, context.action_btns[1]);
    }
}

void TeamPageLvglRenderer::renderKickConfirm(
    TeamPageLvglRendererContext& context,
    const TeamPageReadModelInput& input,
    const TeamPageLvglRendererHandlers& handlers) const
{
    updateTopBarTitle(context, ::ui::i18n::tr("Kick Member"));

    std::string name = ::ui::i18n::tr("member");
    if (input.selected_member_index >= 0 &&
        input.selected_member_index < static_cast<int>(input.members.size()))
    {
        name = input.members[static_cast<std::size_t>(input.selected_member_index)].name;
    }

    const std::string line =
        ::ui::i18n::format("Remove %s from team?", name.c_str());
    addLabel(context.body, line.c_str(), true, false);
    addLabel(context.body,
             ::ui::i18n::tr("This will update the security round.\nThe member will no longer receive\nteam messages or waypoints."),
             false,
             true);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Cancel", handlers.kick_cancel);
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, "Confirm Kick", handlers.kick_confirm);
        registerFocus(context, context.action_btns[1]);
    }
}

void TeamPageLvglRenderer::renderKickedOut(
    TeamPageLvglRendererContext& context,
    const TeamPageLvglRendererHandlers& handlers) const
{
    updateTopBarTitle(context, ::ui::i18n::tr("Team"));

    addLabel(context.body, ::ui::i18n::tr("You are no longer in this team"), true, false);
    addLabel(context.body, ::ui::i18n::tr("Access to team data revoked"), false, true);

    if (context.action_btns && context.action_btn_count > 0)
    {
        context.action_btns[0] =
            createActionButton(context, "Pair Again", handlers.kicked_join);
        registerFocus(context, context.action_btns[0], true);
    }
    if (context.action_btns && context.action_btn_count > 1)
    {
        context.action_btns[1] =
            createActionButton(context, "OK", handlers.kicked_ok);
        registerFocus(context, context.action_btns[1]);
    }
}

std::string TeamPageLvglRenderer::formatLastSeen(
    TeamRelativeTimeView view) const
{
    switch (view.kind)
    {
    case TeamRelativeTimeKind::MinutesAgo:
        return std::string(LV_SYMBOL_EYE_OPEN " ") + std::to_string(view.value) + "m";
    case TeamRelativeTimeKind::HoursAgo:
        return std::string(LV_SYMBOL_EYE_OPEN " ") + std::to_string(view.value) + "h";
    case TeamRelativeTimeKind::DaysAgo:
        return std::string(LV_SYMBOL_EYE_OPEN " ") + std::to_string(view.value) + "d";
    case TeamRelativeTimeKind::Unknown:
    default:
        break;
    }
    return LV_SYMBOL_EYE_OPEN " --";
}

std::string TeamPageLvglRenderer::formatLastUpdate(
    TeamRelativeTimeView view) const
{
    if (view.kind != TeamRelativeTimeKind::SecondsAgo)
    {
        return LV_SYMBOL_REFRESH " --";
    }
    return std::string(LV_SYMBOL_REFRESH " ") + std::to_string(view.value) + "s";
}

} // namespace ui
} // namespace team
