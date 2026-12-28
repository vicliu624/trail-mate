#pragma once

#include "chat/infra/peer_chat_target.h"
#include "chat/usecase/contact_service.h"

namespace chat::contacts
{
// Interpret a hydrated row once. A public address and an authenticated
// credential have different lifetimes. Only a stable identity can acquire
// a local contact alias. The active device still checks its TX capability.
inline ::communication::business::Peer describePeer(const PeerDirectoryItem& row, bool unique)
{
    using namespace ::communication::business;
    Peer out;
    out.key = peerKey(row);
    if (!out.key.isValid()) return {};
    const auto protocol = infra::canonicalMeshProtocol(static_cast<MeshProtocol>(row.protocol));
    const bool destination = protocol == MeshProtocol::Reticulum && row.reticulum_identity.valid;
    out.stable = protocol == MeshProtocol::Meshtastic || destination ||
                 (protocol == MeshProtocol::MeshCore && out.key.size == kMeshPeerMeshCorePublicKeyLen);
    out.heard_at = row.last_seen;
    out.relationship.saved = row.is_contact;
    out.relationship.ignored = row.is_ignored;
    if (destination && row.key_manually_verified) out.relationship.trust = PeerTrust::LocalTrust;
    else if (row.has_public_key)
        out.relationship.trust = row.key_manually_verified && out.stable ? PeerTrust::VerifiedKey : PeerTrust::KeyKnown;

    auto& actions = out.capabilities;
    actions.details = true;
    actions.save = out.stable && !row.is_contact;
    actions.rename = out.stable && row.is_contact;
    actions.remove = out.stable && row.is_contact;
    actions.ignore = out.stable;
    ::chat::ConversationId target;
    if (out.stable && infra::peerChatTarget(row, protocol, target))
        out.addressing = destination || unique ? PeerAddressing::Direct : PeerAddressing::Ambiguous;
    actions.message = out.addressing == PeerAddressing::Direct && !row.is_ignored;
    actions.verify = actions.message && !destination && row.has_public_key;
    return out;
}

inline bool resolvePeer(ContactService& service, const PeerBrowseEntry& entry,
                        PeerDirectoryItem& row, ::communication::business::Peer& out)
{
    row = {};
    const auto read = [&](const PeerKey&, ::communication::business::Peer& result)
    {
        if (!service.readPeer(entry, row).succeeded()) return false;
        result = describePeer(row, entry.kind == MeshPeerIdentityKind::ReticulumDestination ||
                                       service.hasUniqueAddress(entry));
        return true;
    };
    if (::communication::business::resolveSelected(entry.key(), read, out)) return true;
    row = {};
    return false;
}

inline bool resolvePeerChat(ContactService& service, const PeerBrowseEntry& entry,
                            MeshProtocol active, ConversationId& target)
{
    PeerDirectoryItem row{};
    ::communication::business::Peer current;
    return resolvePeer(service, entry, row, current) &&
           current.canMessage(::communication::business::PeerAddressing::Direct) &&
           infra::peerChatTarget(row, active, target);
}
} // namespace chat::contacts
