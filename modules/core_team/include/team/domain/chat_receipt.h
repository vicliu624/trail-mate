#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace team
{
// The wire ID is allocated by the sender. It may repeat after a restart
// or a key rotation. Reception time is never a substitute for sender time.
struct TeamChatSource
{
    uint32_t round = 0;
    uint32_t wire_id = 0;
    bool sender_time = false;

    bool matches(const TeamChatSource& other, uint32_t ts, uint32_t other_ts) const
    {
        return wire_id && wire_id == other.wire_id && round == other.round &&
               sender_time == other.sender_time && (!sender_time || ts == other_ts);
    }
};

constexpr std::size_t kTeamChatReplayWindow = 8;

struct TeamChatWrite
{
    bool saved = false;
    bool inserted = false;
    uint32_t received = 0;
};

inline void accountTeamChat(uint32_t latest, uint32_t& received, uint32_t& unread)
{
    if (latest <= received) return;
    const uint32_t delta = latest - received;
    constexpr auto maximum = std::numeric_limits<uint32_t>::max();
    unread = delta > maximum - unread ? maximum : unread + delta;
    received = latest;
}
} // namespace team
