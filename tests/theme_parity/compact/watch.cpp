#include "parity.h"
#include "ui/screens/chat_watch/chat_compose_components_watch.h"
#include "ui/screens/chat_watch/chat_conversation_components_watch.h"
#include "ui/screens/chat_watch/chat_message_list_components_watch.h"
#include <cassert>
#include <cstring>

namespace chat::ui::support
{
chat::MeshProtocol active_mesh_protocol() { return chat::MeshProtocol::Meshtastic; }
} // namespace chat::ui::support
namespace ui::feedback
{
bool show_notice(const char*, uint32_t) { return false; }
} // namespace ui::feedback
namespace chat::infra
{
const char* meshProtocolShortName(MeshProtocol) { return "MT"; }
} // namespace chat::infra

static lv_obj_t* find(lv_obj_t* root, const char* caption)
{
    if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), caption) == 0)
        return lv_obj_get_parent(root);
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* obj = find(lv_obj_get_child(root, i), caption)) return obj;
    return nullptr;
}

static void press(lv_obj_t* root, const char* text)
{
    auto* button = find(root, text);
    assert(button);
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    lv_tick_inc(100);
    lv_timer_handler();
}

int main()
{
    using namespace chat::ui;
    parity::display(240, 240);
    {
        ChatMessageListScreen inbox(lv_screen_active());
        chat::ConversationMeta direct{};
        direct.id.peer = 42;
        direct.name = "Field";
        chat::ConversationMeta broadcast{};
        broadcast.id = chat::ConversationId(chat::ChannelId::PRIMARY);
        broadcast.name = "Primary";
        inbox.setConversations({direct, broadcast});
        parity::frame("WatchInbox", "categories");
        press(inbox.getObj(), "Direct");
        inbox.setConversations({direct, broadcast});
        assert(inbox.getItemCount() > 0);
        parity::frame("WatchInbox", "direct");
        press(inbox.getObj(), "Back");
        press(inbox.getObj(), "Broadcast");
        assert(inbox.getItemCount() > 0 && !find(inbox.getObj(), "Direct"));
        parity::frame("WatchInbox", "broadcast");
    }
    {
        ChatConversationScreen screen(lv_screen_active(), {});
        parity::frame("WatchConversation", "empty");
        ui::chat::MessageRow row{};
        row.ref.protocol_id = 7;
        ui::copyText(row.text, "Reached the river");
        ui::copyText(row.sender_label, "Robin");
        row.delivery = ui::chat::MessageDeliveryState::Received;
        screen.addMessage(row);
        row.outgoing = true;
        row.ref.protocol_id = 8;
        ui::copyText(row.text, "Bring the map");
        ui::copyText(row.sender_label, "Self");
        row.delivery = ui::chat::MessageDeliveryState::Queued;
        screen.addMessage(row);
        parity::frame("WatchConversation", "pending");
        assert(screen.updateMessageStatus(8, chat::MessageStatus::Failed));
        parity::frame("WatchConversation", "failed");
        assert(screen.updateMessageStatus(8, chat::MessageStatus::Delivered));
        parity::frame("WatchConversation", "delivered");
        screen.setReplyEnabled(false);
        parity::frame("WatchConversation", "reply-disabled");
    }
    for (const auto channel : {chat::ChannelId::PRIMARY, chat::ChannelId::TEAM})
    {
        ChatComposeScreen compose(lv_screen_active(), chat::ConversationId(channel));
        const auto* route = channel == chat::ChannelId::TEAM ? "TeamCompose" : "ChatCompose";
        parity::frame(route, "main");
        press(compose.getObj(), "Preset");
        parity::frame(route, "presets");
        press(compose.getObj(), "Back");
        press(compose.getObj(), "Morse");
        parity::frame(route, "morse");
        press(compose.getObj(), "Back");
    }
    lv_deinit();
}
