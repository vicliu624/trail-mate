#if defined(ARDUINO_T_WATCH_S3)

#include "ui/screens/chat_watch/chat_message_list_components_watch.h"
#include "ui/support/queued_chat_action.h"
#include "ui/theme/layout.h"

#include "chat/infra/mesh_protocol_utils.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "ui/localization.h"
#include "ui/screens/chat/chat_protocol_support.h"
#include "ui/ui_common.h"
#include "ui/ui_theme.h"
#include <cstdio>
#include <string>

namespace
{
constexpr lv_coord_t kMenuButtonHeight = 46;

const char* protocol_short_label(chat::MeshProtocol protocol)
{
    return chat::infra::meshProtocolShortName(protocol);
}

} // namespace

namespace chat::ui
{

ChatMessageListScreen::ChatMessageListScreen(lv_obj_t* parent)
{
    guard_ = new LifetimeGuard();
    guard_->alive = true;

    container_ = lv_obj_create(parent);
    lv_obj_add_event_cb(
        container_, [](lv_event_t* event)
        {
            auto* self = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(event));
            ::ui::support::detach_chat_guard(self->guard_);
            self->container_ = nullptr;
            self->menu_panel_ = nullptr;
            self->direct_btn_ = self->broadcast_btn_ = self->back_btn_ = nullptr;
            self->direct_label_ = self->broadcast_label_ = self->back_label_ = nullptr;
            self->list_items_.clear(); },
        LV_EVENT_DELETE, this);
    lv_obj_set_size(container_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(container_, ::ui::theme::page_bg(), 0);
    lv_obj_set_style_bg_opa(container_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    menu_panel_ = lv_obj_create(container_);
    lv_obj_set_size(menu_panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_align(menu_panel_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_opa(menu_panel_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(menu_panel_, 0, 0);
    lv_obj_set_style_pad_left(menu_panel_, 16, 0);
    lv_obj_set_style_pad_right(menu_panel_, 16, 0);
    lv_obj_set_style_pad_top(menu_panel_, 14, 0);
    lv_obj_set_style_pad_bottom(menu_panel_, 14, 0);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatInbox);
    lv_obj_set_style_pad_row(menu_panel_, plan.native() ? 12 : plan.gap(), 0);
    lv_obj_set_flex_flow(menu_panel_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(menu_panel_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(menu_panel_, LV_OBJ_FLAG_SCROLLABLE);

    showMenu();
}

ChatMessageListScreen::~ChatMessageListScreen()
{
    if (container_) lv_obj_del(container_);
    ::ui::support::detach_chat_guard(guard_);
}

void ChatMessageListScreen::setConversations(const std::vector<chat::ConversationMeta>& convs,
                                             const std::vector<::ui::chat::ConversationRow>& extra)
{
    // Keep only fields displayed on the watch. The queued click owns the
    // entire address even if this vector is refreshed before dispatch.
    const auto previous = getSelectedConversation();
    convs_.clear();
    convs_.reserve(convs.size() + extra.size());
    for (const auto& row : extra)
    {
        if (row.id.isValid())
            convs_.push_back({row.id, row.title.c_str(), static_cast<int>(row.unread_count)});
    }
    for (const auto& row : convs)
    {
        const auto id = chat_presentation_adapters::toUiConversationId(row.id);
        if (id.isValid() && row.id.channel != chat::ChannelId::TEAM)
            convs_.push_back({id, row.name, row.unread});
    }
    refreshTargets();
    if (view_mode_ == ViewMode::Menu)
    {
        rebuildMenu();
    }
    else
    {
        rebuildList();
        setSelectedConversation(previous);
    }
}

void ChatMessageListScreen::updateBatteryFromBoard()
{
    (void)0;
}

void ChatMessageListScreen::setSelected(int index)
{
    selected_index_ = index;
}

void ChatMessageListScreen::setSelectedConversation(const ListId& conv)
{
    for (size_t i = 0; i < list_items_.size(); ++i)
    {
        if (!list_items_[i].is_back && list_items_[i].conv == conv)
        {
            selected_index_ = static_cast<int>(i);
            return;
        }
    }
    selected_index_ = 0;
}

bool ChatMessageListScreen::tryGetSelectedConversation(ListId* conv) const
{
    if (!conv || view_mode_ == ViewMode::Menu)
    {
        return false;
    }

    if (selected_index_ < 0 || selected_index_ >= static_cast<int>(list_items_.size()) ||
        list_items_[selected_index_].is_back)
    {
        return false;
    }

    *conv = list_items_[selected_index_].conv;
    return true;
}

ChatMessageListScreen::ListId ChatMessageListScreen::getSelectedConversation() const
{
    ListId conv{};
    if (!tryGetSelectedConversation(&conv))
    {
        return {};
    }
    return conv;
}

void ChatMessageListScreen::setActionCallback(void (*cb)(ActionIntent intent,
                                                         const ListId& conv,
                                                         void*),
                                              void* user_data)
{
    action_cb_ = cb;
    action_cb_user_data_ = user_data;
}

lv_obj_t* ChatMessageListScreen::getItemButton(size_t index) const
{
    if (index >= list_items_.size())
    {
        return nullptr;
    }
    return list_items_[index].btn;
}

void ChatMessageListScreen::showMenu()
{
    view_mode_ = ViewMode::Menu;
    if (!menu_panel_)
    {
        return;
    }
    lv_obj_clear_flag(menu_panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(menu_panel_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clean(menu_panel_);
    list_items_.clear();

    auto make_btn = [&](lv_obj_t** btn_out, lv_obj_t** label_out, const char* text)
    {
        lv_obj_t* btn = lv_btn_create(menu_panel_);
        lv_obj_set_width(btn, LV_PCT(100));
        lv_obj_set_height(btn, kMenuButtonHeight);
        lv_obj_set_style_bg_color(btn, ::ui::theme::surface(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(btn, ::ui::theme::border(), LV_PART_MAIN);
        lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
        lv_obj_set_style_pad_left(btn, 12, LV_PART_MAIN);
        lv_obj_set_style_pad_right(btn, 12, LV_PART_MAIN);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(btn, menu_event_cb, LV_EVENT_CLICKED, this);
        lv_obj_t* label = lv_label_create(btn);
        lv_label_set_text(label, text);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_text_color(label, ::ui::theme::text(), 0);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
        if (btn_out) *btn_out = btn;
        if (label_out) *label_out = label;
    };

    make_btn(&direct_btn_, &direct_label_, "Direct");
    make_btn(&broadcast_btn_, &broadcast_label_, "Broadcast");
    make_btn(&back_btn_, &back_label_, "Back");
    // Back is the only header control on Watch. Keep the channel order.
    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatInbox);
    if (!plan.native() && !plan.reverse()) lv_obj_move_to_index(back_btn_, 0);
    rebuildMenu();
}

void ChatMessageListScreen::showList(ViewMode mode)
{
    view_mode_ = mode;
    selected_index_ = 0;
    if (!menu_panel_)
    {
        return;
    }
    lv_obj_add_flag(menu_panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(menu_panel_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(menu_panel_, LV_SCROLLBAR_MODE_ACTIVE);
    rebuildList();
}

void ChatMessageListScreen::refreshTargets()
{
    has_direct_ = false;
    has_broadcast_ = false;
    direct_unread_ = 0;
    broadcast_unread_ = 0;
    broadcast_conv_ = chat_presentation_adapters::toUiConversationId(
        chat::ConversationId(chat::ChannelId::PRIMARY, 0, support::active_mesh_protocol()));

    for (const auto& conv : convs_)
    {
        if (conv.id.kind != ::ui::chat::ConversationKind::DirectPeer)
        {
            if (!has_broadcast_)
            {
                broadcast_conv_ = conv.id;
                has_broadcast_ = true;
            }
            broadcast_unread_ += conv.unread;
            continue;
        }

        has_direct_ = true;
        direct_unread_ += conv.unread;
    }
}

void ChatMessageListScreen::rebuildMenu()
{
    if (!direct_label_ || !broadcast_label_ || !back_label_)
    {
        return;
    }

    if (direct_unread_ > 0)
    {
        const std::string text = ::ui::i18n::format("Direct (%d)", direct_unread_);
        lv_label_set_text(direct_label_, text.c_str());
    }
    else
    {
        ::ui::i18n::set_label_text(direct_label_, "Direct");
    }

    if (broadcast_unread_ > 0)
    {
        const std::string text = ::ui::i18n::format("Broadcast (%d)", broadcast_unread_);
        lv_label_set_text(broadcast_label_, text.c_str());
    }
    else
    {
        ::ui::i18n::set_label_text(broadcast_label_, "Broadcast");
    }

    ::ui::i18n::set_label_text(back_label_, "Back");

    if (!has_direct_)
    {
        lv_obj_add_state(direct_btn_, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_clear_state(direct_btn_, LV_STATE_DISABLED);
    }

    if (!has_broadcast_)
    {
        lv_obj_add_state(broadcast_btn_, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_clear_state(broadcast_btn_, LV_STATE_DISABLED);
    }
}

void ChatMessageListScreen::rebuildList()
{
    if (!menu_panel_)
    {
        return;
    }
    // Both navigation and a live conversation refresh rebuild this list.
    lv_obj_clean(menu_panel_);
    list_items_.clear();

    bool show_direct = (view_mode_ == ViewMode::ListDirect);
    bool show_broadcast = (view_mode_ == ViewMode::ListBroadcast);
    int item_count = 0;

    for (const auto& conv : convs_)
    {
        if (show_direct != (conv.id.kind == ::ui::chat::ConversationKind::DirectPeer)) continue;

        ListItem item{};
        item.conv = conv.id;
        item.is_back = false;

        lv_obj_t* btn = lv_btn_create(menu_panel_);
        item.btn = btn;
        lv_obj_set_width(btn, LV_PCT(100));
        lv_obj_set_height(btn, kMenuButtonHeight);
        lv_obj_set_style_bg_color(btn, ::ui::theme::surface(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(btn, ::ui::theme::border(), LV_PART_MAIN);
        lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
        lv_obj_set_style_pad_left(btn, 12, LV_PART_MAIN);
        lv_obj_set_style_pad_right(btn, 12, LV_PART_MAIN);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(btn, menu_event_cb, LV_EVENT_CLICKED, this);

        lv_obj_t* label = lv_label_create(btn);
        item.label = label;
        std::string name = conv.name.empty() ? ::ui::i18n::tr("Chat") : conv.name;
        chat::MeshProtocol owner{};
        if (chat_presentation_adapters::tryMapProtocol(conv.id.protocol, owner))
            name = "[" + std::string(protocol_short_label(owner)) + "] " + name;
        else if (conv.id.kind == ::ui::chat::ConversationKind::Team)
            name = "[" + std::string(::ui::i18n::tr("Team")) + "] " + name;
        if (conv.unread > 0)
        {
            char unread_buf[16];
            snprintf(unread_buf, sizeof(unread_buf), " (%d)", conv.unread);
            name += unread_buf;
        }
        lv_label_set_text(label, name.c_str());
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_text_color(label, ::ui::theme::text(), 0);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);

        list_items_.push_back(item);
        item_count++;
    }

    if (show_broadcast && item_count == 0)
    {
        ListItem new_item{};
        new_item.is_back = false;
        new_item.conv = broadcast_conv_;
        new_item.btn = lv_btn_create(menu_panel_);
        lv_obj_set_width(new_item.btn, LV_PCT(100));
        lv_obj_set_height(new_item.btn, kMenuButtonHeight);
        lv_obj_set_style_bg_color(new_item.btn, ::ui::theme::accent(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(new_item.btn, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(new_item.btn, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(new_item.btn, 10, LV_PART_MAIN);
        lv_obj_set_style_pad_left(new_item.btn, 12, LV_PART_MAIN);
        lv_obj_set_style_pad_right(new_item.btn, 12, LV_PART_MAIN);
        lv_obj_clear_flag(new_item.btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(new_item.btn, menu_event_cb, LV_EVENT_CLICKED, this);
        new_item.label = lv_label_create(new_item.btn);
        ::ui::i18n::set_label_text(new_item.label, "New");
        lv_obj_align(new_item.label, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_text_color(new_item.label, ::ui::theme::white(), 0);
        lv_obj_set_style_text_font(new_item.label, &lv_font_montserrat_18, 0);
        list_items_.push_back(new_item);
    }

    ListItem back_item{};
    back_item.is_back = true;
    back_item.btn = lv_btn_create(menu_panel_);
    lv_obj_set_width(back_item.btn, LV_PCT(100));
    lv_obj_set_height(back_item.btn, kMenuButtonHeight);
    lv_obj_set_style_bg_color(back_item.btn, ::ui::theme::surface_alt(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(back_item.btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(back_item.btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_item.btn, ::ui::theme::border(), LV_PART_MAIN);
    lv_obj_set_style_radius(back_item.btn, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_left(back_item.btn, 12, LV_PART_MAIN);
    lv_obj_set_style_pad_right(back_item.btn, 12, LV_PART_MAIN);
    lv_obj_clear_flag(back_item.btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(back_item.btn, menu_event_cb, LV_EVENT_CLICKED, this);
    back_item.label = lv_label_create(back_item.btn);
    ::ui::i18n::set_label_text(back_item.label, "Back");
    lv_obj_align(back_item.label, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_text_color(back_item.label, ::ui::theme::text(), 0);
    lv_obj_set_style_text_font(back_item.label, &lv_font_montserrat_18, 0);
    list_items_.push_back(back_item);
    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatInbox);
    if (!plan.native() && !plan.reverse()) lv_obj_move_to_index(back_item.btn, 0);
}

void ChatMessageListScreen::schedule_action_async(ActionIntent intent, const ListId& conv)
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

void ChatMessageListScreen::menu_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }
    auto* screen = static_cast<ChatMessageListScreen*>(lv_event_get_user_data(e));
    if (!screen)
    {
        return;
    }
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
    if (screen->view_mode_ == ViewMode::Menu)
    {
        if (target == screen->direct_btn_)
        {
            if (screen->has_direct_)
            {
                screen->showList(ViewMode::ListDirect);
            }
            return;
        }
        if (target == screen->broadcast_btn_)
        {
            if (screen->has_broadcast_)
            {
                screen->showList(ViewMode::ListBroadcast);
            }
            return;
        }
        if (target == screen->back_btn_)
        {
            screen->schedule_action_async(ActionIntent::Back, {});
        }
        return;
    }

    for (const auto& item : screen->list_items_)
    {
        if (item.btn != target)
        {
            continue;
        }
        if (item.is_back)
        {
            screen->showMenu();
            return;
        }
        screen->schedule_action_async(ActionIntent::SelectConversation, item.conv);
        return;
    }
}

void ChatMessageListScreen::release_async_guard(LifetimeGuard* guard)
{
    ::ui::support::release_chat_guard(guard);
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
    release_async_guard(guard);
    delete payload;
}

void ChatMessageListScreen::handle_back(void* user_data)
{
    auto* screen = static_cast<ChatMessageListScreen*>(user_data);
    if (!screen)
    {
        return;
    }
    screen->schedule_action_async(ActionIntent::Back, {});
}

} // namespace chat::ui

#endif
