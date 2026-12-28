#include "chat/read/chat_read_state_ledger.h"

namespace chat::read
{

ChatReadStateLedger::ChatReadStateLedger(ChatModel& model, IChatStore& store)
    : model_(model), store_(store)
{
}

bool ChatReadStateLedger::markReadThrough(const ConversationId& conversation, uint64_t sequence, bool model_enabled)
{
    int remaining = 0;
    if (!sequence || !store_.markReadThrough(conversation, sequence, remaining)) return false;
    if (model_enabled) model_.reconcileUnread(conversation, remaining);
    return true;
}

int ChatReadStateLedger::unread(const ConversationId& conversation) const
{
    return store_.getUnread(conversation);
}

} // namespace chat::read
