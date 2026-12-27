#pragma once

#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/infra/meshtastic/mt_radio_config.h"

namespace ui::presentation_sources
{
struct BroadcastTargetSpec
{
    chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;
    chat::ChannelId channel = chat::ChannelId::PRIMARY;
    uint8_t channel_index = 0;
    bool enabled = false;
    bool chat_supported = false;
};

inline size_t broadcastTargetCount(chat::MeshProtocol protocol)
{
    switch (protocol)
    {
    case chat::MeshProtocol::Meshtastic:
        return 8U;
    case chat::MeshProtocol::MeshCore:
        return chat::kMeshCoreChannelMaxCount;
    case chat::MeshProtocol::Reticulum:
        return 1U;
    default:
        return 0U;
    }
}

inline bool readBroadcastTarget(int index, BroadcastTargetSpec& out)
{
    const auto& cfg = app::configFacade().readConfig();
    const auto protocol = cfg.mesh_protocol;
    if (index < 0 || static_cast<size_t>(index) >= broadcastTargetCount(protocol)) return false;

    const auto slot = static_cast<uint8_t>(index);
    out.protocol = protocol;
    out.channel_index = slot;
    out.channel = chat::ChannelId::PRIMARY;
    if (protocol == chat::MeshProtocol::Meshtastic)
    {
        if (slot == 1) out.channel = chat::ChannelId::SECONDARY;
        out.enabled = slot == 0 ? cfg.primary_enabled : (slot == 1 && cfg.secondary_enabled);
        out.chat_supported = out.enabled;
    }
    else if (protocol == chat::MeshProtocol::MeshCore)
    {
        const auto& channel = cfg.meshcore_config.meshCoreChannel(slot);
        out.channel = chat::meshCoreChannelIdFromSlot(slot);
        out.enabled = slot == 0 || channel.enabled;
        out.chat_supported = out.enabled && (slot == 0 || !chat::isAllZeroKeyBytes(channel.key, chat::kMeshCoreChannelKeyLen));
    }
    else
    {
        out.enabled = true;
        out.chat_supported = false;
    }
    return true;
}

// Borrow only for immediate formatting. A configuration edit can change the name.
inline const char* broadcastTargetName(const BroadcastTargetSpec& spec)
{
    const auto& cfg = app::configFacade().readConfig();
    if (spec.protocol == chat::MeshProtocol::Meshtastic)
        return chat::meshtastic::channelName(cfg.meshtastic_config, spec.channel);
    if (spec.protocol == chat::MeshProtocol::MeshCore)
        return cfg.meshcore_config.meshCoreChannel(spec.channel_index).name;
    return "";
}
} // namespace ui::presentation_sources
