#pragma once

#include "ui_presentation/chat/conversation_provider.h"

#include <stdint.h>

namespace ui::chat
{

class ChatWorkspaceModel
{
  public:
    ChatWorkspaceModel(IChatPresentationSource& source, IChatActionSink& sink);
    explicit ChatWorkspaceModel(ConversationBindings providers);
    ConversationBindings providers() const { return providers_; }
    const ConversationProvider* provider(ConversationId id) const { return providers_.find(id.protocol); }
    ConversationActions actions(ConversationId id) const;
    bool isCurrent(const ConversationId& id) const;
    uint16_t refreshPeriod() const;
    bool supports(const ConversationId& id, ConversationCommand command) const;
    UiActionResult invoke(const ConversationId& id, ConversationCommand command);
    const char* retry(const MessageRef& ref);
    const char* shareMarker(uint8_t icon);
    uint64_t pendingSubmission() const { return pending_.request; }
    bool finishSubmission(ChatProtocolKind owner, const SubmissionResult& result);
    void cancelPending() { pending_ = {}; }

    bool buildSnapshot(ChatWorkspaceSnapshot& out) const;
    // List queries must not change the selected thread or its history cursor.
    bool buildConversationPage(ChatProtocolKind protocol, uint16_t offset,
                               ChatWorkspaceSnapshot& out) const;
    template <class Visit>
    bool visitConversations(ChatProtocolKind protocol, ChatWorkspaceSnapshot& scratch, Visit visit) const
    {
        const auto* binding = providers_.find(protocol);
        if (!binding) return false;
        struct ScopedVisitor final : IConversationVisitor
        {
            ChatProtocolKind owner;
            Visit& emit;
            ScopedVisitor(ChatProtocolKind source, Visit& fn) : owner(source), emit(fn) {}
            bool accept(const ConversationRow& row) override
            {
                return row.id.isValid() && row.id.protocol == owner && emit(row);
            }
        } visitor(protocol, visit);
        return binding->source->visitConversations(protocol, scratch, visitor);
    }
    ChatWorkspaceSnapshot snapshot() const;

    ui::UiActionResult open(const ConversationRequest& request);
    ui::UiActionResult selectConversation(ConversationId id);
    ui::UiActionResult sendMessage(const char* text);
    ui::UiActionResult markVisibleRead(const ChatWorkspaceSnapshot& page);
    bool pollReadResult(bool& committed);

    ConversationId selectedConversation() const;

    void setConversationOffset(uint16_t offset);
    void setMessageOffset(uint16_t offset);

    uint16_t conversationOffset() const;
    uint16_t messageOffset() const;

  private:
    ConversationMenu::Handler resolve(const ConversationId& id, ConversationCommand command) const;
    IChatPresentationSource* source_ = nullptr;
    IChatActionSink* sink_ = nullptr;
    ConversationBindings providers_{};
    Submission pending_{};
    uint64_t read_ticket_ = 0;

    ConversationId selected_{};
    uint16_t conversation_offset_ = 0;
    uint16_t message_offset_ = 0;
};

} // namespace ui::chat
