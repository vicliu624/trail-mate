#pragma once

#include "chat/domain/peer_identity.h"
#include "ui_presentation/chat/chat_identity.h"

namespace chat_presentation_adapters
{
inline bool requiresCapturedNoticeKey(ui::chat::ChatProtocolKind protocol)
{
    return protocol == ui::chat::ChatProtocolKind::MeshCore;
}

// Only the producer may supply identity evidence. A later directory lookup
// can verify that evidence again but must never invent a missing key.
inline ui::chat::ConversationId noticeTarget(const ui::chat::ConversationId& target,
                                             const communication::business::PeerKey& captured,
                                             communication::business::PeerKey& retained)
{
    using ui::chat::ChatProtocolKind;
    using ui::chat::ConversationKind;
    retained = {};
    if (!target.isValid()) return {};
    if (target.protocol == ChatProtocolKind::Reticulum)
    {
        if (target.kind != ConversationKind::DirectPeer || !target.hasReticulumDestinationHash() ||
            !chat::meshPeerHasNonZeroBytes(target.reticulum_destination_hash, sizeof(target.reticulum_destination_hash)))
            return {};
    }
    if (target.kind == ConversationKind::DirectPeer && requiresCapturedNoticeKey(target.protocol))
    {
        if (!target.primary || target.primary == UINT32_MAX) return {};
        const auto key = chat::contacts::meshPeerKey(chat::MeshProtocol::MeshCore, chat::MeshPeerIdentityKind::PublicKey,
                                                     target.primary, captured.bytes.data(), captured.size);
        if (key != captured) return {};
        retained = key;
    }
    return target;
}
} // namespace chat_presentation_adapters
