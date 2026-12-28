#if !defined(ARDUINO_T_WATCH_S3)
/**
 * @file chat_message_list_components.cpp
 * @brief Chat message list screen implementation (explicit architecture version)
 */

#include "ui/screens/chat/chat_message_list_components.h"
#include "chat_interaction.h"
#include "ui/support/queued_chat_action.h"

#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/components/info_card.h"
#include "ui/components/widget_styles.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/screens/chat/chat_message_list_input.h"
#include "ui/screens/chat/chat_message_list_layout.h"
#include "ui/screens/chat/chat_message_list_styles.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/ui_common.h"

#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>

#ifndef CHAT_MESSAGE_LIST_LOG_ENABLE
#define CHAT_MESSAGE_LIST_LOG_ENABLE 0
#endif

#if CHAT_MESSAGE_LIST_LOG_ENABLE
#define CHAT_MESSAGE_LIST_LOG(...) std::printf(__VA_ARGS__)
#else
#define CHAT_MESSAGE_LIST_LOG(...)
#endif

namespace chat
{
namespace ui
{

// ---- small helper (logic only, unchanged) ----
namespace
{
static bool show_second_column_back()
{
    return !::ui::components::info_card::use_tdeck_layout();
}

static bool use_group_navigation()
{
    // The shared controller routes both pointer and hardware input. All targets
    // must create the bottom menu, including touchpad-only products.
    return true;
}
} // namespace

static bool is_team_conversation(const ChatMessageListScreen::ListId& conv)
{
    // Older native callers still supply the display-only Team channel.
    return conv.kind == ::ui::chat::ConversationKind::Team ||
           (conv.kind == ::ui::chat::ConversationKind::Channel &&
            conv.primary == static_cast<uint32_t>(chat::ChannelId::TEAM));
}

static bool is_direct_conversation(const ChatMessageListScreen::ListId& conv)
{
    return conv.kind == ::ui::chat::ConversationKind::DirectPeer;
}

using Command = ::ui::chat::ConversationCommand;

static bool conversation_meta_equal(const chat::ConversationMeta& lhs,
                                    const chat::ConversationMeta& rhs)
{
    return lhs.id == rhs.id &&
           lhs.name == rhs.name &&
           lhs.preview == rhs.preview &&
           lhs.last_timestamp == rhs.last_timestamp &&
           lhs.unread == rhs.unread;
}

static bool contains_ci(const char* text, const char* query)
{
    if (!query || query[0] == '\0')
    {
        return true;
    }
    if (!text)
    {
        return false;
    }
    const std::size_t query_len = std::strlen(query);
    const std::size_t text_len = std::strlen(text);
    if (query_len == 0)
    {
        return true;
    }
    if (query_len > text_len)
    {
        return false;
    }
    for (std::size_t start = 0; start + query_len <= text_len; ++start)
    {
        bool match = true;
        for (std::size_t offset = 0; offset < query_len; ++offset)
        {
            const auto lhs = static_cast<unsigned char>(text[start + offset]);
            const auto rhs = static_cast<unsigned char>(query[offset]);
            if (std::tolower(lhs) != std::tolower(rhs))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return true;
        }
    }
    return false;
}

static const chat::ReticulumPeerIdentity& conversation_reticulum_identity(
    const chat::ConversationMeta& conv)
{
    if (chat::hasReticulumDestinationIdentity(conv.reticulum_identity))
    {
        return conv.reticulum_identity;
    }
    return conv.id.reticulum_identity;
}

static ChatMessageListScreen::ListId conversation_id_for_item(
    const chat::ConversationMeta& conv)
{
    chat::ConversationId id = conv.id;
    if (!chat::hasReticulumDestinationIdentity(id.reticulum_identity) &&
        chat::hasReticulumDestinationIdentity(conv.reticulum_identity))
    {
        id.reticulum_identity = conv.reticulum_identity;
    }
    return chat_presentation_adapters::toUiConversationId(id);
}

ChatMessageListScreen::ListId ChatMessageListScreen::ListRow::identity() const
{
    return key;
}

static void format_hash_text(const uint8_t* hash, char* out, size_t out_len)
{
    if (!hash || !out || out_len == 0)
    {
        return;
    }

    size_t used = 0;
    for (size_t index = 0;
         index < chat::kReticulumPeerHashSize && used + 2U < out_len;
         ++index)
    {
        const int written = std::snprintf(out + used,
                                          out_len - used,
                                          "%02X",
                                          static_cast<unsigned>(hash[index]));
        if (written != 2)
        {
            break;
        }
        used += 2U;
    }
    out[used < out_len ? used : out_len - 1U] = '\0';
}

static bool is_search_shortcut_key(uint32_t key)
{
    return key == '/' || key == 's' || key == 'S';
}

static bool is_filter_toggle_shortcut_key(uint32_t key)
{
    return key == 'f' || key == 'F';
}

static lv_style_selector_t selector_for_state(lv_state_t state)
{
    return static_cast<lv_style_selector_t>(LV_PART_MAIN | state);
}

static uint32_t color_panel_bg()
{
    return ::ui::theme::widgets::kMainPanelBg;
}

static uint32_t color_line()
{
    return ::ui::theme::widgets::kBorder;
}

static uint32_t color_accent()
{
    return ::ui::theme::widgets::kAccent;
}

static uint32_t color_text()
{
    return ::ui::theme::widgets::kTextPrimary;
}

static lv_coord_t action_button_height()
{
    return ::ui::page_profile::resolve_control_button_height();
}

static void apply_modal_label(lv_obj_t* label)
{
    if (!label)
    {
        return;
    }
    chat::ui::message_list::styles::apply_label_name(label);
    lv_obj_set_style_text_color(label, lv_color_hex(color_text()), LV_PART_MAIN);
}

static lv_obj_t* create_modal_root(lv_obj_t* parent, int width, int height, lv_obj_t*& root)
{
    root = nullptr;
    lv_obj_t* root_parent = parent ? parent : lv_screen_active();
    if (!root_parent)
    {
        return nullptr;
    }

    lv_coord_t screen_w = lv_obj_get_width(root_parent);
    lv_coord_t screen_h = lv_obj_get_height(root_parent);
    if (screen_w <= 0 || screen_h <= 0)
    {
        root_parent = lv_screen_active();
        screen_w = root_parent ? lv_obj_get_width(root_parent) : 0;
        screen_h = root_parent ? lv_obj_get_height(root_parent) : 0;
    }

    lv_obj_t* bg = lv_obj_create(root_parent);
    lv_obj_set_size(bg, screen_w, screen_h);
    lv_obj_set_pos(bg, 0, 0);
    lv_obj_set_style_bg_color(bg, lv_color_hex(color_text()), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bg, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_border_width(bg, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(bg, 0, LV_PART_MAIN);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_move_foreground(bg);

    const auto resolved = ::ui::page_profile::resolve_modal_size(width, height);
    lv_obj_t* win = lv_obj_create(bg);
    lv_obj_set_size(win, resolved.width, resolved.height);
    lv_obj_center(win);
    lv_obj_set_style_bg_color(win, lv_color_hex(color_panel_bg()), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(win, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(win, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(win, lv_color_hex(color_line()), LV_PART_MAIN);
    lv_obj_set_style_radius(win, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(win, ::ui::page_profile::resolve_modal_pad(), LV_PART_MAIN);
    lv_obj_clear_flag(win, LV_OBJ_FLAG_SCROLLABLE);

    root = bg;
    return win;
}

static lv_obj_t* create_action_button(lv_obj_t* parent, const char* text)
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_size(btn, LV_PCT(100), action_button_height());
    ::ui::components::widget_styles::apply_btn_basic(btn);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color_panel_bg()), LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color_accent()), selector_for_state(LV_STATE_FOCUSED));
    lv_obj_set_style_bg_color(btn, lv_color_hex(color_accent()), selector_for_state(LV_STATE_FOCUS_KEY));
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xC98118), selector_for_state(LV_STATE_PRESSED));
    lv_obj_set_style_border_color(btn, lv_color_hex(color_line()), LV_PART_MAIN);

    lv_obj_t* label = lv_label_create(btn);
    ::ui::i18n::set_label_text(label, text);
    apply_modal_label(label);
    lv_obj_center(label);
    return btn;
}

static bool event_input_is_pointer(lv_event_t* e)
{
    lv_indev_t* indev = e ? lv_event_get_indev(e) : nullptr;
    if (!indev)
    {
        indev = lv_indev_get_act();
    }
    return indev && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER;
}

static void disable_touch_click_focus_recursive(lv_obj_t* obj)
{
    if (!obj || use_group_navigation())
    {
        return;
    }
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_clear_state(obj, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
    const uint32_t child_count = lv_obj_get_child_count(obj);
    for (uint32_t child_index = 0; child_index < child_count; ++child_index)
    {
        disable_touch_click_focus_recursive(lv_obj_get_child(obj, child_index));
    }
}

static void normalize_touch_focus_tree(lv_obj_t* root)
{
    disable_touch_click_focus_recursive(root);
}

// ------------------------------------------------

#include "inbox_navigation.inc"

ChatMessageListScreen::ChatMessageListScreen(lv_obj_t* parent)
    : container_(nullptr),
      filter_panel_(nullptr),
      list_panel_(nullptr),
      direct_btn_(nullptr),
      broadcast_btn_(nullptr),
      list_back_btn_(nullptr),
      selected_index_(-1),
      action_cb_(nullptr),
      action_cb_user_data_(nullptr)
{
    guard_ = new LifetimeGuard();
    guard_->alive = true;
    guard_->pending_async = 0;

    lv_obj_t* active = lv_screen_active();
    if (!active)
    {
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] WARNING: lv_screen_active() is null\n");
    }
    else
    {
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] init: active=%p parent=%p\n", active, parent);
    }

    lv_group_t* prev_group = lv_group_get_default();
    set_default_group(nullptr);

    // ---------- Layout ----------
    auto w = chat::ui::layout::create_layout(parent);
    container_ = w.root;
    filter_panel_ = w.filter_panel;
    list_panel_ = w.list_panel;
    direct_btn_ = w.direct_btn;
    broadcast_btn_ = w.broadcast_btn;
    team_btn_ = w.team_btn;

    // ---------- Styles ----------
    chat::ui::message_list::styles::apply_root_container(container_);
    chat::ui::message_list::styles::apply_filter_panel(filter_panel_);
    chat::ui::message_list::styles::apply_panel(list_panel_);
    if (direct_btn_) chat::ui::message_list::styles::apply_filter_btn(direct_btn_);
    if (broadcast_btn_) chat::ui::message_list::styles::apply_filter_btn(broadcast_btn_);
    if (team_btn_) chat::ui::message_list::styles::apply_filter_btn(team_btn_);

    // The navigation controller appends its menu below these two regions.
    ::ui::widgets::top_bar_init(top_bar_, container_);
    ::ui::widgets::top_bar_set_title(top_bar_, ::ui::i18n::tr("MESSAGES"));
    ::ui::widgets::top_bar_set_back_callback(top_bar_, handle_back, this);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatInbox);
    inbox_build_tools();
    if (top_bar_.container && !plan.reverse())
    {
        lv_obj_move_to_index(top_bar_.container, 0);
    }

    if (container_)
    {
        if (!plan.native()) lv_obj_set_style_pad_row(container_, plan.gap(), 0);
        lv_obj_add_event_cb(container_, on_root_deleted, LV_EVENT_DELETE, this);
        lv_obj_add_event_cb(container_, page_shortcut_cb, LV_EVENT_KEY, this);
        if (list_panel_)
        {
            lv_obj_add_event_cb(list_panel_, page_shortcut_cb, LV_EVENT_KEY, this);
        }
    }
    disable_touch_click_focus_recursive(container_);

    // ---------- Filter events ----------
    if (direct_btn_)
    {
        lv_obj_add_event_cb(direct_btn_, filter_click_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(direct_btn_, page_shortcut_cb, LV_EVENT_KEY, this);
    }
    if (broadcast_btn_)
    {
        lv_obj_add_event_cb(broadcast_btn_, filter_click_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(broadcast_btn_, page_shortcut_cb, LV_EVENT_KEY, this);
    }
    if (team_btn_)
    {
        lv_obj_add_event_cb(team_btn_, filter_click_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(team_btn_, page_shortcut_cb, LV_EVENT_KEY, this);
    }
    updateFilterHighlight();
    applyFilterPanelVisibility();
    disable_touch_click_focus_recursive(container_);

    if (container_ && !lv_obj_is_valid(container_))
    {
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] WARNING: container invalid\n");
    }
    if (list_panel_ && !lv_obj_is_valid(list_panel_))
    {
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] WARNING: list_panel invalid\n");
    }

    set_default_group(prev_group);
    CHAT_MESSAGE_LIST_LOG(
        "[ChatMessageList] ctor use_group_navigation=%d prev_group=%p restored_group=%p root=%p list=%p "
        "filter=%p\n",
        use_group_navigation() ? 1 : 0,
        prev_group,
        lv_group_get_default(),
        container_,
        list_panel_,
        filter_panel_);
    // ---------- Input layer ----------
    if (use_group_navigation())
    {
        chat::ui::message_list::input::init(this, &input_controller_);
    }
    CHAT_MESSAGE_LIST_LOG("[ChatMessageList] ctor input_group=%p\n", input_controller_.group());
}

ChatMessageListScreen::~ChatMessageListScreen()
{
    ::ui::components::floating_search_box::close(search_box_);
    closeActionMenu();
    closeDeleteConfirm();
    restoreModalGroup();
    if (modal_group_)
    {
        lv_group_del(modal_group_);
        modal_group_ = nullptr;
    }
    if (container_ && lv_obj_is_valid(container_))
    {
        lv_obj_del(container_);
    }

    ::ui::support::detach_chat_guard(guard_);
}

void ChatMessageListScreen::setConversations(const std::vector<chat::ConversationMeta>& convs,
                                             const std::vector<::ui::chat::ConversationRow>& extra)
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }

    size_t total = convs.size();
    total += extra.size();
    bool conversations_changed = total != convs_.size();
    convs_.resize(total);
    size_t index = 0;
    bool has_team = false;
    for (const auto& conv : convs)
    {
        auto& row = convs_[index++];
        const auto id = conversation_id_for_item(conv);
        has_team |= is_team_conversation(id);
        if (!conversation_meta_equal(row.display, conv) || !(row.identity() == id))
        {
            row.display = conv;
            row.key = id;
            conversations_changed = true;
        }
    }
    for (const auto& source : extra)
    {
        if (!source.id.isValid()) continue;
        auto& row = convs_[index++];
        has_team |= is_team_conversation(source.id);
        auto& display = row.display;
        if (row.key == source.id && display.name == source.title.c_str() &&
            display.preview == source.subtitle.c_str() && display.unread == source.unread_count &&
            display.last_timestamp == source.last_timestamp) continue;
        row.key = source.id;
        display = {};
        display.name = source.title.c_str();
        display.preview = source.subtitle.c_str();
        display.unread = source.unread_count;
        display.last_timestamp = source.last_timestamp;
        conversations_changed = true;
    }
    if (index != total)
    {
        convs_.resize(index);
        conversations_changed = true;
    }

    const bool team_visibility_changed = team_btn_ &&
                                         (has_team == lv_obj_has_flag(team_btn_, LV_OBJ_FLAG_HIDDEN));

    if (!conversations_changed && !team_visibility_changed)
    {
        return;
    }

    CHAT_MESSAGE_LIST_LOG("[ChatMessageList] setConversations changed=%d team_visibility_changed=%d size=%u\n",
                          conversations_changed ? 1 : 0,
                          team_visibility_changed ? 1 : 0,
                          (unsigned)convs_.size());
    if (team_btn_)
    {
        if (has_team)
        {
            lv_obj_clear_flag(team_btn_, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_add_flag(team_btn_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (!has_team && filter_mode_ == FilterMode::Team)
    {
        filter_mode_ = FilterMode::Broadcast;
    }
    updateFilterHighlight();
    if (!updateListInPlace())
    {
        rebuildList();
    }
}

void ChatMessageListScreen::setDataLoading(const bool loading)
{
    if (!guard_ || !guard_->alive || data_loading_ == loading)
    {
        return;
    }

    data_loading_ = loading;
    rebuildList();
}

void ChatMessageListScreen::setSelected(int index)
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    if (index >= 0 && index < static_cast<int>(items_.size()) &&
        items_[index].btn != nullptr)
    {
        selected_index_ = index;
        return;
    }
    selected_index_ = -1;
}

void ChatMessageListScreen::setSelectedConversation(const ::chat::ConversationId& conv)
{
    setSelectedConversation(chat_presentation_adapters::toUiConversationId(conv));
}

void ChatMessageListScreen::setSelectedConversation(const ListId& conv)
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    selected_index_ = -1;
    for (size_t i = 0; i < items_.size(); ++i)
    {
        if (items_[i].conv == conv)
        {
            setSelected(static_cast<int>(i));
            if (lv_obj_get_group(items_[i].btn) == input_controller_.group())
                lv_group_focus_obj(items_[i].btn);
            return;
        }
    }
    if (filtered_count_ > items_.size()) rebuildPage(page_offset_, &conv);
}

bool ChatMessageListScreen::tryGetSelectedConversation(ListId* conv) const
{
    if (!guard_ || !guard_->alive || !conv)
    {
        return false;
    }
    if (selected_index_ >= 0 &&
        selected_index_ < static_cast<int>(items_.size()))
    {
        *conv = items_[selected_index_].conv;
        return true;
    }

    if (use_group_navigation())
    {
        lv_group_t* group = input_controller_.group();
        lv_obj_t* focused = group ? lv_group_get_focused(group) : nullptr;
        if (focused && lv_obj_is_valid(focused))
        {
            for (const auto& item : items_)
            {
                if (item.btn == focused)
                {
                    *conv = item.conv;
                    return true;
                }
            }
        }
    }

    return false;
}

ChatMessageListScreen::ListId ChatMessageListScreen::getSelectedConversation() const
{
    ListId conv{};
    (void)tryGetSelectedConversation(&conv);
    return conv;
}

lv_obj_t* ChatMessageListScreen::getItemButton(size_t index) const
{
    if (!guard_ || !guard_->alive)
    {
        return nullptr;
    }
    if (index >= items_.size())
    {
        return nullptr;
    }
    return items_[index].btn;
}

lv_obj_t* ChatMessageListScreen::getNavigationButton(size_t index) const
{
    if (index < items_.size()) return getItemButton(index);
    if (!isAlive() || index >= getNavigationCount()) return nullptr;
    return index == items_.size() && next_btn_ ? next_btn_ : previous_btn_;
}

bool ChatMessageListScreen::openSelectedActionMenu()
{
    if (!guard_ || !guard_->alive)
    {
        return false;
    }

    if (auto* group = input_controller_.group())
    {
        auto* focused = lv_group_get_focused(group);
        if (focused && (focused == next_btn_ || focused == previous_btn_))
        {
            lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
            return true;
        }
    }
    ListId conv{};
    if (!tryGetSelectedConversation(&conv))
    {
        return false;
    }
    openActionMenu(conv);
    return true;
}

void ChatMessageListScreen::setActionCallback(
    void (*cb)(ActionIntent intent, const ListId& conv, void*),
    void* user_data)
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    action_cb_ = cb;
    action_cb_user_data_ = user_data;
}

void ChatMessageListScreen::updateBatteryFromBoard()
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    ui_update_top_bar_battery(top_bar_);
}

bool ChatMessageListScreen::searchActive() const
{
    return search_query_[0] != '\0';
}

bool ChatMessageListScreen::conversationMatchesSearch(
    const ListRow& row) const
{
    if (!searchActive())
    {
        return true;
    }

    const auto& conv = row.display;
    if (contains_ci(conv.name.c_str(), search_query_)) return true;
    if (contains_ci(conv.preview.c_str(), search_query_)) return true;
    chat::ConversationId native;
    if (!chat_presentation_adapters::toCoreConversationId(row.identity(), native)) return false;
    char peer_hex[16] = {};
    std::snprintf(peer_hex,
                  sizeof(peer_hex),
                  "%08lX",
                  static_cast<unsigned long>(conv.id.peer));
    char destination_hash[chat::kReticulumPeerHashSize * 2U + 1U] = {};
    char identity_hash[chat::kReticulumPeerHashSize * 2U + 1U] = {};
    const chat::ReticulumPeerIdentity& identity =
        conversation_reticulum_identity(conv);
    if (chat::hasReticulumDestinationIdentity(identity))
    {
        format_hash_text(identity.destination_hash,
                         destination_hash,
                         sizeof(destination_hash));
        format_hash_text(identity.identity_hash,
                         identity_hash,
                         sizeof(identity_hash));
    }
    return contains_ci(peer_hex, search_query_) ||
           contains_ci(destination_hash, search_query_) ||
           contains_ci(identity_hash, search_query_);
}

void ChatMessageListScreen::buildFilteredConversations(std::vector<const ListRow*>& out)
{
    out.clear();
    out.reserve(convs_.size());
    for (const auto& row : convs_)
    {
        const auto id = row.identity();
        const auto mode = is_team_conversation(id)     ? FilterMode::Team
                          : is_direct_conversation(id) ? FilterMode::Direct
                                                       : FilterMode::Broadcast;
        if ((filter_mode_ == FilterMode::All || filter_mode_ == mode) && conversationMatchesSearch(row))
            out.push_back(&row);
    }
    std::stable_sort(out.begin(), out.end(), [](const ListRow* a, const ListRow* b)
                     {
                         const bool lhs_unread = a->display.unread > 0;
                         const bool rhs_unread = b->display.unread > 0;
                         if (lhs_unread != rhs_unread) return lhs_unread;
                         return a->display.last_timestamp > b->display.last_timestamp; });
    inbox_filter(out);
}

void ChatMessageListScreen::applyFilterPanelVisibility()
{
    if (!filter_panel_)
    {
        return;
    }
    if (lv_obj_has_flag(filter_panel_, LV_OBJ_FLAG_IGNORE_LAYOUT))
    {
        chat::ui::message_list::input::on_ui_refreshed(&input_controller_);
        return;
    }
    if (filter_panel_visible_)
    {
        lv_obj_clear_flag(filter_panel_, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(filter_panel_, LV_OBJ_FLAG_HIDDEN);
    }
    if (use_group_navigation())
    {
        chat::ui::message_list::input::on_ui_refreshed(&input_controller_);
    }
}

void ChatMessageListScreen::toggleFilterPanel()
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    if (use_group_navigation())
    {
        if (filter_panel_ && lv_obj_has_flag(filter_panel_, LV_OBJ_FLAG_HIDDEN))
            chat::ui::message_list::input::focus_filter(&input_controller_);
        else chat::ui::message_list::input::focus_list(&input_controller_);
    }
}

void ChatMessageListScreen::search_apply_cb(const char* text, void* user_data)
{
    auto* screen = static_cast<ChatMessageListScreen*>(user_data);
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    std::snprintf(screen->search_query_,
                  sizeof(screen->search_query_),
                  "%s",
                  text ? text : "");
    screen->rebuildPage(0, nullptr);
    if (use_group_navigation())
    {
        chat::ui::message_list::input::focus_list(&screen->input_controller_);
    }
}

void ChatMessageListScreen::search_clear_cb(void* user_data)
{
    auto* screen = static_cast<ChatMessageListScreen*>(user_data);
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    screen->search_query_[0] = '\0';
    screen->rebuildPage(0, nullptr);
    if (use_group_navigation())
    {
        chat::ui::message_list::input::focus_list(&screen->input_controller_);
    }
}

void ChatMessageListScreen::search_cancel_cb(void* user_data)
{
    auto* screen = static_cast<ChatMessageListScreen*>(user_data);
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    if (use_group_navigation())
    {
        chat::ui::message_list::input::focus_list(&screen->input_controller_);
    }
}

void ChatMessageListScreen::openSearchModal()
{
    if (::ui::components::floating_search_box::is_open(search_box_))
    {
        ::ui::components::floating_search_box::focus(search_box_);
        return;
    }

    ::ui::components::floating_search_box::Config config{};
    config.title = "Search chats";
    config.initial_text = search_query_;
    config.max_length = sizeof(search_query_) - 1U;
    config.restore_group = input_controller_.group();
    config.callbacks.apply = search_apply_cb;
    config.callbacks.clear = search_clear_cb;
    config.callbacks.cancel = search_cancel_cb;
    config.callbacks.user_data = this;
    (void)::ui::components::floating_search_box::open(
        search_box_,
        container_ ? container_ : lv_screen_active(),
        config);
}

void ChatMessageListScreen::prepareModalGroup()
{
    if (!modal_group_)
    {
        modal_group_ = lv_group_create();
    }
    lv_group_remove_all_objs(modal_group_);
    modal_prev_group_ = lv_group_get_default();
    if (!modal_prev_group_)
    {
        modal_prev_group_ = input_controller_.group();
    }
    set_default_group(modal_group_);
}

void ChatMessageListScreen::restoreModalGroup()
{
    lv_group_t* restore = modal_prev_group_;
    if (!restore)
    {
        restore = input_controller_.group();
    }
    if (restore)
    {
        set_default_group(restore);
    }
    modal_prev_group_ = nullptr;
    if (use_group_navigation())
    {
        chat::ui::message_list::input::on_ui_refreshed(&input_controller_);
        chat::ui::message_list::input::focus_list(&input_controller_);
    }
}

void ChatMessageListScreen::closeModal(lv_obj_t*& modal)
{
    if (!modal)
    {
        return;
    }
    lv_obj_del(modal);
    modal = nullptr;
    restoreModalGroup();
}

void ChatMessageListScreen::closeActionMenu()
{
    closeModal(action_menu_modal_);
}

void ChatMessageListScreen::closeDeleteConfirm()
{
    closeModal(delete_confirm_modal_);
}

bool ChatMessageListScreen::isModalOpen() const
{
    return action_menu_modal_ != nullptr || delete_confirm_modal_ != nullptr;
}

void ChatMessageListScreen::openActionMenu(const ListId& conv)
{
    if (!guard_ || !guard_->alive || isModalOpen())
    {
        return;
    }

    const bool allow_info = supports(conv, Command::Details);
    const bool allow_ping = supports(conv, Command::Ping);
    const bool allow_delete = supports(conv, Command::DeleteHistory);
    if (!allow_info && !allow_ping && !allow_delete)
    {
        schedule_action_async(ActionIntent::SelectConversation, conv);
        return;
    }
    modal_conv_ = conv;
    prepareModalGroup();
    const int row_gap = ::ui::page_profile::current().large_touch_hitbox ? 8 : 4;
    const int action_count = 2 + allow_info + allow_ping + allow_delete;
    const int modal_h = 58 + action_count * (action_button_height() + row_gap);
    lv_obj_t* win = create_modal_root(container_, 190, modal_h, action_menu_modal_);
    if (!win)
    {
        closeActionMenu();
        return;
    }
    lv_obj_add_event_cb(action_menu_modal_, modal_bg_key_cb, LV_EVENT_KEY, this);
    lv_obj_set_flex_flow(win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(win,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(win, row_gap, LV_PART_MAIN);

    std::string title = ::ui::i18n::tr("Conversation");
    for (const auto& row : convs_)
    {
        if (row.identity() == conv && !row.display.name.empty())
        {
            title = row.display.name;
            break;
        }
    }

    lv_obj_t* title_label = lv_label_create(win);
    ::ui::i18n::set_label_text_raw(title_label, title.c_str());
    apply_modal_label(title_label);
    lv_obj_set_width(title_label, LV_PCT(100));
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    lv_obj_t* list = lv_obj_create(win);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_height(list, 0);
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(list, 2, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);

    auto add_action = [&](ModalCommand command, const char* text)
    {
        lv_obj_t* btn = create_action_button(list, text);
        const size_t context_index = static_cast<size_t>(command);
        modal_button_contexts_[context_index].screen = this;
        modal_button_contexts_[context_index].command = command;
        lv_obj_add_event_cb(
            btn,
            action_menu_button_cb,
            LV_EVENT_CLICKED,
            &modal_button_contexts_[context_index]);
        lv_obj_add_event_cb(btn, action_menu_key_cb, LV_EVENT_KEY, this);
        lv_group_add_obj(modal_group_, btn);
        return btn;
    };

    lv_obj_t* first = add_action(ModalCommand::Chat, "Chat");
    if (allow_info) add_action(ModalCommand::Info, "Info");
    if (allow_ping)
    {
        add_action(ModalCommand::PingDestination, "Ping");
    }
    if (allow_delete) add_action(ModalCommand::Delete, "Delete");
    add_action(ModalCommand::Cancel, "Cancel");
    if (first)
    {
        lv_group_focus_obj(first);
    }
}

void ChatMessageListScreen::openDeleteConfirm(const ListId& conv)
{
    if (!guard_ || !guard_->alive || delete_confirm_modal_ || !supports(conv, Command::DeleteHistory))
    {
        return;
    }

    modal_conv_ = conv;
    closeActionMenu();
    prepareModalGroup();
    lv_obj_t* win = create_modal_root(container_, 260, 138, delete_confirm_modal_);
    if (!win)
    {
        closeDeleteConfirm();
        return;
    }
    lv_obj_add_event_cb(delete_confirm_modal_, modal_bg_key_cb, LV_EVENT_KEY, this);

    lv_obj_t* label = lv_label_create(win);
    apply_modal_label(label);
    ::ui::i18n::set_label_text(label, "Delete this chat?");
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    lv_obj_t* btn_row = lv_obj_create(win);
    lv_obj_set_size(btn_row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(btn_row, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row,
                          LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(btn_row, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_row, 0, LV_PART_MAIN);
    lv_obj_clear_flag(btn_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* confirm_btn = create_action_button(btn_row, "Delete");
    lv_obj_set_width(confirm_btn, ::ui::page_profile::resolve_compact_button_min_width());
    lv_obj_add_event_cb(confirm_btn, delete_confirm_cb, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(confirm_btn, action_menu_key_cb, LV_EVENT_KEY, this);

    lv_obj_t* cancel_btn = create_action_button(btn_row, "Cancel");
    lv_obj_set_width(cancel_btn, ::ui::page_profile::resolve_compact_button_min_width());
    lv_obj_add_event_cb(cancel_btn, delete_cancel_cb, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(cancel_btn, action_menu_key_cb, LV_EVENT_KEY, this);

    lv_group_add_obj(modal_group_, confirm_btn);
    lv_group_add_obj(modal_group_, cancel_btn);
    lv_group_focus_obj(cancel_btn);
}

// ------------------------------------------------
// Keep filtering and selection independent of the mounted page.
// ------------------------------------------------
void ChatMessageListScreen::rebuildList()
{
    ListId previous{};
    rebuildPage(page_offset_, tryGetSelectedConversation(&previous) ? &previous : nullptr);
}

void ChatMessageListScreen::change_page_cb(lv_event_t* event)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(event));
    if (!screen || !screen->isAlive() || screen->isModalOpen()) return;
    const auto* button = lv_event_get_current_target_obj(event);
    if (button != screen->next_btn_ && button != screen->previous_btn_) return;

    // The pressed control belongs to the page being replaced. Keep it alive
    // through release, and ignore a repeated click for the old page.
    struct Move
    {
        LifetimeGuard* guard;
        ChatMessageListScreen* screen;
        size_t from;
        size_t to;
    };
    const size_t from = screen->page_offset_;
    auto* move = new (std::nothrow) Move{screen->guard_, screen, from,
                                         button == screen->next_btn_ ? from + kPageSize : from - kPageSize};
    if (!move) return;
    ::ui::support::queue_chat_action(
        [](void* data)
        {
            auto* move = static_cast<Move*>(data);
            auto* screen = move->screen;
            if (move->guard->alive && move->from == screen->page_offset_ && !screen->isModalOpen() &&
                !::ui::components::floating_search_box::is_open(screen->search_box_))
            {
                screen->rebuildPage(move->to, nullptr);
                chat::ui::message_list::input::focus_list(&screen->input_controller_);
            }
            ::ui::support::release_chat_guard(move->guard);
            delete move;
        },
        move);
}

void ChatMessageListScreen::rebuildPage(size_t offset, const ListId* preferred)
{
    if (!guard_ || !guard_->alive || !list_panel_ || !lv_obj_is_valid(list_panel_))
    {
        return;
    }
    // Retain row focus on a live refresh without taking it from a menu.
    auto* group = input_controller_.group();
    const bool reading = group && !isModalOpen() && !::ui::components::floating_search_box::is_open(search_box_) &&
                         std::any_of(items_.begin(), items_.end(), [group](const auto& row)
                                     { return row.btn == lv_group_get_focused(group); });
    std::vector<const ListRow*> filtered;
    buildFilteredConversations(filtered);
    filtered_count_ = filtered.size();
    page_offset_ = filtered.empty() ? 0 : std::min(offset, (filtered.size() - 1) / kPageSize * kPageSize);
    if (preferred)
    {
        for (size_t i = 0; i < filtered.size(); ++i)
            if (filtered[i]->key == *preferred)
            {
                page_offset_ = i / kPageSize * kPageSize;
                break;
            }
    }
    const auto* title = ::ui::i18n::tr("MESSAGES");
    if (filtered.size() > kPageSize)
    {
        char page_title[96];
        std::snprintf(page_title, sizeof(page_title), "%s %u/%u", title,
                      static_cast<unsigned>(1 + page_offset_ / kPageSize),
                      static_cast<unsigned>(1 + (filtered.size() - 1) / kPageSize));
        ::ui::widgets::top_bar_set_title(top_bar_, page_title);
    }
    else ::ui::widgets::top_bar_set_title(top_bar_, title);

    // Deleting a focused LVGL button can synchronously focus a sibling.
    // Retire all references before any of those callbacks can run.
    items_.clear();
    previous_btn_ = next_btn_ = nullptr;
    list_back_btn_ = nullptr;
    selected_index_ = -1;
    lv_obj_clean(list_panel_);
    const size_t end = std::min(filtered.size(), page_offset_ + kPageSize);
    items_.reserve(end - page_offset_);
    for (size_t index = page_offset_; index < end; ++index)
    {
        const auto* row = filtered[index];
        const auto& conv = row->display;
        MessageItem item{};
        item.conv = row->identity();

        // ----- Layout -----
        auto w = chat::ui::layout::create_message_item(list_panel_);
        item.btn = w.btn;
        item.name_label = w.name_label;
        item.preview_label = w.preview_label;
        item.time_label = w.time_label;
        item.unread_label = w.unread_label;

        // ----- Styles -----
        chat::ui::message_list::styles::apply_item_btn(item.btn);
        lv_obj_add_flag(item.btn, LV_OBJ_FLAG_EVENT_BUBBLE);
        chat::ui::message_list::styles::apply_label_name(item.name_label);
        chat::ui::message_list::styles::apply_label_preview(item.preview_label);
        chat::ui::message_list::styles::apply_label_time(item.time_label);
        chat::ui::message_list::styles::apply_label_unread(item.unread_label);
        disable_touch_click_focus_recursive(item.btn);
        lv_obj_clear_state(item.btn, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));

        // ----- Content -----
        chat::ui::layout::MessageItemWidgets widgets{
            item.btn,
            item.name_label,
            item.preview_label,
            item.time_label,
            item.unread_label,
        };
        chat::ui::layout::populate_message_item(widgets, conv);

        // ----- Events (unchanged) -----
        lv_obj_add_event_cb(item.btn, item_event_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(item.btn, page_shortcut_cb, LV_EVENT_KEY, this);
        if (use_group_navigation())
        {
            lv_obj_add_event_cb(item.btn, item_focused_cb, LV_EVENT_FOCUSED, this);
        }
        items_.push_back(item);
        if (preferred && item.conv == *preferred)
            selected_index_ = static_cast<int>(items_.size() - 1);
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] rebuildList item index=%u btn=%p\n",
                              (unsigned)(items_.size() - 1),
                              item.btn);
    }

    if (items_.empty())
    {
        lv_obj_t* placeholder = chat::ui::layout::create_placeholder(list_panel_);
        chat::ui::message_list::styles::apply_label_placeholder(placeholder);
        const char* placeholder_text = searchActive()
                                           ? "No matches"
                                           : (data_loading_ ? "Loading messages..." : "No messages");
        ::ui::i18n::set_label_text(placeholder, placeholder_text);
        ::ui::fonts::apply_localized_font(placeholder, lv_label_get_text(placeholder), ::ui::fonts::ui_chrome_font());
    }

    auto page_button = [&](const char* label)
    {
        auto* button = create_action_button(list_panel_, label);
        lv_obj_add_event_cb(button, change_page_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(button, page_shortcut_cb, LV_EVENT_KEY, this);
        lv_obj_add_event_cb(button, item_focused_cb, LV_EVENT_FOCUSED, this);
        return button;
    };
    if (end < filtered.size()) next_btn_ = page_button("Next");
    if (page_offset_ > 0) previous_btn_ = page_button("Previous");
    if (show_second_column_back())
    {
        list_back_btn_ = lv_obj_create(list_panel_);
        lv_obj_add_flag(list_back_btn_, LV_OBJ_FLAG_CLICKABLE);
        if (::ui::components::info_card::use_tdeck_layout())
        {
            ::ui::components::info_card::configure_item(list_back_btn_, 28);
            lv_obj_set_style_pad_row(list_back_btn_, 0, LV_PART_MAIN);
            lv_obj_set_flex_flow(list_back_btn_, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(list_back_btn_, LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        }
        else
        {
            lv_obj_set_size(list_back_btn_, LV_PCT(100), 28);
            lv_obj_clear_flag(list_back_btn_, LV_OBJ_FLAG_SCROLLABLE);
        }
        chat::ui::message_list::styles::apply_item_btn(list_back_btn_);
        lv_obj_add_flag(list_back_btn_, LV_OBJ_FLAG_EVENT_BUBBLE);
        disable_touch_click_focus_recursive(list_back_btn_);
        lv_obj_clear_state(list_back_btn_, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
        lv_obj_t* back_label = lv_label_create(list_back_btn_);
        lv_obj_add_flag(back_label, LV_OBJ_FLAG_EVENT_BUBBLE);
        ::ui::i18n::set_label_text(back_label, "Back");
        ::ui::fonts::apply_localized_font(back_label, lv_label_get_text(back_label), ::ui::fonts::ui_chrome_font());
        chat::ui::message_list::styles::apply_label_name(back_label);
        lv_obj_center(back_label);
        lv_obj_add_event_cb(list_back_btn_, list_back_event_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(list_back_btn_, page_shortcut_cb, LV_EVENT_KEY, this);
        if (use_group_navigation())
        {
            lv_obj_add_event_cb(list_back_btn_, item_focused_cb, LV_EVENT_FOCUSED, this);
        }
        CHAT_MESSAGE_LIST_LOG("[ChatMessageList] rebuildList back_btn=%p\n", list_back_btn_);
    }

    if (!preferred) lv_obj_scroll_to_y(list_panel_, 0, LV_ANIM_OFF);
    if (use_group_navigation())
    {
        const int retained = selected_index_;
        if (reading) chat::ui::message_list::input::focus_list(&input_controller_);
        else chat::ui::message_list::input::on_ui_refreshed(&input_controller_);
        // LVGL may reuse a deleted button's address. Restore by identity
        // after binding the new group, never while a menu owns the focus.
        if ((reading || interaction::inbox() == interaction::Inbox::Default) && group &&
            retained >= 0 && static_cast<size_t>(retained) < items_.size() &&
            lv_obj_get_group(items_[retained].btn) == group)
            lv_group_focus_obj(items_[retained].btn);
    }
    disable_touch_click_focus_recursive(container_);
    CHAT_MESSAGE_LIST_LOG("[ChatMessageList] rebuildList done items=%u selected_after=%d input_group=%p\n",
                          static_cast<unsigned>(items_.size()),
                          selected_index_,
                          input_controller_.group());
}

bool ChatMessageListScreen::updateListInPlace()
{
    if (!guard_ || !guard_->alive || !list_panel_ || !lv_obj_is_valid(list_panel_))
    {
        return false;
    }
    std::vector<const ListRow*> filtered;
    buildFilteredConversations(filtered);

    if (filtered.size() != filtered_count_ || page_offset_ + items_.size() > filtered.size())
    {
        return false;
    }

    for (size_t index = 0; index < items_.size(); ++index)
    {
        if (!(items_[index].conv == filtered[page_offset_ + index]->identity()))
        {
            return false;
        }
    }

    for (size_t index = 0; index < items_.size(); ++index)
    {
        updateListItem(index, filtered[page_offset_ + index]->display);
    }
    return true;
}

void ChatMessageListScreen::updateListItem(const size_t index,
                                           const chat::ConversationMeta& conv)
{
    if (index >= items_.size())
    {
        return;
    }

    MessageItem& item = items_[index];
    chat::ui::layout::MessageItemWidgets widgets{
        item.btn,
        item.name_label,
        item.preview_label,
        item.time_label,
        item.unread_label,
    };
    chat::ui::layout::populate_message_item(widgets, conv);
}

void ChatMessageListScreen::item_event_cb(lv_event_t* e)
{
    auto* screen =
        static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }

    lv_obj_t* item = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    CHAT_MESSAGE_LIST_LOG("[ChatMessageList] item_click current=%p target=%p selected_before=%d\n",
                          item,
                          lv_event_get_target(e),
                          screen->selected_index_);
    for (size_t i = 0; i < screen->items_.size(); i++)
    {
        if (screen->items_[i].btn == item)
        {
            if (interaction::inbox() == interaction::Inbox::Preview && event_input_is_pointer(e) &&
                lv_obj_has_flag(screen->items_[i].preview_label, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_group(item))
            {
                lv_group_focus_obj(item);
                lv_obj_remove_flag(screen->items_[i].preview_label, LV_OBJ_FLAG_HIDDEN);
                lv_obj_scroll_to_view(item, LV_ANIM_OFF);
                return;
            }
            screen->setSelected(static_cast<int>(i));
            normalize_touch_focus_tree(screen->container_);
            CHAT_MESSAGE_LIST_LOG("[ChatMessageList] item_click matched index=%u selected_after=%d\n",
                                  static_cast<unsigned>(i),
                                  screen->selected_index_);
            screen->openActionMenu(screen->items_[i].conv);
            break;
        }
    }
}

void ChatMessageListScreen::list_back_event_cb(lv_event_t* e)
{
    auto* screen =
        static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    (void)lv_event_get_current_target(e);
    if (use_group_navigation() && !event_input_is_pointer(e))
    {
        chat::ui::message_list::input::focus_filter(&screen->input_controller_);
    }
}

void ChatMessageListScreen::item_focused_cb(lv_event_t* e)
{
    auto* screen =
        static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    lv_obj_t* item = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    if (item && lv_obj_is_valid(item))
    {
        const auto mode = interaction::inbox();
        if (item != screen->list_back_btn_)
        {
            for (size_t i = 0; i < screen->items_.size(); ++i)
            {
                if (screen->items_[i].btn != item) continue;
                screen->setSelected(static_cast<int>(i));
                if (mode == interaction::Inbox::Preview)
                {
                    for (auto& entry : screen->items_)
                    {
                        if (entry.btn == item) lv_obj_remove_flag(entry.preview_label, LV_OBJ_FLAG_HIDDEN);
                        else if (!lv_obj_has_flag(entry.preview_label, LV_OBJ_FLAG_HIDDEN))
                            lv_obj_add_flag(entry.preview_label, LV_OBJ_FLAG_HIDDEN);
                    }
                    lv_obj_update_layout(screen->list_panel_);
                }
                if (mode == interaction::Inbox::Tiles)
                {
                    lv_obj_update_layout(screen->list_panel_);
                    const auto* first = screen->items_[i - i % 4].btn;
                    lv_obj_scroll_to_y(screen->list_panel_, lv_obj_get_y(first), LV_ANIM_OFF);
                    return;
                }
                break;
            }
        }
        lv_obj_scroll_to_view(item, LV_ANIM_OFF);
    }
}

void ChatMessageListScreen::filter_click_cb(lv_event_t* e)
{
    auto* screen =
        static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    lv_obj_t* tgt = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    if (tgt == screen->direct_btn_)
    {
        screen->setFilterMode(
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
            FilterMode::All
#else
            FilterMode::Direct
#endif
        );
    }
    else if (tgt == screen->broadcast_btn_)
    {
        screen->setFilterMode(FilterMode::Broadcast);
    }
    else if (tgt == screen->team_btn_)
    {
        screen->setFilterMode(FilterMode::Team);
    }
    CHAT_MESSAGE_LIST_LOG("[ChatMessageList] filter_click target=%p pointer=%d mode=%d\n",
                          tgt,
                          event_input_is_pointer(e) ? 1 : 0,
                          static_cast<int>(screen->filter_mode_));
    normalize_touch_focus_tree(screen->container_);
    if (use_group_navigation() && !event_input_is_pointer(e))
    {
        chat::ui::message_list::input::focus_list(&screen->input_controller_);
    }
}

void ChatMessageListScreen::action_menu_button_cb(lv_event_t* e)
{
    auto* ctx = static_cast<ModalButtonContext*>(lv_event_get_user_data(e));
    ChatMessageListScreen* screen = ctx ? ctx->screen : nullptr;
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }

    const ListId conv = screen->modal_conv_;
    switch (ctx->command)
    {
    case ModalCommand::Chat:
        screen->closeActionMenu();
        screen->schedule_action_async(ActionIntent::SelectConversation, conv);
        break;
    case ModalCommand::Info:
        screen->closeActionMenu();
        screen->schedule_action_async(ActionIntent::ShowInfo, conv);
        break;
    case ModalCommand::PingDestination:
        screen->closeActionMenu();
        screen->schedule_action_async(ActionIntent::PingDestination, conv);
        break;
    case ModalCommand::Delete:
        screen->openDeleteConfirm(conv);
        break;
    case ModalCommand::Cancel:
    default:
        screen->closeActionMenu();
        break;
    }
}

void ChatMessageListScreen::action_menu_key_cb(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive ||
        lv_event_get_code(e) != LV_EVENT_KEY)
    {
        return;
    }
    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
    {
        screen->closeActionMenu();
        screen->closeDeleteConfirm();
        lv_event_stop_processing(e);
    }
}

void ChatMessageListScreen::modal_bg_key_cb(lv_event_t* e)
{
    action_menu_key_cb(e);
}

void ChatMessageListScreen::delete_confirm_cb(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    const ListId conv = screen->modal_conv_;
    screen->closeDeleteConfirm();
    screen->schedule_action_async(ActionIntent::DeleteConversation, conv);
}

void ChatMessageListScreen::delete_cancel_cb(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    screen->closeDeleteConfirm();
}

void ChatMessageListScreen::page_shortcut_cb(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen || !screen->guard_ || !screen->guard_->alive ||
        lv_event_get_code(e) != LV_EVENT_KEY)
    {
        return;
    }
    if (::ui::components::floating_search_box::is_open(screen->search_box_))
    {
        return;
    }
    if (screen->isModalOpen())
    {
        return;
    }

    const uint32_t key = lv_event_get_key(e);
    if (key == '[' || key == ']')
    {
        auto* button = key == ']' ? screen->next_btn_ : screen->previous_btn_;
        if (button) lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        lv_event_stop_bubbling(e);
        lv_event_stop_processing(e);
        return;
    }
    const auto mode = interaction::inbox();
    const bool horizontal = key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    if (mode != interaction::Inbox::Default)
    {
        const int index = screen->selected_index_;
        const int count = static_cast<int>(screen->items_.size());
        auto* target = lv_event_get_target_obj(e);
        const bool row = index >= 0 && index < count && screen->items_[index].btn == target;
        const bool rotate = mode == interaction::Inbox::Preview;
        if (rotate ? (key == 'n' || key == 'N') : (key >= '1' && key <= '3'))
        {
            lv_event_stop_bubbling(e);
            lv_event_stop_processing(e);
            // The action can replace the page containing the key target.
            // Leave its event stack before deleting any mounted buttons.
            struct Shortcut
            {
                LifetimeGuard* guard;
                ChatMessageListScreen* screen;
                unsigned id;
            };
            auto* command = new (std::nothrow) Shortcut{screen->guard_, screen, rotate ? 0U : key - '1'};
            if (!command) return;
            ::ui::support::queue_chat_action(
                [](void* data)
                {
                    auto* command = static_cast<Shortcut*>(data);
                    if (command->guard->alive) command->screen->inbox_action(command->id);
                    ::ui::support::release_chat_guard(command->guard);
                    delete command;
                },
                command);
            return;
        }
        // A remembered row must not hijack Back/Menu or delete by stale focus.
        if (!row && (key == LV_KEY_ENTER || key == ' ' || key == 'd' || key == 'D' ||
                     key == 'c' || key == 'C' || key == 'i' || key == 'I' || key == 'p' || key == 'P'))
            return;
        if (row && mode == interaction::Inbox::Preview && horizontal)
        {
            auto* preview = screen->items_[index].preview_label;
            if (key == LV_KEY_LEFT) lv_obj_add_flag(preview, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(preview, LV_OBJ_FLAG_HIDDEN);
            lv_obj_scroll_to_view(target, LV_ANIM_OFF);
            lv_event_stop_bubbling(e);
            lv_event_stop_processing(e);
            return;
        }
        if (row && (horizontal || (mode == interaction::Inbox::Tiles && (key == LV_KEY_UP || key == LV_KEY_DOWN))))
        {
            int stride = horizontal ? 1 : 2;
            if (mode == interaction::Inbox::Ledger)
            {
                // A badge can stretch its own row. Derive a stable page stride
                // from the configured row height so a reverse jump retraces it.
                const auto height = std::max<lv_coord_t>(1, lv_obj_get_style_min_height(target, LV_PART_MAIN));
                stride = std::max<lv_coord_t>(1, lv_obj_get_content_height(screen->list_panel_) / height);
            }
            const bool previous = key == LV_KEY_LEFT || key == LV_KEY_UP;
            const int next = std::clamp(index + (previous ? -stride : stride), 0, count - 1);
            // Leave the outer edges to the page controller for Back and Menu.
            if (next != index)
            {
                lv_event_stop_bubbling(e);
                lv_event_stop_processing(e);
                lv_group_focus_obj(screen->items_[next].btn);
                return;
            }
        }
    }
    bool row_focused = true;
    if (auto* group = screen->input_controller_.group())
    {
        if (auto* focused = lv_group_get_focused(group))
        {
            row_focused = false;
            for (std::size_t index = 0; index < screen->items_.size(); ++index)
                if (screen->items_[index].btn == focused)
                {
                    screen->setSelected(static_cast<int>(index));
                    row_focused = true;
                    break;
                }
        }
    }
    ListId conv{};
    const bool has_selected = row_focused && screen->tryGetSelectedConversation(&conv);
    if ((key == LV_KEY_ENTER || key == ' ') && has_selected)
    {
        if (key == LV_KEY_ENTER && ::ui::support::enter_generates_click()) return;
        screen->openActionMenu(conv);
        lv_event_stop_processing(e);
        return;
    }
    if ((key == 'c' || key == 'C') && has_selected)
    {
        screen->schedule_action_async(ActionIntent::SelectConversation, conv);
        lv_event_stop_processing(e);
        return;
    }
    if ((key == 'i' || key == 'I') && has_selected && screen->supports(conv, Command::Details))
    {
        screen->schedule_action_async(ActionIntent::ShowInfo, conv);
        lv_event_stop_processing(e);
        return;
    }
    if ((key == 'p' || key == 'P') && has_selected &&
        screen->supports(conv, Command::Ping))
    {
        screen->schedule_action_async(ActionIntent::PingDestination, conv);
        lv_event_stop_processing(e);
        return;
    }
    if ((key == 'd' || key == 'D') && has_selected)
    {
        screen->openDeleteConfirm(conv);
        lv_event_stop_processing(e);
        return;
    }
    if (is_search_shortcut_key(key))
    {
        screen->openSearchModal();
        lv_event_stop_processing(e);
        return;
    }
    if (is_filter_toggle_shortcut_key(key))
    {
        screen->toggleFilterPanel();
        lv_event_stop_processing(e);
        return;
    }
}

void ChatMessageListScreen::updateFilterHighlight()
{
    if (!direct_btn_ || !broadcast_btn_)
    {
        return;
    }
    lv_obj_clear_state(direct_btn_, LV_STATE_CHECKED);
    lv_obj_clear_state(broadcast_btn_, LV_STATE_CHECKED);
    if (team_btn_)
    {
        lv_obj_clear_state(team_btn_, LV_STATE_CHECKED);
    }
    if (filter_mode_ == FilterMode::Direct || filter_mode_ == FilterMode::All)
    {
        lv_obj_add_state(direct_btn_, LV_STATE_CHECKED);
    }
    else if (filter_mode_ == FilterMode::Broadcast)
    {
        lv_obj_add_state(broadcast_btn_, LV_STATE_CHECKED);
    }
    else if (team_btn_)
    {
        lv_obj_add_state(team_btn_, LV_STATE_CHECKED);
    }
}

void ChatMessageListScreen::setFilterMode(FilterMode mode)
{
    if (!guard_ || !guard_->alive)
    {
        return;
    }
    if (filter_mode_ == mode)
    {
        return;
    }
    filter_mode_ = mode;
    updateFilterHighlight();
    rebuildPage(0, nullptr);
}

void ChatMessageListScreen::handle_back(void* user_data)
{
    auto* screen = static_cast<ChatMessageListScreen*>(user_data);
    if (!screen || !screen->guard_ || !screen->guard_->alive)
    {
        return;
    }
    screen->schedule_action_async(ActionIntent::Back, ListId{});
}

void ChatMessageListScreen::async_action_cb(void* user_data)
{
    auto* payload = static_cast<ActionPayload*>(user_data);
    if (!payload)
    {
        return;
    }
    LifetimeGuard* guard = payload->guard;
    if (guard && guard->alive && payload->action_cb)
    {
        payload->action_cb(payload->intent, payload->conv, payload->user_data);
    }
    ::ui::support::release_chat_guard(guard);
    delete payload;
}

void ChatMessageListScreen::on_root_deleted(lv_event_t* e)
{
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen)
    {
        return;
    }
    screen->handle_root_deleted();
}

void ChatMessageListScreen::handle_root_deleted()
{
    if ((!guard_ || !guard_->alive) && container_ == nullptr)
    {
        return;
    }

    ::ui::support::detach_chat_guard(guard_);
    action_cb_ = nullptr;
    action_cb_user_data_ = nullptr;

    ::ui::components::floating_search_box::close(search_box_);
    closeActionMenu();
    closeDeleteConfirm();
    restoreModalGroup();
    if (modal_group_)
    {
        lv_group_del(modal_group_);
        modal_group_ = nullptr;
    }
    if (use_group_navigation())
    {
        chat::ui::message_list::input::cleanup(&input_controller_);
    }

    if (top_bar_.back_btn)
    {
        ::ui::widgets::top_bar_set_back_callback(top_bar_, nullptr, nullptr);
    }

    items_.clear();
    convs_.clear();

    container_ = nullptr;
    filter_panel_ = nullptr;
    list_panel_ = nullptr;
    direct_btn_ = nullptr;
    broadcast_btn_ = nullptr;
    list_back_btn_ = nullptr;
}

void ChatMessageListScreen::schedule_action_async(ActionIntent intent,
                                                  const ListId& conv)
{
    if (!guard_ || !guard_->alive || !action_cb_)
    {
        return;
    }
    auto* payload = new (std::nothrow) ActionPayload();
    if (!payload) return;
    payload->guard = guard_;
    payload->action_cb = action_cb_;
    payload->user_data = action_cb_user_data_;
    payload->intent = intent;
    payload->conv = conv;
    ::ui::support::queue_chat_action(async_action_cb, payload);
}

} // namespace ui
} // namespace chat

#endif
