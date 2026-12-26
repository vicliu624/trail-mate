#pragma once

// Test-only snapshot of the previous full-record projection for differential
// behavior and allocation checks. No production target includes this fixture.
#include "radio_aprs/aprs_service.h"
#include <algorithm>
#include <vector>

namespace baseline
{
using namespace ::aprs;
inline bool sameAddress(const communication::Address& a, const communication::Address& b)
{
    if (a.protocol != b.protocol || a.value.index() != b.value.index()) return false;
    if (const auto* x = std::get_if<communication::AprsStationId>(&a.value))
    {
        const auto& y = std::get<communication::AprsStationId>(b.value);
        return x->ssid == y.ssid && x->callsign.size == y.callsign.size && x->callsign.size <= 6 &&
               std::equal(x->callsign.bytes.begin(), x->callsign.bytes.begin() + x->callsign.size, y.callsign.bytes.begin());
    }
    if (const auto* x = std::get_if<communication::AprsGroupAddress>(&a.value))
    {
        const auto& y = std::get<communication::AprsGroupAddress>(b.value);
        return x->addressee.size == y.addressee.size && x->addressee.size <= 9 &&
               std::equal(x->addressee.bytes.begin(), x->addressee.bytes.begin() + x->addressee.size, y.addressee.bytes.begin());
    }
    return false;
}
inline std::vector<ConversationView> projectConversations(const std::vector<MessageView>& messages)
{
    std::vector<ConversationView> rows;
    rows.reserve(messages.size());
    for (const auto& message : messages)
    {
        auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                               { return sameAddress(row.key.local, message.conversation.local) && sameAddress(row.key.peer, message.conversation.peer); });
        if (it == rows.end())
        {
            ConversationView row;
            row.key = message.conversation;
            if (const auto* peer = std::get_if<communication::AprsStationId>(&row.key.peer.value))
            {
                row.title.size = peer->callsign.size;
                std::copy_n(peer->callsign.bytes.data(), peer->callsign.size, row.title.bytes.data());
                if (peer->ssid)
                {
                    row.title.bytes[row.title.size++] = '-';
                    if (peer->ssid >= 10) row.title.bytes[row.title.size++] = '1';
                    row.title.bytes[row.title.size++] = static_cast<char>('0' + peer->ssid % 10);
                }
            }
            else if (const auto* group = std::get_if<communication::AprsGroupAddress>(&row.key.peer.value))
            {
                row.title.size = group->addressee.size;
                std::copy_n(group->addressee.bytes.data(), group->addressee.size, row.title.bytes.data());
            }
            rows.push_back(row);
            it = rows.end() - 1;
        }
        if (!it->latest.local_id || message.local_id > it->latest.local_id) it->latest = message;
        if (message.unread && it->unread < UINT16_MAX) ++it->unread;
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b)
              { return a.latest.local_id > b.latest.local_id; });
    return rows;
}
} // namespace baseline
