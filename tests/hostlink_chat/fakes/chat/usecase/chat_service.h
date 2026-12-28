#pragma once
#include "chat/domain/chat_types.h"
#include "chat/ports/i_mesh_adapter.h"
#include <functional>
namespace fake_app
{
struct ChatService
{
    bool ready = true;
    bool broadcast_only = false;
    unsigned sends = 0;
    std::function<void()> before_send;
    chat::ChatMessage message;
    bool isDataReady() const { return ready; }
    bool isReady() const { return ready; }
    chat::MeshCapabilities getCapabilities() const
    {
        chat::MeshCapabilities caps;
        caps.supports_unicast_text = !broadcast_only;
        caps.supports_reticulum_destination_text = !broadcast_only;
        caps.broadcast_text_channels = broadcast_only ? 1 : 0;
        return caps;
    }
    bool canSendToConversation(const chat::ConversationId&) const { return ready; }
    chat::MeshSendResult sendTextWithIdDetailed(chat::ChannelId channel, const std::string& text,
                                                chat::MessageId forced_id, chat::NodeId peer)
    {
        ++sends;
        message.channel = channel;
        message.peer = peer;
        message.text = text;
        return chat::MeshSendResult::success(forced_id ? forced_id : 123);
    }
    chat::MeshSendResult sendTextToConversationDetailed(const chat::ConversationId& target, const std::string& text)
    {
        if (before_send) before_send();
        ++sends;
        message.protocol = target.protocol;
        message.channel = target.channel;
        message.peer = target.peer;
        message.reticulum_identity = target.reticulum_identity;
        message.msg_id = 123;
        message.text = text;
        message.status = chat::MessageStatus::Queued;
        return chat::MeshSendResult::success(123);
    }
    const chat::ChatMessage* getMessageForProtocol(chat::MessageId id, chat::MeshProtocol protocol)
    {
        return id == message.msg_id && protocol == message.protocol ? &message : nullptr;
    }
};
inline ChatService service;
} // namespace fake_app
