#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace communication::business
{

constexpr size_t kReticulumDestinationHashSize = 16;

enum class ConversationKind : uint8_t
{
    None = 0,
    DirectPeer,
    Channel,
    Team,
    Broadcast,
    System,
};

enum class ChatProtocolKind : uint8_t
{
    None = 0,
    Meshtastic,
    MeshCore,
    RNode,
    LXMF,
    // Product-facing alias for the legacy LXMF presentation value.
    Reticulum = LXMF,
    TrailMate,
    Mixed,
    Aprs,
};

// APRS owns both ends of the thread. Callsigns and group names are zero
// padded, with no terminator required when every byte is used.
struct AprsIdentity
{
    struct Station
    {
        char callsign[6];
        uint8_t ssid;
    };
    Station local;
    union
    {
        Station peer;      // DirectPeer
        char addressee[9]; // Channel
    };
};
static_assert(sizeof(AprsIdentity) == kReticulumDestinationHashSize);

struct ConversationId
{
    ConversationKind kind = ConversationKind::None;
    ChatProtocolKind protocol = ChatProtocolKind::None;

    // DirectPeer: primary = node id, secondary = channel id / slot.
    // Reticulum DirectPeer: primary remains a compatibility projection; when
    // present, reticulum_destination_hash is the stable conversation key.
    // Channel: primary = channel id / slot, secondary = 0.
    // Team: all eight original TeamId bytes, split across primary and secondary.
    // Other registered providers own their stable scoped key. No numeric
    // part alone implies a broadcast, a physical link or a reply permission.
    // Broadcast: primary = channel id / slot, secondary = 0.
    // System: primary = system row id, secondary = 0.
    uint32_t primary = 0;
    uint32_t secondary = 0;
    bool has_reticulum_destination_hash = false;
    // The protocol selects the active member. APRS never uses mesh IDs or
    // channel numbers, and adds no per-row storage on embedded targets.
    union
    {
        uint8_t reticulum_destination_hash[kReticulumDestinationHashSize] = {};
        AprsIdentity aprs;
    };

    bool isValid() const
    {
        if (protocol == ChatProtocolKind::Aprs)
        {
            if (primary || secondary || has_reticulum_destination_hash || aprs.local.ssid > 15) return false;
            // Receive-only stations can subscribe to groups before choosing a callsign.
            if (kind == ConversationKind::Channel) return aprs.addressee[0] != 0;
            return kind == ConversationKind::DirectPeer && aprs.local.callsign[0] && aprs.peer.callsign[0] && aprs.peer.ssid <= 15;
        }
        return kind != ConversationKind::None && protocol != ChatProtocolKind::None;
    }

    bool hasReticulumDestinationHash() const
    {
        return protocol == ChatProtocolKind::Reticulum &&
               has_reticulum_destination_hash;
    }

    bool operator==(const ConversationId& other) const
    {
        if (kind != other.kind ||
            protocol != other.protocol ||
            secondary != other.secondary ||
            has_reticulum_destination_hash !=
                other.has_reticulum_destination_hash)
        {
            return false;
        }
        if (protocol == ChatProtocolKind::Aprs)
        {
            if (memcmp(&aprs.local, &other.aprs.local, sizeof(aprs.local)) != 0) return false;
            if (kind == ConversationKind::Channel)
                return memcmp(aprs.addressee, other.aprs.addressee, sizeof(aprs.addressee)) == 0;
            return memcmp(&aprs.peer, &other.aprs.peer, sizeof(aprs.peer)) == 0;
        }
        if (hasReticulumDestinationHash() &&
            other.hasReticulumDestinationHash())
        {
            return memcmp(reticulum_destination_hash,
                          other.reticulum_destination_hash,
                          kReticulumDestinationHashSize) == 0;
        }
        return primary == other.primary;
    }

    bool operator!=(const ConversationId& other) const
    {
        return !(*this == other);
    }
};

} // namespace communication::business
