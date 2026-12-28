#pragma once

#include "app/app_facade_access.h"
#include "chat/infra/meshtastic/mt_radio_config.h"
#include "chat/usecase/channel_policy.h"

#include <string>

// Keep this read adapter usable in the non-LVGL settings tools. Formatting
// uses the same localization entry points as the device.
namespace ui::i18n
{
const char* tr(const char* english);
std::string format(const char* english_fmt, ...);
} // namespace ui::i18n

namespace ui::presentation_sources
{
using BroadcastTargetSpec = ::chat::channels::BroadcastTarget;
using ::chat::channels::broadcastTargetCount;

inline bool readBroadcastTarget(int index, BroadcastTargetSpec& out)
{
    return ::chat::channels::readBroadcastTarget(index, app::configFacade().readConfig(), out);
}

// Borrow only for immediate formatting. A configuration edit can change the name.
inline const char* broadcastTargetName(const BroadcastTargetSpec& spec)
{
    const auto& cfg = app::configFacade().readConfig();
    if (::chat::infra::canonicalMeshProtocol(cfg.mesh_protocol) != spec.protocol ||
        !::chat::infra::validMeshChannel(spec.protocol, spec.channel)) return "";
    if (spec.protocol == ::chat::MeshProtocol::Meshtastic)
        return ::chat::meshtastic::channelName(cfg.meshtastic_config, spec.channel);
    if (spec.protocol == ::chat::MeshProtocol::MeshCore)
        return cfg.meshcore_config.meshCoreChannel(spec.channel_index).name;
    return "";
}

inline std::string broadcastTargetLabel(const BroadcastTargetSpec& spec)
{
    using Role = ::chat::channels::Role;
    if (spec.role == Role::Destination) return ::ui::i18n::tr("Primary Group");
    if (spec.role == Role::Secondary && !app::configFacade().readConfig().meshtastic_config.secondary_channel_name[0])
        return ::ui::i18n::tr("Secondary");
    const char* name = broadcastTargetName(spec);
    if (*name) return name;
    return ::ui::i18n::format("Slot %u", static_cast<unsigned>(spec.channel_index));
}

inline const char* broadcastTargetStatus(const BroadcastTargetSpec& spec)
{
    using Role = ::chat::channels::Role;
    if (spec.role == Role::Destination) return "Group destination";
    if (!spec.enabled) return "Disabled";
    if (spec.status == ::chat::channels::Status::MissingKey) return "Key missing";
    switch (spec.role)
    {
    case Role::Primary:
        return "Primary";
    case Role::Secondary:
        return "Secondary";
    case Role::Public:
        return "Public";
    default:
        return spec.chat_supported ? "Ready" : "Unavailable";
    }
}

inline const char* broadcastTargetFailure(const BroadcastTargetSpec& spec)
{
    using Status = ::chat::channels::Status;
    if (spec.role == ::chat::channels::Role::Reserved && spec.protocol == ::chat::MeshProtocol::Meshtastic)
        return "MT send uses slot 0/1 only";
    if (spec.status == Status::Disabled) return "Disabled";
    if (spec.status == Status::MissingKey) return "Channel key missing";
    return "Chat unavailable";
}
} // namespace ui::presentation_sources
