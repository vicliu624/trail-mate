#pragma once

#include "chat/usecase/native_conversation.h"
#include "phone/common/phone_app_facade.h"

namespace platform::shared::ble_bridge
{
// The wire ID belongs to the phone client. Preserve it after checking the
// same owner, recipient, channel and transport used by native composition.
template <class App>
bool submitPhoneText(App& app, const phone::PhoneTextTarget& requested, const std::string& text,
                     ::chat::MessageId forced_id, ::chat::MessageId& out_id)
{
    using namespace ::chat;
    out_id = 0;
    const auto& config = app.readConfig();
    const auto owner = requested.protocol;
    if (text.empty() || owner != config.mesh_protocol ||
        (owner != MeshProtocol::MeshCore && owner != MeshProtocol::Meshtastic)) return false;
    auto& contacts = app.getContactService();
    auto& service = app.getChatService();
    ConversationId id(requested.channel, requested.peer, owner);
    if (owner == MeshProtocol::Meshtastic && id.peer == UINT32_MAX) id.peer = 0;
    if (!native::supportsTextTarget(app.getMeshAdapter(), id)) return false;

    contacts::PeerBrowseEntry peer;
    if (owner == MeshProtocol::MeshCore && id.peer)
    {
        peer = native::bind(id, contacts).peer;
        if (!requested.prefix || requested.prefix_length != phone::PhoneTextTarget::kPrefixLength ||
            peer.kind != MeshPeerIdentityKind::PublicKey || peer.identity_size != kMeshPeerMeshCorePublicKeyLen ||
            std::memcmp(peer.identity_bytes.data(), requested.prefix, requested.prefix_length) != 0)
            return false;
    }
    else if (requested.prefix || requested.prefix_length)
    {
        return false;
    }
    if (!native::canSend(service, contacts, config, id, peer)) return false;
    const auto sent = service.sendTextWithIdDetailed(id.channel, text, forced_id, id.peer);
    if (sent.ok) out_id = sent.msg_id;
    return out_id != 0;
}
} // namespace platform::shared::ble_bridge
