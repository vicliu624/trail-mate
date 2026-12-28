#pragma once

#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/channel_policy.h"
#include "chat/usecase/peer_actions.h"
#include <algorithm>
#include <string>
#include <vector>

namespace chat::native
{
struct Selection
{
    ConversationId id{};
    contacts::PeerBrowseEntry peer{};
};

inline bool readable(const ConversationId& id, MeshProtocol active)
{
    return id.protocol == active && infra::validMeshChannel(active, id.channel) && id.peer != UINT32_MAX &&
           (!id.reticulum_identity.valid || infra::isReticulumMeshProtocol(active));
}

inline bool supportsTextTarget(const MeshCapabilities& caps, const ConversationId& id)
{
    if (!readable(id, id.protocol)) return false;
    if (infra::isReticulumMeshProtocol(id.protocol))
        return id.channel == ChannelId::PRIMARY && hasReticulumDestinationIdentity(id.reticulum_identity) &&
               caps.supports_reticulum_destination_text;
    if (id.peer || !caps.broadcast_text_channels) return caps.supports_unicast_text;
    return static_cast<uint8_t>(id.channel) < caps.broadcast_text_channels;
}

template <class Adapter>
bool supportsTextTarget(const Adapter* adapter, const ConversationId& id)
{
    return adapter && adapter->isReady() && supportsTextTarget(adapter->getCapabilities(), id);
}

// Capture the addressee at selection time. Never use a refreshed directory
// entry to replace an already selected credential, even for the same short ID.
inline Selection bind(const ConversationId& id, contacts::ContactService& contacts)
{
    Selection out{id};
    auto& peer = out.peer;
    if (infra::isReticulumMeshProtocol(id.protocol))
    {
        if (!hasReticulumDestinationIdentity(id.reticulum_identity)) return out;
        peer.protocol = id.protocol;
        peer.kind = MeshPeerIdentityKind::ReticulumDestination;
        peer.identity_size = kReticulumPeerHashSize;
        std::copy_n(id.reticulum_identity.destination_hash, peer.identity_size, peer.identity_bytes.begin());
        // A complete history destination survives directory eviction. Only
        // pin a contact when it actually exists. An explicitly supplied key
        // still has to match a live entry at open and at send time.
        if (!contacts.hasUniqueAddress(peer)) peer = {};
    }
    else if (id.peer && (!contacts.findEntry(id.peer, peer) || peer.protocol != id.protocol))
    {
        peer = {};
    }
    return out;
}

inline const contacts::PeerBrowseEntry& recipientFor(const ConversationId& id, const contacts::PeerBrowseEntry& pinned)
{
    static constexpr contacts::PeerBrowseEntry channel{};
    return infra::isDirectThread(id) ? pinned : channel;
}

// Keep one credential across channel visits. A deliberate selection from the
// directory can supply a new key. Opening a numeric history cannot.
inline Selection historySelection(const ConversationId& id, contacts::ContactService& contacts,
                                  const ConversationId& current, const contacts::PeerBrowseEntry& pinned)
{
    if (id == current) return {id, recipientFor(id, pinned)};
    if (id.protocol == MeshProtocol::MeshCore && id.peer && pinned.protocol == id.protocol && pinned.node_id == id.peer)
        return {id, pinned};
    return bind(id, contacts);
}

// Opening a history does not grant a send capability or acknowledge messages.
inline bool open(const Selection& selection, MeshProtocol active, contacts::ContactService& contacts,
                 ConversationId& current, contacts::PeerBrowseEntry& pinned)
{
    if (!readable(selection.id, active)) return false;
    if (selection.peer.kind != MeshPeerIdentityKind::None &&
        (!selection.peer.key().isValid() || !selection.peer.samePeer(bind(selection.id, contacts).peer)))
        return false;
    current = selection.id;
    if (infra::isDirectThread(current))
    {
        pinned = selection.peer;
        if (current.protocol == MeshProtocol::MeshCore && pinned.kind == MeshPeerIdentityKind::None)
        {
            pinned.protocol = current.protocol;
            pinned.node_id = current.peer;
        }
    }
    return true;
}

inline bool currentRecipient(const ConversationId& id, const contacts::PeerBrowseEntry& peer,
                             contacts::ContactService& contacts)
{
    if (!readable(id, id.protocol)) return false;
    if (!infra::isDirectThread(id))
        return !infra::isReticulumMeshProtocol(id.protocol) && peer.kind == MeshPeerIdentityKind::None;
    // A stored MT ID or full RT destination may be used without a directory
    // row. A MeshCore projection alone is never sufficient to authorize TX.
    if (peer.kind == MeshPeerIdentityKind::None) return contacts.permitsReply(id);
    ConversationId current;
    return contacts::resolvePeerChat(contacts, peer, id.protocol, current) && current == id;
}

template <class Service, class Config>
bool canSend(Service& service, contacts::ContactService& contacts, const Config& config,
             const ConversationId& id, const contacts::PeerBrowseEntry& peer)
{
    return channels::checkTextTarget(id, config) == channels::Status::Ready &&
           service.canSendToConversation(id) && currentRecipient(id, peer, contacts);
}

template <class Service, class Config>
MeshSendResult sendText(Service& service, contacts::ContactService& contacts, const Config& config,
                        const ConversationId& id, const contacts::PeerBrowseEntry& peer, const std::string& text)
{
    if (text.empty()) return MeshSendResult::fail(MeshOperationFailure::InvalidInput);
    if (!canSend(service, contacts, config, id, peer))
        return MeshSendResult::fail(MeshOperationFailure::Unsupported);
    return service.sendTextToConversationDetailed(id, text);
}

template <class Service, class Config>
bool retry(Service& service, contacts::ContactService& contacts, const Config& config,
           const ConversationId& id, const contacts::PeerBrowseEntry& peer, const ChatMessage& message)
{
    if (message.from || !message.msg_id || message.status != MessageStatus::Failed ||
        !(conversationIdForMessage(message) == id) || !canSend(service, contacts, config, id, peer))
        return false;
    const auto* stored = service.getMessageForProtocol(message.msg_id, message.protocol);
    return stored && stored->status == MessageStatus::Failed && !stored->from &&
           conversationIdForMessage(*stored) == id && stored->text == message.text &&
           service.resendFailedForProtocol(message.msg_id, message.protocol);
}

template <class Service>
std::vector<ChatMessage> history(Service& service, const ConversationId& id, std::size_t limit)
{
    if (!limit || !readable(id, service.getActiveProtocol()) || !service.isDataReady()) return {};
    auto page = service.getMessagePageFromLatest(id, 0, limit, nullptr);
    for (const auto& row : page)
    {
        if (!(conversationIdForMessage(row) == id)) return {};
    }
    return page;
}
} // namespace chat::native
