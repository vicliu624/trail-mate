#pragma once

#include "app/app_facade_access.h"
#include "chat/infra/voice/vmp_wire.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "ui/chat_voice_runtime.h"
#include "ui/presentation_sources/communication_product.h"
#include "ui/presentation_sources/mesh_text_access.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/screens/chat/chat_protocol_support.h"
#include "ui_presentation/chat/conversation_provider.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/chat_adapter.h"
#include "ui_aprs_runtime/contact_adapter.h"
#include "ui_aprs_runtime/pages.h"
#endif

// Linux and embedded shells supply the same presentation ports. Protocol
// choice, native addresses and capabilities stop here, before the renderer.
namespace ui::presentation_sources
{
inline bool voiceTarget(const ::chat::ConversationId& id, ::ui::chat_voice::SendRequest& out)
{
    if (id.peer == ::chat::voice::vmp::kBroadcastTargetId || id.channel == ::chat::ChannelId::TEAM || ::chat::hasReticulumDestinationIdentity(id.reticulum_identity) ||
        (id.peer && ::chat::infra::isReticulumMeshProtocol(id.protocol)) ||
        id.protocol != ::chat::ui::support::active_mesh_protocol()) return false;
    out = {id.peer ? id.peer : ::chat::voice::vmp::kBroadcastTargetId, static_cast<uint8_t>(id.protocol), static_cast<uint8_t>(id.channel)};
    return true;
}

inline chat::ConversationActions meshActions(const chat::ConversationId& id)
{
    chat::ConversationActions actions;
    ::chat::ConversationId core;
    if (!chat_presentation_adapters::toCoreConversationId(id, core) ||
        core.protocol != ::chat::ui::support::active_mesh_protocol() || core.channel == ::chat::ChannelId::TEAM ||
        core.peer == ::chat::voice::vmp::kBroadcastTargetId)
        return actions;
#if !defined(ARDUINO_T_WATCH_S3)
    // A read-only clip still needs its original scope for playback and
    // visibility, even on a device with no microphone.
    ::ui::chat_voice::SendRequest target{};
    if (voiceTarget(core, target)) actions.voice_target = target;
#endif
    if (!app::messagingFacade().getChatService().canSendToConversation(core)) return actions;
    actions.send_failure = meshTextAdmission(core);
    if (actions.send_failure != UiActionFailure::None) return actions;
    actions.compose = actions.retry = true;
#if !defined(ARDUINO_T_WATCH_S3)
    actions.voice = ::ui::chat_voice::supportsRecording(target);
#endif
    return actions;
}

inline chat::ConversationActions teamActions(const chat::ConversationId& id)
{
    chat::ConversationActions actions;
    ::team::ui::TeamUiSnapshot team;
    if (!::chat::ui::support::supports_team_chat() ||
        !::team::ui::team_ui_snapshot_store().load(team) ||
        !isCurrentTeam(id, team) || !team.has_team_psk) return actions;
    actions.compose = actions.share_location = true;
    actions.send_failure = UiActionFailure::None;
    return actions;
}

#if defined(TRAIL_MATE_LINUX_APRS)
inline chat::ConversationActions radioActions(const chat::ConversationId& id)
{
    chat::ConversationActions actions;
    const auto key = ::ui::aprs_runtime::conversationKey(id);
    const auto* peer = std::get_if<communication::AprsStationId>(&key.peer.value);
    if (!peer) return actions;
    actions.max_text_bytes = ::aprs::MessageRequest{}.text.bytes.size();
    actions.send_failure = UiActionFailure::NotReady;
    auto* service = ::platform::ui::aprs::service();
    if (!service) return actions;
    if (!::ui::aprs_runtime::canMessageStation(*service, key.peer)) return {};
    actions.compose = true;
    ::aprs::Snapshot status;
    service->snapshot(status);
    actions.send_failure = status.enabled && status.tx_permitted ? UiActionFailure::None : UiActionFailure::TxDisabled;
    const auto active = ::ui::aprs_runtime::activeIdentity(id);
    if (!active.isValid()) actions.send_failure = UiActionFailure::LocalIdentityMissing;
    else if (active != id)
    {
        const auto reply = ::ui::aprs_runtime::conversationKey(active);
        if (const auto* local = std::get_if<communication::AprsStationId>(&reply.local.value))
            ::ui::copyText(actions.compose_title, (::ui::aprs_runtime::chatStationName(*local) + " > " +
                                                   ::ui::aprs_runtime::chatStationName(*peer))
                                                      .c_str());
    }
    return actions;
}

inline bool radioDetails(const chat::ConversationId& id)
{
    const auto key = ::ui::aprs_runtime::conversationKey(id);
    if (const auto* peer = std::get_if<communication::AprsStationId>(&key.peer.value))
        return ::ui::aprs_runtime::openNodeInfo(lv_screen_active(), *peer, &key);
    return false;
}

inline chat::ConversationMenu radioMenu(const chat::ConversationId& id)
{
    if (!::platform::ui::aprs::service() || id.kind != chat::ConversationKind::DirectPeer) return {};
    const auto key = ::ui::aprs_runtime::conversationKey(id);
    return std::holds_alternative<communication::AprsStationId>(key.peer.value)
               ? chat::ConversationMenu{radioDetails}
               : chat::ConversationMenu{};
}

template <class Ports>
auto StationNetwork::conversation(Ports& ports)
{
    auto& radio = ::ui::aprs_runtime::chatAdapter();
    return chat::ConversationProvider{owner(ports), &radio, &radio, &radio, radioActions, radioMenu};
}
#endif
} // namespace ui::presentation_sources
