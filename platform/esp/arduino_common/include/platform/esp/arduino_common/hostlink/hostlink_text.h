#pragma once

#include "chat/usecase/native_conversation.h"
#include "hostlink/hostlink_service_codec.h"
#include <cstring>
#include <memory>
#include <new>

namespace hostlink::text
{
// Only an MC direct message needs identity bytes. Its entire RF payload
// budget is 184 bytes. Even allowing 480 bytes of text here leaves a full
// public key at the back of the existing 528-byte command. Never truncate.
constexpr size_t kPeerOffset = kMaxFrameLen - chat::kMeshPeerMeshCorePublicKeyLen;

// Freeze the owner and full credential before the USB queue copies the frame.
// MT uses its complete 32-bit address. Legacy frames cannot address RT.
inline bool capture(PendingCommand& command, chat::MeshProtocol owner, chat::contacts::ContactService& contacts)
{
    if (command.type != PendingCommandType::TxMsg || !command.payload_len ||
        command.payload_len > sizeof(command.payload) ||
        (owner != chat::MeshProtocol::Meshtastic && owner != chat::MeshProtocol::MeshCore) ||
        !chat::infra::validMeshChannel(owner, static_cast<chat::ChannelId>(command.channel))) return false;
    command.text_protocol = static_cast<uint8_t>(owner);
    if (owner == chat::MeshProtocol::Meshtastic && command.to == UINT32_MAX) command.to = 0;
    if (owner != chat::MeshProtocol::MeshCore || !command.to) return true;

    if (command.payload_len > kPeerOffset) return false;
    std::unique_ptr<chat::MeshPeerRecord> scratch(new (std::nothrow) chat::MeshPeerRecord{});
    chat::contacts::PeerBrowseEntry peer;
    if (!scratch || !contacts.capturePeer(owner, command.to, *scratch, peer) ||
        peer.kind != chat::MeshPeerIdentityKind::PublicKey || peer.identity_size != chat::kMeshPeerMeshCorePublicKeyLen)
        return false;
    std::memcpy(command.payload + kPeerOffset, peer.identity_bytes.data(), peer.identity_size);
    return true;
}

template <class Messaging, class Config>
ErrorCode execute(const PendingCommand& command, Messaging& messaging, const Config& config)
{
    const auto owner = static_cast<chat::MeshProtocol>(command.text_protocol);
    if (command.type != PendingCommandType::TxMsg || !command.payload_len ||
        command.payload_len > sizeof(command.payload) || owner != config.mesh_protocol ||
        (owner != chat::MeshProtocol::Meshtastic && owner != chat::MeshProtocol::MeshCore))
        return ErrorCode::InvalidParam;
    const chat::ConversationId target(static_cast<chat::ChannelId>(command.channel), command.to, owner);
    if (!chat::native::supportsTextTarget(messaging.getMeshAdapter(), target)) return ErrorCode::Unsupported;
    chat::contacts::PeerBrowseEntry peer;
    if (owner == chat::MeshProtocol::MeshCore && command.to)
    {
        if (command.payload_len > kPeerOffset) return ErrorCode::InvalidParam;
        peer.protocol = owner;
        peer.kind = chat::MeshPeerIdentityKind::PublicKey;
        peer.node_id = command.to;
        peer.identity_size = chat::kMeshPeerMeshCorePublicKeyLen;
        std::memcpy(peer.identity_bytes.data(), command.payload + kPeerOffset, peer.identity_size);
    }
    const std::string body(reinterpret_cast<const char*>(command.payload), command.payload_len);
    const auto sent = chat::native::sendText(messaging.getChatService(), messaging.getContactService(), config, target, peer, body);
    return sent.ok && sent.msg_id ? ErrorCode::Ok : ErrorCode::Busy;
}
} // namespace hostlink::text
