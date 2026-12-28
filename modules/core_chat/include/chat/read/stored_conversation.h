#pragma once

#include "chat/domain/chat_types.h"
#include <cstddef>
#include <cstdint>

namespace chat::read
{
// Stored history only. This view carries no preview, transport credential
// or permission to reply. The tail identifies a window relative to newest.
struct StoredConversation
{
    ConversationId id{};
    uint32_t last_timestamp = 0;
    uint32_t unread = 0;
    size_t message_count = 0;
    uint64_t latest_sequence = 0;
};

// Select one timestamp rank without materializing the complete catalog.
// At most 32 passes over in-memory timestamps, regardless of the requested
// index. Equal timestamps retain the store's iteration order. The caller
// holds a stable view of the rows for the duration of the query.
template <class Rows, class Timestamp, class Project>
bool selectStoredConversation(const Rows& rows, size_t index, StoredConversation& out,
                              size_t& total, Timestamp timestamp, Project project)
{
    out = {};
    total = 0;
    uint32_t low = UINT32_MAX, high = 0;
    uint32_t stamp = 0;
    for (const auto& row : rows)
    {
        if (!timestamp(row, stamp)) continue;
        ++total;
        if (stamp < low) low = stamp;
        if (stamp > high) high = stamp;
    }
    if (index >= total) return true;
    size_t newer = 0;
    while (low < high)
    {
        const uint32_t mid = low + (high - low) / 2;
        size_t above = 0;
        for (const auto& row : rows)
        {
            if (timestamp(row, stamp) && stamp > mid && ++above > index) break;
        }
        if (above > index) low = mid + 1;
        else
        {
            high = mid;
            newer = above;
        }
    }
    size_t skip = index - newer;
    for (const auto& row : rows)
    {
        if (!timestamp(row, stamp) || stamp != low) continue;
        if (skip)
        {
            --skip;
            continue;
        }
        project(row, out);
        out.last_timestamp = stamp;
        return true;
    }
    return false;
}
} // namespace chat::read
