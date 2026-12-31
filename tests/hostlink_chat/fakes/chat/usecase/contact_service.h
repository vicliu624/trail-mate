#pragma once

#include "chat/domain/peer_browse_entry.h"
#include "chat/ports/i_mesh_peer_directory.h"

namespace chat::contacts
{
struct ContactService
{
    PeerDirectoryItem row{};
    bool ignored = false;
    bool unique = true;
    MeshProtocol active = MeshProtocol::Meshtastic;
    MeshPeerRecord example{};
    MeshProtocol getActiveProtocol() const { return active; }
    MeshPeerDirectoryStatus visitCurrentPeers(IMeshPeerDirectoryVisitor& visitor) const
    {
        if (example.valid) visitor.visit(example);
        return MeshPeerDirectoryStatus::success();
    }

    bool permitsReply(const ConversationId& target) const
    {
        return !ignored && target.protocol != MeshProtocol::MeshCore;
    }
    bool findEntry(NodeId id, PeerBrowseEntry& out) const
    {
        out = browseEntry(row);
        return unique && id && out.node_id == id && out.key().isValid();
    }
    bool capturePeer(MeshProtocol owner, NodeId id, MeshPeerRecord&, PeerBrowseEntry& out) const
    {
        return findEntry(id, out) && out.protocol == owner;
    }
    MeshPeerDirectoryStatus readPeer(const PeerBrowseEntry& peer, PeerDirectoryItem& out) const
    {
        if (!browseEntry(row).samePeer(peer))
            return MeshPeerDirectoryStatus::fail(MeshPeerDirectoryStatusCode::NotFound);
        out = row;
        out.is_ignored = ignored;
        return MeshPeerDirectoryStatus::success();
    }
    bool hasUniqueAddress(const PeerBrowseEntry&) const { return unique; }
};
} // namespace chat::contacts
