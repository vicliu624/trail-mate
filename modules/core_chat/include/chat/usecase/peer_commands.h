#pragma once

#include "chat/usecase/peer_actions.h"

namespace chat::peer_commands
{
enum class Command : uint8_t
{
    Ping,
    Call
};

struct Target
{
    contacts::PeerBrowseEntry selected{};
    bool history = false;
};

// Conversation history retains the full destination, but may no longer
// have a directory row. A contact action always requires its original row.
inline Target historyTarget(const ConversationId& conversation)
{
    if (!infra::isReticulumMeshProtocol(conversation.protocol) ||
        !infra::validMeshChannel(conversation.protocol, conversation.channel) ||
        !hasReticulumDestinationIdentity(conversation.reticulum_identity)) return {};
    Target target;
    target.history = true;
    target.selected.protocol = MeshProtocol::Reticulum;
    target.selected.kind = MeshPeerIdentityKind::ReticulumDestination;
    target.selected.identity_size = kReticulumPeerHashSize;
    std::memcpy(target.selected.identity_bytes.data(), conversation.reticulum_identity.destination_hash, kReticulumPeerHashSize);
    return target;
}

inline bool readDetails(const contacts::ContactService& contacts, const Target& target, contacts::PeerDirectoryItem& row)
{
    const auto key = target.selected.key();
    return key.isValid() && contacts.readPeer(target.selected, row).succeeded() && contacts::peerKey(row) == key;
}

struct Actions
{
    bool ping = false;
    bool call = false;
    bool offers(Command command) const
    {
        return (command == Command::Ping && ping) || (command == Command::Call && call);
    }
};

// Borrow the current services for one menu query or submission. No
// transport pointer or directory scratch escapes the operation.
template <typename Config, typename Adapter>
Actions available(const Target& target, const contacts::ContactService& contacts, MeshProtocol active,
                  const Config& config, const Adapter* adapter, ReticulumPeerIdentity* recipient = nullptr)
{
    const auto& entry = target.selected;
    if (entry.kind != MeshPeerIdentityKind::ReticulumDestination || !entry.key().isValid() ||
        !infra::isReticulumMeshProtocol(active) || !infra::isReticulumMeshProtocol(config.mesh_protocol) ||
        !adapter || !infra::isReticulumMeshProtocol(adapter->backendProtocol())) return {};
    const auto* settings = config.meshConfigFor(active);
    if (!settings || !settings->tx_enabled) return {};
    const auto caps = adapter->getCapabilities();
    Actions actions{caps.supports_reticulum_destination_ping,
                    !target.history && !settings->reticulum_anonymous_peer && caps.supports_reticulum_audio_call};
    if (!actions.ping && !actions.call) return {};

    auto identity = makeReticulumDestinationIdentity(entry.identity_bytes.data());
    for (const auto& group : settings->reticulum_groups)
        if (group.identity.valid && sameReticulumDestinationHash(group.identity, identity)) return {};

    if (target.history)
    {
        ConversationId native(ChannelId::PRIMARY, 0, active);
        native.reticulum_identity = identity;
        if (!contacts.permitsReply(native)) return {};
    }
    else
    {
        contacts::PeerDirectoryItem row{};
        if (!readDetails(contacts, target, row)) return {};
        const auto peer = contacts::describePeer(row, true);
        if (!peer.stable || peer.relationship.ignored || peer.addressing != ::communication::business::PeerAddressing::Direct)
            return {};
        identity = row.reticulum_identity;
    }
    if (recipient) *recipient = identity;
    return actions;
}

template <typename Config, typename Adapter, typename Chat, typename BeforeSend>
MeshActionResult submit(const Target& target, Command command, const contacts::ContactService& contacts,
                        Chat& service, const Config& config, const Adapter* adapter, BeforeSend before_send)
{
    ReticulumPeerIdentity recipient{};
    const auto actions = available(target, contacts, service.getActiveProtocol(), config, adapter, &recipient);
    if (!actions.offers(command)) return MeshActionResult::fail(MeshOperationFailure::Unsupported);
    before_send(recipient);
    return command == Command::Ping ? service.pingReticulumDestination(recipient) : service.startReticulumAudioCall(recipient);
}
} // namespace chat::peer_commands
