#pragma once

#include "chat/domain/chat_types.h"
#include <algorithm>

namespace chat::read
{
// The unread count describes a suffix of incoming rows, not a suffix of
// all messages. Replaying an older read can never increase this count.
template <class Entries>
bool unreadAfter(const Entries& entries, int unread, uint64_t sequence, int& remaining)
{
    if (!sequence) return false;
    bool found = false;
    int later = 0;
    for (const auto& row : entries)
    {
        if (row.store_sequence == sequence)
        {
            if (found || row.status != MessageStatus::Incoming) return false;
            found = true;
        }
        else if (found && row.status == MessageStatus::Incoming) ++later;
    }
    if (found) remaining = std::min(unread, later);
    return found;
}
} // namespace chat::read
