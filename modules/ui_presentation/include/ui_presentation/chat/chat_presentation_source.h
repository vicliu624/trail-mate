#pragma once

#include "ui_presentation/chat/chat_identity.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"

#include <stdint.h>

namespace ui::chat
{

struct ChatWorkspaceRequest
{
    ConversationId selected;
    uint16_t conversation_offset = 0;
    uint16_t message_offset = 0;
    ChatProtocolKind conversation_protocol = ChatProtocolKind::None;
};

// Rows are borrowed only for the duration of accept(). A failed query
// invalidates the candidate list, so the previous published list stays live.
class IConversationVisitor
{
  public:
    virtual bool accept(const ConversationRow& row) = 0;

  protected:
    ~IConversationVisitor() = default;
};

class IChatPresentationSource
{
  public:
    virtual ~IChatPresentationSource() = default;

    virtual bool buildChatWorkspaceSnapshot(
        const ChatWorkspaceRequest& request,
        ChatWorkspaceSnapshot& out) const = 0;

    // Paged stores can use this implementation. Stores that already merge
    // the complete inbox may stream it once instead of reopening each page.
    virtual bool visitConversations(ChatProtocolKind protocol, ChatWorkspaceSnapshot& scratch,
                                    IConversationVisitor& visitor) const
    {
        ChatWorkspaceRequest request;
        request.conversation_protocol = protocol;
        constexpr auto capacity = sizeof(scratch.conversations) / sizeof(scratch.conversations[0]);
        for (;;)
        {
            if (!buildChatWorkspaceSnapshot(request, scratch) || !scratch.header.valid ||
                scratch.conversation_count > capacity) return false;
            for (size_t i = 0; i < scratch.conversation_count; ++i)
                if (!visitor.accept(scratch.conversations[i])) return false;
            if (scratch.conversation_count < capacity) return true;
            if (request.conversation_offset > UINT16_MAX - capacity) return false;
            request.conversation_offset += capacity;
        }
    }
};

} // namespace ui::chat
