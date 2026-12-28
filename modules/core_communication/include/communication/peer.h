#pragma once

#include "identity.h"

#include <array>

namespace communication::business
{
// An adapter provides a lossless, scoped key. It includes the network or
// membership scope when the native address is only meaningful inside it.
// The bytes never contain labels, timestamps, routes or trust decisions.
struct PeerKey
{
    ChatProtocolKind protocol = ChatProtocolKind::None;
    uint8_t size = 0;
    std::array<uint8_t, 32> bytes{};

    bool isValid() const
    {
        return protocol != ChatProtocolKind::None && protocol != ChatProtocolKind::Mixed &&
               size > 0 && size <= bytes.size();
    }

    static PeerKey fromBytes(ChatProtocolKind owner, const uint8_t* address, size_t length)
    {
        PeerKey key;
        if (!address || !length || length > key.bytes.size()) return key;
        key.protocol = owner;
        key.size = static_cast<uint8_t>(length);
        if (!key.isValid()) return {};
        memcpy(key.bytes.data(), address, length);
        return key;
    }

    bool operator==(const PeerKey& other) const
    {
        return isValid() && protocol == other.protocol && size == other.size &&
               memcmp(bytes.data(), other.bytes.data(), size) == 0;
    }

    bool operator!=(const PeerKey& other) const { return !(*this == other); }
};

// Evidence describes the native scheme. Storing a contact, knowing a route
// and being able to send a message do not imply verification.
enum class PeerTrust : uint8_t
{
    Unknown,
    KeyKnown,
    VerifiedKey,
    LocalTrust
};

enum class PeerAddressing : uint8_t
{
    Unavailable,
    Ambiguous,
    Direct,
    Shared
};

struct PeerRelationship
{
    bool saved = false;
    bool ignored = false;
    PeerTrust trust = PeerTrust::Unknown;
};

struct PeerCapabilities
{
    bool details = false;
    bool save = false;
    bool rename = false;
    bool remove = false;
    bool ignore = false;
    bool verify = false;
    bool message = false;
};

// A transient read projection. A valid key may still be provisional or have
// no current address. heard_at is a source epoch in seconds, zero if absent.
struct Peer
{
    PeerKey key{};
    PeerRelationship relationship{};
    PeerCapabilities capabilities{};
    PeerAddressing addressing = PeerAddressing::Unavailable;
    uint32_t heard_at = 0;
    bool stable = false;

    bool canMessage(PeerAddressing scope) const
    {
        return key.isValid() && capabilities.message && addressing == scope &&
               (scope == PeerAddressing::Direct || scope == PeerAddressing::Shared);
    }
};

// Re-read at dispatch. A refresh may reorder the view, replace a provisional
// identity, drop a membership or change permissions. Never follow a list slot.
template <typename Resolve>
bool resolveSelected(const PeerKey& selected, Resolve read, Peer& fresh)
{
    fresh = {};
    if (!selected.isValid() || !read(selected, fresh) || fresh.key != selected)
    {
        fresh = {};
        return false;
    }
    return true;
}

static_assert(sizeof(PeerKey) <= 36 && sizeof(Peer) <= 56);
} // namespace communication::business
