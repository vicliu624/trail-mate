#pragma once

#include "../../../../core_communication/include/communication/peer.h"
#include "chat/domain/mesh_peer_directory.h"
#include "chat/infra/mesh_protocol_traits.h"

namespace chat::contacts
{
using ::communication::business::PeerKey;

// The node form for MC/RT is explicitly provisional. The byte widths
// distinguish it from a 32-byte public key or a 16-byte LXMF destination.
inline PeerKey meshPeerKey(MeshProtocol protocol, MeshPeerIdentityKind kind,
                           NodeId node, const uint8_t* bytes, size_t size)
{
    const auto canonical = infra::canonicalMeshProtocol(protocol);
    const auto* traits = infra::protocolTraits(canonical);
    if (!traits) return {};
    const auto owner = traits->owner;
    if (kind == MeshPeerIdentityKind::NodeId)
    {
        if (size || !node || node == UINT32_MAX) return {};
        const uint8_t id[4] = {static_cast<uint8_t>(node >> 24), static_cast<uint8_t>(node >> 16),
                               static_cast<uint8_t>(node >> 8), static_cast<uint8_t>(node)};
        return PeerKey::fromBytes(owner, id, sizeof(id));
    }
    const bool keyed = canonical == MeshProtocol::MeshCore && kind == MeshPeerIdentityKind::PublicKey &&
                       size == kMeshPeerMeshCorePublicKeyLen;
    const bool destination = canonical == MeshProtocol::Reticulum && kind == MeshPeerIdentityKind::ReticulumDestination &&
                             size == kReticulumPeerHashSize;
    if ((!keyed && !destination) || !bytes || !meshPeerHasNonZeroBytes(bytes, size)) return {};
    return PeerKey::fromBytes(owner, bytes, size);
}

inline PeerKey peerKey(const PeerDirectoryItem& row)
{
    auto protocol = static_cast<MeshProtocol>(row.protocol);
    if (row.reticulum_identity.valid)
        return meshPeerKey(protocol, MeshPeerIdentityKind::ReticulumDestination, row.node_id,
                           row.reticulum_identity.destination_hash, kReticulumPeerHashSize);
    if (meshPeerHasNonZeroBytes(row.meshcore_public_key.data(), row.meshcore_public_key.size()))
        return meshPeerKey(protocol, MeshPeerIdentityKind::PublicKey, row.node_id,
                           row.meshcore_public_key.data(), row.meshcore_public_key.size());
    return meshPeerKey(protocol, MeshPeerIdentityKind::NodeId, row.node_id, nullptr, 0);
}
} // namespace chat::contacts
