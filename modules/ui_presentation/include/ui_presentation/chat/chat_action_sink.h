#pragma once

#include "../../../../core_communication/include/communication/conversation.h"

#include "ui_presentation/chat/chat_identity.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"
#include "ui_presentation/common/ui_action_result.h"

namespace ui::chat
{

// The operation that admits the draft returns its own ticket, atomically
// binding the result to the actual sender and recipient. Zero is synchronous.
struct Submission
{
    uint64_t request = 0;
    ConversationId conversation{};
};

class IChatActionSink
{
  public:
    virtual ~IChatActionSink() = default;

    // A captured contact must be positively resolved by the same owner that
    // accepts the conversation. History-only sources cannot silently rebind.
    virtual bool bindRecipient(const ConversationId&, const ::communication::business::PeerKey&) { return false; }
    virtual ui::UiActionResult selectConversation(ConversationId id) = 0;
    virtual ui::UiActionResult sendMessage(const SendMessageView& message) = 0;
    virtual ui::UiActionResult submit(const SendMessageView& message, Submission& accepted)
    {
        accepted = {};
        return sendMessage(message);
    }

    // Synchronous stores can commit in the same turn. A worker must bind
    // its write to the last row the user actually saw and return a ticket.
    virtual ui::UiActionResult markReadThrough(ConversationId, const MessageRef&, uint64_t& ticket)
    {
        ticket = 0;
        // A store that cannot commit a cutoff may never clear the thread.
        return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    }
};

} // namespace ui::chat
