#pragma once

#include "../../../../core_communication/include/communication/identity.h"
#include "chat/domain/chat_types.h"

namespace chat::infra
{
// Wire values are stable across releases. Slot numbers are private to the
// currently compiled router and must never be used as stored protocol IDs.
// Directory operations are independent. A protocol may offer both named
// groups and fixed channels. Runtime policies can further restrict them.
struct DirectoryCapabilities
{
    bool announced;
    bool import_address;
    bool groups;
    bool channels;
    bool team;
    bool discover;
};
inline constexpr DirectoryCapabilities kChannelDirectory{false, false, false, true, true, true};
inline constexpr DirectoryCapabilities kAnnouncedDirectory{true, true, true, false, false, false};

struct ProtocolTraits
{
    MeshProtocol protocol;
    ::communication::business::ChatProtocolKind owner;
    uint8_t channels;
    const char* name;
    const char* short_name;
    const char* slug;
    DirectoryCapabilities directory;
};

inline constexpr ProtocolTraits kProtocolTraits[] = {
    {MeshProtocol::Meshtastic, ::communication::business::ChatProtocolKind::Meshtastic, kPrimarySecondaryChannelMaxCount, "Meshtastic", "MT", "meshtastic", kChannelDirectory},
    {MeshProtocol::MeshCore, ::communication::business::ChatProtocolKind::MeshCore, kMeshCoreChannelMaxCount, "MeshCore", "MC", "meshcore", kChannelDirectory},
    {MeshProtocol::Reticulum, ::communication::business::ChatProtocolKind::Reticulum, kPrimarySecondaryChannelMaxCount, "Reticulum", "RT", "reticulum", kAnnouncedDirectory},
};
inline constexpr std::size_t kProtocolSlotCount = sizeof(kProtocolTraits) / sizeof(kProtocolTraits[0]);
static_assert(kProtocolSlotCount <= 8, "Service backend mask capacity");

constexpr MeshProtocol canonicalMeshProtocol(MeshProtocol protocol)
{
    return protocol == MeshProtocol::RNode ? MeshProtocol::Reticulum : protocol;
}

// A future driver may use a wire number already taken by another product
// feature. Its owner is always explicitly assigned at composition.
constexpr bool uniqueProtocolOwners()
{
    using Owner = ::communication::business::ChatProtocolKind;
    for (std::size_t i = 0; i < kProtocolSlotCount; ++i)
    {
        const auto& current = kProtocolTraits[i];
        if (!current.channels || current.owner == Owner::None || current.owner == Owner::Mixed ||
            current.owner == Owner::RNode || current.owner == Owner::TrailMate || current.owner == Owner::Aprs ||
            current.protocol != canonicalMeshProtocol(current.protocol)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (current.owner == kProtocolTraits[j].owner || current.protocol == kProtocolTraits[j].protocol) return false;
    }
    return true;
}
static_assert(uniqueProtocolOwners(), "Each radio protocol needs a distinct business identity");

constexpr std::size_t protocolSlot(MeshProtocol protocol)
{
    const auto canonical = canonicalMeshProtocol(protocol);
    for (std::size_t i = 0; i < kProtocolSlotCount; ++i)
        if (kProtocolTraits[i].protocol == canonical) return i;
    return kProtocolSlotCount;
}

constexpr const ProtocolTraits* protocolTraits(MeshProtocol protocol)
{
    const auto slot = protocolSlot(protocol);
    return slot < kProtocolSlotCount ? &kProtocolTraits[slot] : nullptr;
}

constexpr bool validMeshChannel(MeshProtocol protocol, ChannelId channel)
{
    const auto* traits = protocolTraits(protocol);
    return traits && static_cast<uint8_t>(channel) < traits->channels;
}
} // namespace chat::infra
