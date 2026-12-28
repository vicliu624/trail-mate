#pragma once

#include "message.h"
#include <cstddef>

namespace communication::business::voice
{
inline constexpr std::size_t kMaxMessages = 8U;

/** Local-only presentation state of one VMP voice attachment. */
enum class DeliveryState : uint8_t
{
    Received = 0U,
    Sending = 1U,
    Sent = 2U,
    Failed = 3U,
};

/** @brief A local-only summary of one VMP object for chat projection. */
struct MessageSummary
{
    uint64_t local_id = 0U;
    uint32_t sender_id = 0U;
    uint32_t target_id = 0U;
    uint32_t received_at_seconds = 0U;
    uint16_t duration_ms = 0U;
    bool private_message = false;
    bool source_unverified = false;
    bool outgoing = false;
    DeliveryState delivery = DeliveryState::Received;
    /** Stable local conversation binding; never VMP media bytes. */
    uint8_t presentation_protocol = 0U;
    uint8_t presentation_channel = 0U;
    bool read = true;
};

static_assert(sizeof(MessageSummary) <= 32U);

inline bool valid(const VoiceTarget& scope)
{
    return scope.target_id && scope.presentation_protocol && scope.presentation_channel <= 7U;
}

inline MessageRef reference(const MessageSummary& item)
{
    MessageRef ref;
    ref.kind = MessageKind::Voice;
    ref.origin = item.outgoing ? MessageOrigin::LocalStored : MessageOrigin::RemoteStored;
    ref.protocol = item.presentation_protocol;
    ref.local_id = item.local_id;
    return ref;
}

// A stored clip belongs to one carrier, channel and audience. The zero
// conversation peer is a display convention, never a transmission target.
inline VoiceTarget scopeOf(uint8_t protocol, uint8_t channel, uint32_t sender, uint32_t recipient, bool direct, bool outgoing)
{
    const auto peer = outgoing ? recipient : sender;
    if (direct && (!peer || peer == UINT32_MAX)) return {};
    return {direct ? peer : UINT32_MAX, protocol, channel};
}

inline VoiceTarget scopeOf(const MessageSummary& message)
{
    if (!message.local_id) return {};
    return scopeOf(message.presentation_protocol, message.presentation_channel, message.sender_id,
                   message.target_id, message.private_message, message.outgoing);
}

inline bool sameScope(const VoiceTarget& expected, const VoiceTarget& actual)
{
    return valid(expected) && expected.target_id == actual.target_id &&
           expected.presentation_protocol == actual.presentation_protocol &&
           expected.presentation_channel == actual.presentation_channel;
}

inline bool conversationPeer(const MessageSummary& summary, uint32_t& peer)
{
    const auto scope = scopeOf(summary);
    if (!valid(scope)) return false;
    peer = scope.target_id == UINT32_MAX ? 0 : scope.target_id;
    return true;
}

inline bool matchesConversation(const MessageSummary& summary, const VoiceTarget& target)
{
    return sameScope(target, scopeOf(summary));
}

inline bool matchesConversation(const MessageSummary& summary, uint8_t protocol, uint8_t channel, uint32_t peer, bool broadcast)
{
    return broadcast == (peer == 0) && peer != UINT32_MAX &&
           matchesConversation(summary, {broadcast ? UINT32_MAX : peer, protocol, channel});
}

inline bool unread(const MessageSummary& item)
{
    return !item.outgoing && !item.read && valid(scopeOf(item));
}

// Compare the exact batch used for rendering. Polling the inbox again while
// rendering could acknowledge an arrival that never reached the screen.
inline uint64_t projectionSignature(const MessageSummary* messages, std::size_t count, const VoiceTarget& target)
{
    if (!messages || count > kMaxMessages || !valid(target)) return 0;
    uint64_t signature = 0;
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& item = messages[index];
        if (!matchesConversation(item, target)) continue;
        const uint64_t state = (static_cast<uint64_t>(item.delivery) << 56U) |
                               (static_cast<uint64_t>(item.outgoing) << 55U) | item.duration_ms;
        signature ^= item.local_id + state + 0x9E3779B97F4A7C15ULL + (signature << 6U) + (signature >> 2U);
    }
    return signature;
}

// Capture only incoming clips still on the rendered page. A queued read
// cannot mark an unseen arrival or an attachment from another thread.
struct VisibleClips
{
    uint64_t ids[kMaxMessages]{};
    std::size_t count = 0;

    bool contains(uint64_t id) const
    {
        if (!id || count > kMaxMessages) return false;
        for (std::size_t i = 0; i < count; ++i)
            if (ids[i] == id) return true;
        return false;
    }

    void add(const MessageRef& ref, const VoiceTarget& target)
    {
        if (count < kMaxMessages && ref.kind == MessageKind::Voice && ref.origin == MessageOrigin::RemoteStored &&
            ref.protocol == target.presentation_protocol && ref.local_id && !contains(ref.local_id))
            ids[count++] = ref.local_id;
    }
};

/**
 * Merge a newest-first snapshot once into fresh text rows. The caller owns
 * identity construction, localization and final ordering. No media is copied.
 */
template <class Rows, class MakeId, class Preview>
std::size_t mergeConversations(uint8_t active_protocol, const MessageSummary* messages,
                               std::size_t count, Rows& rows, MakeId make_id, Preview preview)
{
    if (!messages || !active_protocol || count > kMaxMessages)
    {
        return 0U;
    }
    const auto before = rows.size();
    // Visit the latest insertion last so it wins a tie at second precision.
    while (count != 0U)
    {
        const auto& summary = messages[--count];
        uint32_t peer = 0U;
        if (summary.presentation_protocol != active_protocol || !conversationPeer(summary, peer))
        {
            continue;
        }
        const auto id = make_id(summary.presentation_channel, peer);
        std::size_t index = 0U;
        while (index < rows.size() && !(rows[index].id == id))
        {
            ++index;
        }
        if (index == rows.size())
        {
            rows.emplace_back();
            rows[index].id = id;
        }
        auto& row = rows[index];
        if (unread(summary))
        {
            ++row.unread;
        }
        if (summary.received_at_seconds >= row.last_timestamp)
        {
            row.last_timestamp = summary.received_at_seconds;
            row.preview = preview(summary);
        }
    }
    return rows.size() - before;
}
} // namespace communication::business::voice
