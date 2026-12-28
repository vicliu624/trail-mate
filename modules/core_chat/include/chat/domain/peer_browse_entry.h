#pragma once

#include "chat/domain/peer_identity.h"
#include <array>

namespace chat::contacts
{

// A navigation entry deliberately contains no display strings, position or
// device metrics. Identity bytes remain complete: abbreviations are UI only.
struct PeerBrowseEntry
{
    MeshProtocol protocol = MeshProtocol::Meshtastic;
    MeshPeerIdentityKind kind = MeshPeerIdentityKind::None;
    uint32_t node_id = 0;
    uint32_t last_seen = 0;
    std::array<uint8_t, 32> identity_bytes{};
    uint8_t identity_size = 0;

    static bool fromRecord(const MeshPeerRecord& record, PeerBrowseEntry& out)
    {
        if (!meshPeerRecordIsValid(record)) return false;
        const auto& identity = record.identity;
        out = {};
        out.protocol = identity.protocol;
        out.kind = identity.kind;
        out.node_id = meshPeerProjectedNodeId(record);
        out.last_seen = record.last_seen_s;
        if (identity.kind == MeshPeerIdentityKind::PublicKey)
        {
            if (identity.public_key_len > out.identity_bytes.size()) return false;
            out.identity_size = identity.public_key_len;
            std::memcpy(out.identity_bytes.data(), identity.public_key, out.identity_size);
        }
        else if (identity.kind == MeshPeerIdentityKind::ReticulumDestination)
        {
            out.identity_size = kReticulumPeerHashSize;
            std::memcpy(out.identity_bytes.data(), identity.reticulum.destination_hash, out.identity_size);
        }
        return true;
    }

    MeshPeerIdentity identity() const
    {
        MeshPeerIdentity result{};
        result.protocol = protocol;
        result.kind = kind;
        result.node_id = node_id;
        if (kind == MeshPeerIdentityKind::PublicKey && identity_size <= identity_bytes.size())
        {
            result.public_key_len = identity_size;
            std::memcpy(result.public_key, identity_bytes.data(), identity_size);
        }
        else if (kind == MeshPeerIdentityKind::ReticulumDestination && identity_size == kReticulumPeerHashSize)
        {
            result.reticulum = makeReticulumDestinationIdentity(identity_bytes.data());
        }
        return result;
    }

    PeerKey key() const
    {
        return meshPeerKey(protocol, kind, node_id, identity_bytes.data(), identity_size);
    }

    bool samePeer(const PeerBrowseEntry& other) const
    {
        return key() == other.key();
    }
};

inline PeerBrowseEntry browseEntry(const PeerDirectoryItem& row)
{
    const auto key = peerKey(row);
    if (!key.isValid()) return {};
    PeerBrowseEntry entry;
    entry.protocol = infra::canonicalMeshProtocol(static_cast<MeshProtocol>(row.protocol));
    entry.node_id = row.node_id;
    entry.last_seen = row.last_seen;
    if (key.size == sizeof(NodeId)) entry.kind = MeshPeerIdentityKind::NodeId;
    else
    {
        entry.kind = row.reticulum_identity.valid ? MeshPeerIdentityKind::ReticulumDestination
                                                  : MeshPeerIdentityKind::PublicKey;
        entry.identity_bytes = key.bytes;
        entry.identity_size = key.size;
    }
    return entry;
}

static_assert(sizeof(PeerBrowseEntry) <= 52, "Peer navigation must stay compact");

} // namespace chat::contacts
