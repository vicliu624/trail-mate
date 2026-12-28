#pragma once

#include "chat/infra/peer_chat_target.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "ui/presentation_sources/mesh_text_access.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/screens/chat/chat_protocol_support.h"
#include "ui_presentation/chat/conversation_provider.h"

namespace ui::presentation_sources
{
// The menu obtains a complete request from the freshly resolved row. The
// same request is checked again when the workspace takes ownership.
inline chat::ConversationRequest contactConversation(const ::communication::business::Peer& peer,
                                                     const ::chat::contacts::PeerDirectoryItem& row,
                                                     ::chat::MeshProtocol active)
{
    ::chat::ConversationId native;
    if (!peer.canMessage(::communication::business::PeerAddressing::Direct) ||
        !::chat::infra::peerChatTarget(row, active, native)) return {};
    const auto id = chat_presentation_adapters::toUiConversationId(native);
    if (meshTextAdmission(native) != UiActionFailure::None) return {};
    return {id, chat::ConversationMode::Compose, peer.key};
}

inline chat::ConversationRequest groupConversation(const ::chat::ReticulumPeerIdentity& group, ::chat::MeshProtocol active)
{
    if (!::chat::infra::isReticulumMeshProtocol(active) || !::chat::hasReticulumDestinationIdentity(group)) return {};
    ::chat::ConversationId target(::chat::ChannelId::PRIMARY, 0, active);
    target.reticulum_identity = group;
    if (meshTextAdmission(target) != UiActionFailure::None) return {};
    const auto& groups = app::configFacade().readConfig().reticulumConfig().reticulum_groups;
    bool present = false;
    for (const auto& row : groups)
        if (row.enabled && ::chat::sameReticulumDestinationHash(row.identity, group))
        {
            if (present) return {};
            present = true;
        }
    if (!present) return {};
    return {chat_presentation_adapters::toUiConversationId(target), chat::ConversationMode::Compose};
}

inline chat::ConversationRequest channelConversation(::chat::MeshProtocol protocol, ::chat::ChannelId slot)
{
    const ::chat::ConversationId target(slot, 0, protocol);
    if (meshTextAdmission(target) != UiActionFailure::None) return {};
    return {chat_presentation_adapters::toUiConversationId(target), chat::ConversationMode::Compose};
}

inline chat::ConversationRequest teamConversation(const ::team::TeamId& team, bool may_send)
{
    const bool compose = may_send && ::chat::ui::support::supports_team_chat();
    return {teamConversationId(team), compose ? chat::ConversationMode::Compose : chat::ConversationMode::History};
}
} // namespace ui::presentation_sources
