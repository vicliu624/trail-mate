#pragma once

#include "chat/infra/mesh_protocol_traits.h"

namespace chat::channels
{
enum class Status : uint8_t
{
    Unsupported,
    Disabled,
    MissingKey,
    Ready,
};

enum class Role : uint8_t
{
    Reserved,
    Primary,
    Secondary,
    Public,
    Group,
    Destination,
};

struct BroadcastTarget
{
    MeshProtocol protocol{};
    ChannelId channel = ChannelId::MAX_CHANNELS;
    uint8_t channel_index = 0;
    bool enabled = false;
    bool chat_supported = false;
    Role role = Role::Reserved;
    Status status = Status::Unsupported;
};

// The device can describe reserved settings slots without treating them as
// routable destinations. Reticulum addresses groups by destination hash.
constexpr size_t broadcastTargetCount(MeshProtocol protocol)
{
    switch (infra::canonicalMeshProtocol(protocol))
    {
    case MeshProtocol::Meshtastic:
        return 8;
    case MeshProtocol::MeshCore:
        return kMeshCoreChannelMaxCount;
    case MeshProtocol::Reticulum:
        return 1;
    default:
        return 0;
    }
}

constexpr size_t channelCount(MeshProtocol protocol)
{
    const auto* traits = infra::protocolTraits(protocol);
    if (!traits || traits->protocol == MeshProtocol::Reticulum ||
        traits->channels > broadcastTargetCount(protocol)) return 0;
    return traits->channels;
}

// Config is the active application configuration. No key material or
// pointers into editable configuration escape in the returned descriptor.
template <class Config>
bool readBroadcastTarget(int index, const Config& config, BroadcastTarget& out)
{
    out = {};
    const auto owner = infra::canonicalMeshProtocol(config.mesh_protocol);
    if (index < 0 || static_cast<size_t>(index) >= broadcastTargetCount(owner)) return false;
    out.protocol = owner;
    out.channel_index = static_cast<uint8_t>(index);
    if (owner == MeshProtocol::Reticulum)
    {
        out.role = Role::Destination;
        out.channel = ChannelId::PRIMARY;
        out.enabled = true;
        return true;
    }
    if (static_cast<size_t>(index) >= channelCount(owner)) return true;
    out.channel = static_cast<ChannelId>(index);
    bool missing_key = false;
    if (owner == MeshProtocol::Meshtastic)
    {
        const auto& mesh = config.meshtastic_config;
        out.role = index == 0 ? Role::Primary : Role::Secondary;
        out.enabled = index == 0 ? config.primary_enabled : config.secondary_enabled;
        // The primary channel alone has a built-in default.
        missing_key = index != 0 && !normalizeMeshtasticChannelKeyLen(mesh.secondary_key,
                                                                      sizeof(mesh.secondary_key),
                                                                      mesh.secondary_key_len);
    }
    else if (owner == MeshProtocol::MeshCore)
    {
        const auto& slot = config.meshcore_config.meshCoreChannel(out.channel_index);
        const bool empty = isAllZeroKeyBytes(slot.key, kMeshCoreChannelKeyLen);
        out.role = index == 0 && empty ? Role::Public : Role::Group;
        out.enabled = slot.enabled;
        missing_key = index != 0 && empty;
    }
    out.status = !out.enabled ? Status::Disabled : missing_key ? Status::MissingKey
                                                               : Status::Ready;
    out.chat_supported = out.status == Status::Ready;
    return true;
}

// Applies to new text or retries. History, delivery and read cursors must
// continue to work when the user disables a channel or removes its key.
template <class Config>
Status checkTextTarget(const ConversationId& target, const Config& config)
{
    const auto protocol = infra::canonicalMeshProtocol(target.protocol);
    if (protocol != infra::canonicalMeshProtocol(config.mesh_protocol) ||
        !infra::validMeshChannel(protocol, target.channel) || target.peer == UINT32_MAX)
        return Status::Unsupported;
    if (protocol == MeshProtocol::Reticulum)
        return target.channel == ChannelId::PRIMARY && hasReticulumDestinationIdentity(target.reticulum_identity)
                   ? Status::Ready
                   : Status::Unsupported;
    // Private messages use the peer credential, independent of group keys.
    if (target.reticulum_identity.valid) return Status::Unsupported;
    if (target.peer) return Status::Ready;
    BroadcastTarget channel;
    return readBroadcastTarget(static_cast<int>(target.channel), config, channel) ? channel.status : Status::Unsupported;
}
} // namespace chat::channels
