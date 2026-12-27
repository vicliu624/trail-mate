#if defined(ARDUINO_T_WATCH_S3)

#include "ui/screens/chat_watch/chat_conversation_components_watch.h"
#include "ui/support/queued_chat_action.h"
#include "ui/theme/layout.h"

#include "ui/localization.h"
#include "ui/ui_theme.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"

#include <cctype>
#include <string>

namespace
{
constexpr lv_coord_t kActionBarHeight = 36;
constexpr lv_coord_t kActionButtonHeight = 26;
constexpr size_t kMaxPrefixedSenderLen = 20;

::ui::chat::MessageDeliveryState delivery_from_message_status(
    chat::MessageStatus status)
{
    switch (status)
    {
    case chat::MessageStatus::Incoming:
        return ::ui::chat::MessageDeliveryState::Received;
    case chat::MessageStatus::Queued:
        return ::ui::chat::MessageDeliveryState::Queued;
    case chat::MessageStatus::Sent:
        return ::ui::chat::MessageDeliveryState::Sent;
    case chat::MessageStatus::Failed:
        return ::ui::chat::MessageDeliveryState::Failed;
    case chat::MessageStatus::Delivered:
        return ::ui::chat::MessageDeliveryState::Delivered;
    }
    return ::ui::chat::MessageDeliveryState::Unknown;
}

bool message_ref_matches_id(const ::ui::chat::MessageRef& ref,
                            chat::MessageId msg_id,
                            bool has_protocol,
                            chat::MeshProtocol protocol)
{
    if (has_protocol && ref.protocol != 0 &&
        ref.protocol != static_cast<uint8_t>(protocol))
    {
        return false;
    }
    if (ref.protocol_id != 0)
    {
        return ref.protocol_id == msg_id;
    }
    return ref.local_id == static_cast<uint64_t>(msg_id);
}

std::string format_team_rich_payload_text(
    const ::ui::chat::TeamMessageRichPayload& payload)
{
    std::string out;
    if (!payload.badge.empty() &&
        payload.kind != ::ui::chat::TeamMessageRichPayloadKind::Text)
    {
        out += payload.badge.c_str();
        out += ": ";
    }
    if (!payload.summary.empty())
    {
        out += payload.summary.c_str();
    }
    else if (!payload.title.empty())
    {
        out += payload.title.c_str();
    }
    else
    {
        out += "Team";
    }
    return out;
}

const char* message_ingress_label(::ui::chat::MessageIngressTransport transport)
{
    switch (transport)
    {
    case ::ui::chat::MessageIngressTransport::LoRa:
        return "LoRa";
    case ::ui::chat::MessageIngressTransport::Mqtt:
        return "MQTT";
    case ::ui::chat::MessageIngressTransport::WiFi:
        return "Wi-Fi";
    case ::ui::chat::MessageIngressTransport::Unknown:
        break;
    }
    return nullptr;
}

bool sender_token_is_valid(const std::string& sender)
{
    if (sender.empty() || sender.size() > kMaxPrefixedSenderLen)
    {
        return false;
    }
    for (char c : sender)
    {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (!(std::isalnum(uc) || c == '_' || c == '-' || c == '.'))
        {
            return false;
        }
    }
    return true;
}

bool split_prefixed_sender_text(const std::string& text,
                                std::string* out_sender,
                                std::string* out_body)
{
    if (!out_sender || !out_body || text.empty())
    {
        return false;
    }

    const size_t sep = text.find(':');
    if (sep == std::string::npos || sep == 0 || sep > kMaxPrefixedSenderLen)
    {
        return false;
    }

    std::string sender = text.substr(0, sep);
    while (!sender.empty() && sender.back() == ' ')
    {
        sender.pop_back();
    }
    if (!sender_token_is_valid(sender))
    {
        return false;
    }

    size_t body_start = sep + 1;
    while (body_start < text.size() && text[body_start] == ' ')
    {
        ++body_start;
    }
    if (body_start >= text.size())
    {
        return false;
    }

    *out_sender = sender;
    *out_body = text.substr(body_start);
    return true;
}
} // namespace

namespace chat::ui
{

ChatConversationScreen::ChatConversationScreen(lv_obj_t* parent, chat::ConversationId conv)
    : conv_(conv)
{
    guard_ = new LifetimeGuard();
    guard_->alive = true;

    container_ = lv_obj_create(parent);
    lv_obj_add_event_cb(
        container_, [](lv_event_t* event)
        {
            auto* self = static_cast<ChatConversationScreen*>(lv_event_get_user_data(event));
            ::ui::support::detach_chat_guard(self->guard_);
            self->container_ = nullptr;
            self->msg_list_ = self->action_bar_ = self->reply_btn_ = self->back_btn_ = nullptr;
            self->messages_.clear(); },
        LV_EVENT_DELETE, this);
    lv_obj_set_size(container_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(container_, ::ui::theme::page_bg(), 0);
    lv_obj_set_style_bg_opa(container_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    msg_list_ = lv_obj_create(container_);
    lv_obj_set_size(msg_list_, LV_PCT(100), LV_PCT(100));
    lv_obj_align(msg_list_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_opa(msg_list_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(msg_list_, 0, 0);
    lv_obj_set_style_pad_left(msg_list_, 8, 0);
    lv_obj_set_style_pad_right(msg_list_, 8, 0);
    lv_obj_set_style_pad_top(msg_list_, 6, 0);
    lv_obj_set_style_pad_bottom(msg_list_, kActionBarHeight + 6, 0);
    lv_obj_set_flex_flow(msg_list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(msg_list_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(msg_list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(msg_list_, LV_SCROLLBAR_MODE_ACTIVE);

    action_bar_ = lv_obj_create(container_);
    lv_obj_set_size(action_bar_, LV_PCT(100), kActionBarHeight);
    lv_obj_align(action_bar_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(action_bar_, ::ui::theme::surface_alt(), 0);
    lv_obj_set_style_bg_opa(action_bar_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(action_bar_, 0, 0);
    lv_obj_set_style_pad_all(action_bar_, 4, 0);
    lv_obj_clear_flag(action_bar_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(action_bar_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(action_bar_, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    const auto plan = ::ui::skin::layout(::ui::skin::Route::ChatConversation);
    if (!plan.native())
    {
        // Watch keeps Reply and Back on one non-scrolling bar. Change its
        // edge without reversing message history or covering touch targets.
        lv_obj_set_style_pad_all(container_, 0, 0);
        lv_obj_set_style_pad_row(container_, plan.gap(), 0);
        lv_obj_set_flex_flow(container_, plan.reverse() ? LV_FLEX_FLOW_COLUMN_REVERSE : LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_grow(msg_list_, 1);
        lv_obj_set_style_pad_bottom(msg_list_, 6, 0);
    }

    reply_btn_ = lv_btn_create(action_bar_);
    lv_obj_set_size(reply_btn_, 100, kActionButtonHeight);
    lv_obj_set_style_bg_color(reply_btn_, ::ui::theme::accent(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(reply_btn_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(reply_btn_, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(reply_btn_, 8, LV_PART_MAIN);
    lv_obj_add_event_cb(reply_btn_, action_event_cb, LV_EVENT_CLICKED, this);
    lv_obj_t* reply_label = lv_label_create(reply_btn_);
    ::ui::i18n::set_label_text(reply_label, "Reply");
    lv_obj_center(reply_label);
    lv_obj_set_style_text_color(reply_label, ::ui::theme::white(), 0);

    back_btn_ = lv_btn_create(action_bar_);
    lv_obj_set_size(back_btn_, 100, kActionButtonHeight);
    lv_obj_set_style_bg_color(back_btn_, ::ui::theme::surface(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(back_btn_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(back_btn_, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_btn_, ::ui::theme::border(), LV_PART_MAIN);
    lv_obj_set_style_radius(back_btn_, 8, LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn_, back_event_cb, LV_EVENT_CLICKED, this);
    lv_obj_t* back_label = lv_label_create(back_btn_);
    ::ui::i18n::set_label_text(back_label, "Back");
    lv_obj_center(back_label);
    lv_obj_set_style_text_color(back_label, ::ui::theme::text(), 0);
}

ChatConversationScreen::~ChatConversationScreen()
{
    if (container_) lv_obj_del(container_);
    ::ui::support::detach_chat_guard(guard_);
}

void ChatConversationScreen::createMessageItem(const ::ui::chat::MessageRow& row)
{
    if (!msg_list_)
    {
        return;
    }

    if (messages_.size() >= MAX_DISPLAY_MESSAGES)
    {
        auto& front = messages_.front();
        if (front.container)
        {
            lv_obj_del(front.container);
        }
        messages_.erase(messages_.begin());
    }

    MessageItem item{};
    item.ref = row.ref;
    item.delivery = row.delivery;
    item.outgoing = row.outgoing;
    item.container = lv_obj_create(msg_list_);
    lv_obj_set_width(item.container, LV_PCT(100));
    lv_obj_set_style_bg_opa(item.container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(item.container, 0, 0);
    lv_obj_set_style_pad_top(item.container, 2, 0);
    lv_obj_set_style_pad_bottom(item.container, 2, 0);
    lv_obj_set_flex_flow(item.container, LV_FLEX_FLOW_ROW);
    bool is_self = row.outgoing;
    lv_obj_set_flex_align(item.container,
                          is_self ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);

    std::string display_text;
    std::string body_text =
        row.has_team_rich_payload
            ? format_team_rich_payload_text(row.team_rich_payload)
            : std::string(row.text.c_str());
    std::string sender_label = row.sender_label.c_str();
    if (!row.outgoing &&
        conv_.protocol == chat::MeshProtocol::MeshCore &&
        conv_.peer == 0 &&
        row.sender_node_id == 0)
    {
        std::string parsed_sender;
        std::string parsed_body;
        if (split_prefixed_sender_text(body_text, &parsed_sender, &parsed_body))
        {
            sender_label = parsed_sender;
            body_text = parsed_body;
        }
    }
    if (!row.outgoing && !sender_label.empty())
    {
        display_text = sender_label;
        display_text += ": ";
        display_text += body_text;
    }
    else
    {
        display_text = body_text;
    }
    const char* ingress_label =
        !row.outgoing ? message_ingress_label(row.ingress_transport) : nullptr;
    if (ingress_label && ingress_label[0] != '\0')
    {
        display_text += " [";
        display_text += ingress_label;
        display_text += "]";
    }
    if (row.local_storage_volatile) display_text += " [Volatile: lost on restart]";
    item.receiver_acknowledgment = row.outgoing && row.delivery == ::ui::chat::MessageDeliveryState::Delivered &&
                                   (row.ref.protocol == static_cast<uint8_t>(chat::MeshProtocol::Reticulum) ||
                                    row.ref.protocol == static_cast<uint8_t>(chat::MeshProtocol::RNode));
    if (item.receiver_acknowledgment) display_text += " [Received]";

    item.text_label = lv_label_create(item.container);
    lv_label_set_long_mode(item.text_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(item.text_label, LV_PCT(80));
    lv_label_set_text(item.text_label, display_text.c_str());
    lv_obj_set_style_text_color(item.text_label, ::ui::theme::text(), 0);
    lv_obj_set_style_bg_color(item.text_label,
                              is_self ? ::ui::theme::surface_alt()
                                      : (row.source_unverified
                                             ? lv_color_hex(0xF4E1DE)
                                             : ::ui::theme::surface()),
                              0);
    if (!is_self && row.source_unverified)
    {
        lv_obj_set_style_border_width(item.text_label, 1, 0);
        lv_obj_set_style_border_color(item.text_label, lv_color_hex(0xC47D70), 0);
    }
    lv_obj_set_style_bg_opa(item.text_label, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(item.text_label, 6, 0);
    lv_obj_set_style_radius(item.text_label, 6, 0);

    messages_.push_back(item);
}

void ChatConversationScreen::addMessage(const ::ui::chat::MessageRow& row)
{
    createMessageItem(row);
}

void ChatConversationScreen::clearMessages()
{
    if (msg_list_)
    {
        lv_obj_clean(msg_list_);
    }
    messages_.clear();
}

void ChatConversationScreen::scrollToBottom()
{
    if (messages_.empty())
    {
        return;
    }
    lv_obj_scroll_to_view(messages_.back().container, LV_ANIM_OFF);
}

bool ChatConversationScreen::updateMessageStatus(const chat::MessageId msg_id,
                                                 const chat::MessageStatus status,
                                                 bool has_protocol,
                                                 chat::MeshProtocol protocol)
{
    if (!guard_ || !guard_->alive || msg_id == 0)
    {
        return false;
    }

    for (auto& item : messages_)
    {
        if (!message_ref_matches_id(item.ref, msg_id, has_protocol, protocol))
        {
            continue;
        }
        item.delivery = delivery_from_message_status(status);
        const bool receiver_acknowledgment = item.outgoing &&
                                             item.delivery == ::ui::chat::MessageDeliveryState::Delivered &&
                                             (item.ref.protocol == static_cast<uint8_t>(chat::MeshProtocol::Reticulum) ||
                                              item.ref.protocol == static_cast<uint8_t>(chat::MeshProtocol::RNode));
        if (item.text_label && receiver_acknowledgment != item.receiver_acknowledgment)
        {
            constexpr char suffix[] = " [Received]";
            constexpr size_t suffix_len = sizeof(suffix) - 1;
            std::string text = lv_label_get_text(item.text_label);
            if (item.receiver_acknowledgment && text.size() >= suffix_len)
                text.resize(text.size() - suffix_len);
            if (receiver_acknowledgment) text += suffix;
            lv_label_set_text(item.text_label, text.c_str());
            item.receiver_acknowledgment = receiver_acknowledgment;
        }
        return true;
    }

    return false;
}

void ChatConversationScreen::setActionCallback(void (*cb)(ActionIntent intent, void*), void* user_data)
{
    action_cb_ = cb;
    action_cb_user_data_ = user_data;
}

void ChatConversationScreen::setMessageActionCallback(
    void (*cb)(MessageActionIntent intent,
               ::ui::chat::MessageRef ref,
               void*),
    void* user_data)
{
    (void)cb;
    (void)user_data;
}

void ChatConversationScreen::setHeaderText(const char* title, const char*)
{
    (void)title;
}

void ChatConversationScreen::updateBatteryFromBoard()
{
}

void ChatConversationScreen::setBackCallback(void (*cb)(void*), void* user_data)
{
    back_cb_ = cb;
    back_cb_user_data_ = user_data;
}

void ChatConversationScreen::setReplyEnabled(bool enabled)
{
    reply_enabled_ = enabled;
    if (!reply_btn_)
    {
        return;
    }
    if (enabled)
    {
        lv_obj_clear_state(reply_btn_, LV_STATE_DISABLED);
    }
    else
    {
        lv_obj_add_state(reply_btn_, LV_STATE_DISABLED);
    }
}

void ChatConversationScreen::setHistoryPaging(bool has_older,
                                              bool has_newer,
                                              uint16_t offset,
                                              uint16_t total_count)
{
    (void)has_older;
    (void)has_newer;
    (void)offset;
    (void)total_count;
}

void ChatConversationScreen::schedule_action_async(ActionIntent intent)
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
    ::ui::support::queue_chat_action(async_action_cb, payload);
}

void ChatConversationScreen::schedule_back_async()
{
    if (!guard_ || !guard_->alive || !back_cb_)
    {
        return;
    }
    auto* payload = new (std::nothrow) BackPayload();
    if (!payload) return;
    payload->guard = guard_;
    payload->back_cb = back_cb_;
    payload->user_data = back_cb_user_data_;
    ::ui::support::queue_chat_action(async_back_cb, payload);
}

void ChatConversationScreen::action_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }
    auto* screen = static_cast<ChatConversationScreen*>(lv_event_get_user_data(e));
    if (!screen)
    {
        return;
    }
    if (!screen->reply_enabled_)
    {
        return;
    }
    screen->schedule_action_async(ActionIntent::Reply);
}

void ChatConversationScreen::back_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }
    auto* screen = static_cast<ChatConversationScreen*>(lv_event_get_user_data(e));
    if (!screen)
    {
        return;
    }
    screen->schedule_back_async();
}

void ChatConversationScreen::release_async_guard(LifetimeGuard* guard)
{
    ::ui::support::release_chat_guard(guard);
}

void ChatConversationScreen::async_action_cb(void* user_data)
{
    auto* payload = static_cast<ActionPayload*>(user_data);
    if (!payload)
    {
        return;
    }
    LifetimeGuard* guard = payload->guard;
    if (guard && guard->alive && payload->action_cb)
    {
        payload->action_cb(payload->intent, payload->user_data);
    }
    release_async_guard(guard);
    delete payload;
}

void ChatConversationScreen::async_back_cb(void* user_data)
{
    auto* payload = static_cast<BackPayload*>(user_data);
    if (!payload)
    {
        return;
    }
    LifetimeGuard* guard = payload->guard;
    if (guard && guard->alive && payload->back_cb)
    {
        payload->back_cb(payload->user_data);
    }
    release_async_guard(guard);
    delete payload;
}

void ChatConversationScreen::handle_back(void* user_data)
{
    auto* screen = static_cast<ChatConversationScreen*>(user_data);
    if (!screen)
    {
        return;
    }
    screen->schedule_back_async();
}

} // namespace chat::ui

#endif
