#pragma once

#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#include "ui_presentation/chat/chat_action_sink.h"

namespace ui::presentation_sources
{

class RuntimeChatActionSink final : public ui::chat::IChatActionSink
{
  public:
    using TextAdmission = ui::UiActionFailure (*)(const ::chat::ConversationId&);
    explicit RuntimeChatActionSink(::chat::ChatService& chat_service, ::chat::contacts::ContactService* contacts = nullptr,
                                   TextAdmission admission = nullptr);

    bool bindRecipient(const ui::chat::ConversationId& target, const ::chat::contacts::PeerKey& key) override;
    bool stillAddresses(const ui::chat::ConversationId& target) const;

    ui::UiActionResult selectConversation(ui::chat::ConversationId id) override;
    ui::UiActionResult sendMessage(const ui::chat::SendMessageView& message) override;
    ui::UiActionResult markReadThrough(ui::chat::ConversationId id, const ui::chat::MessageRef& last,
                                       uint64_t& ticket) override;

  private:
    ::chat::ChatService& chat_service_;
    ::chat::contacts::ContactService* contacts_ = nullptr;
    TextAdmission admission_ = nullptr;
    ::chat::contacts::PeerBrowseEntry selected_{};
    ui::chat::ConversationId bound_{};
};

} // namespace ui::presentation_sources
