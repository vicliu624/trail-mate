#pragma once

#include "chat/infra/mesh_protocol_utils.h"

namespace chat::infra
{
// A shortened display ID is never a substitute for a destination hash.
inline bool isDirectThread(const ConversationId& id)
{
    return id.peer != 0 || (isReticulumMeshProtocol(id.protocol) &&
                            hasReticulumDestinationIdentity(id.reticulum_identity));
}

inline bool peerChatTarget(const contacts::PeerDirectoryItem& node, MeshProtocol active,
                           ConversationId& out)
{
    const auto protocol = meshProtocolFromNodeProtocol(node.protocol);
    const auto channel = node.channel == 0xff ? ChannelId::PRIMARY : static_cast<ChannelId>(node.channel);
    if (protocol != canonicalMeshProtocol(active) || !validMeshChannel(protocol, channel))
        return false;
    if (isReticulumMeshProtocol(protocol))
    {
        if (!hasReticulumDestinationIdentity(node.reticulum_identity)) return false;
        out = ConversationId(channel, 0, protocol);
        out.reticulum_identity = node.reticulum_identity;
        return true;
    }
    if (node.node_id == 0 || node.node_id == UINT32_MAX) return false;
    out = ConversationId(channel, node.node_id, protocol);
    return true;
}
} // namespace chat::infra
