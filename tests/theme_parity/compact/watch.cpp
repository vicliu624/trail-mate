#include "chat_presentation_adapters/chat_conversation_mapper.h"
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
        assert(inbox.getSelectedConversation() == chat_presentation_adapters::toUiConversationId(direct.id));
        parity::frame("WatchInbox", "direct");
        press(inbox.getObj(), "Back");
        press(inbox.getObj(), "Broadcast");
        assert(inbox.getItemCount() > 0 && !find(inbox.getObj(), "Direct"));
        assert(inbox.getSelectedConversation() == chat_presentation_adapters::toUiConversationId(broadcast.id));
        parity::frame("WatchInbox", "broadcast");
    }
    {
        chat::ConversationId thread(chat::ChannelId::PRIMARY, 0, chat::MeshProtocol::Reticulum);
        uint8_t destination[chat::kReticulumPeerHashSize] = {42};
        thread.reticulum_identity = chat::makeReticulumDestinationIdentity(destination);
        ChatConversationScreen screen(lv_screen_active(), thread);
        parity::frame("WatchConversation", "empty");
        ui::chat::MessageRow row{};
        row.conversation = chat_presentation_adapters::toUiConversationId(thread);
        row.ref.protocol = static_cast<uint8_t>(thread.protocol);
        row.ref.origin = ui::chat::MessageOrigin::RemoteStored;
        row.ref.local_id = 70;
        row.ref.protocol_id = 7;
        ui::copyText(row.text, "Reached the river");
        ui::copyText(row.sender_label, "Robin");
        row.delivery = ui::chat::MessageDeliveryState::Received;
        const auto incoming = row;
        row.outgoing = true;
        row.receiver_acknowledgment = true;
        row.ref.origin = ui::chat::MessageOrigin::LocalStored;
        row.ref.local_id = 80;
        row.ref.protocol_id = 8;
        ui::copyText(row.text, "Bring the map");
        ui::copyText(row.sender_label, "Self");
        const auto render = [&](ui::chat::MessageDeliveryState state)
        {
            row.delivery = state;
            screen.clearMessages();
            screen.addMessage(incoming);
            screen.addMessage(row);
            assert(lv_obj_get_child_count(screen.getMsgList()) == 2);
            assert(bool(find(screen.getMsgList(), "Bring the map [Received]")) ==
                   (state == ui::chat::MessageDeliveryState::Delivered));
        };
        render(ui::chat::MessageDeliveryState::Queued);
        parity::frame("WatchConversation", "pending");
        render(ui::chat::MessageDeliveryState::Failed);
        parity::frame("WatchConversation", "failed");
        render(ui::chat::MessageDeliveryState::Delivered);
        parity::frame("WatchConversation", "delivered");
        screen.setReplyEnabled(false);
        assert(!screen.isReplyEnabled() && lv_obj_has_state(screen.getReplyBtn(), LV_STATE_DISABLED));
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
