#pragma once

#include "chat_presentation_adapters/aprs_conversation_mapper.h"
#include "radio_aprs/aprs_service.h"
#include "ui_presentation/chat/conversation_provider.h"
#include <string>

namespace ui::aprs_runtime
{
using chat_presentation_adapters::aprs::chatId;
using chat_presentation_adapters::aprs::conversationKey;
::ui::chat::ConversationId activeIdentity(::ui::chat::ConversationId id);
std::string chatStationName(const communication::AprsStationId& station);

// One UI owner. The Linux runtime retains the messages and serializes all
// requests, including when an old thread is read after a local SSID change.
class ChatAdapter final : public ::ui::chat::IChatPresentationSource, public ::ui::chat::IChatActionSink, public ::ui::chat::IConversationUpdates
{
  public:
    bool buildChatWorkspaceSnapshot(const ::ui::chat::ChatWorkspaceRequest& request,
                                    ::ui::chat::ChatWorkspaceSnapshot& out) const override;
    std::size_t recentConversations(::ui::chat::ConversationRow* out, std::size_t capacity, std::size_t& total) const;
    bool bindRecipient(const ::ui::chat::ConversationId& id, const ::communication::business::PeerKey& key) override;
    ::ui::UiActionResult selectConversation(::ui::chat::ConversationId id) override;
    ::ui::UiActionResult sendMessage(const ::ui::chat::SendMessageView& message) override;
    ::ui::UiActionResult markReadThrough(::ui::chat::ConversationId id, const ::ui::chat::MessageRef& last, uint64_t& ticket) override;
    ::ui::UiActionResult submit(const ::ui::chat::SendMessageView& message, ::ui::chat::Submission& accepted) override;
    bool poll(uint64_t pending, ::ui::chat::SubmissionResult& result, uint64_t& revision) override;
    bool takeReadResult(uint64_t request, bool& committed) override;
};

ChatAdapter& chatAdapter();
} // namespace ui::aprs_runtime
