#pragma once

#include "chat/infra/voice/vmp_voice_inbox.h"
#include "chat/usecase/contact_service.h"

namespace chat::voice
{
// A legacy VMP private object has only a short address. Contact ownership
// is independent of microphone, TX policy and current network readiness.
inline bool canPresent(const vmp::VoiceTarget& target, const contacts::ContactService* contacts)
{
    if (!::communication::business::voice::valid(target)) return false;
    if (target.target_id == vmp::kBroadcastTargetId) return true;
    const auto protocol = static_cast<vmp::VoicePresentationProtocol>(target.presentation_protocol);
    if (protocol == vmp::VoicePresentationProtocol::Reticulum) return false;
    if (protocol != vmp::VoicePresentationProtocol::MeshCore) return true;
    if (!contacts) return false;
    const auto* current = contacts->getPeerByNodeId(target.target_id);
    return current && !current->is_ignored && current->protocol == contacts::NodeProtocolType::MeshCore &&
           contacts::peerKey(*current).size == kMeshPeerMeshCorePublicKeyLen;
}

inline bool projectAttachment(const vmp::VoiceMessageMetadata& metadata, const contacts::ContactService* directory,
                              ::communication::business::voice::MessageSummary& out)
{
    namespace projection = ::communication::business::voice;
    const bool outgoing = vmp::voiceMessageOutgoing(metadata);
    const bool direct = metadata.mode == vmp::DeliveryMode::Private;
    const auto protocol = static_cast<uint8_t>(metadata.presentation_protocol);
    const auto target = projection::scopeOf(protocol, metadata.presentation_channel, metadata.sender_id, metadata.target_id, direct, outgoing);
    if (!metadata.local_id || !vmp::voiceMessageComplete(metadata) || !canPresent(target, directory)) return false;
    // The existing Codec2 format stores seven bytes per 40 ms frame.
    out = {metadata.local_id, metadata.sender_id, metadata.target_id, metadata.received_at_seconds,
           static_cast<uint16_t>(metadata.encoded_media_len / 7U * 40U), direct,
           vmp::voiceMessageSourceUnverified(metadata), outgoing,
           static_cast<projection::DeliveryState>(metadata.delivery), protocol, metadata.presentation_channel,
           vmp::voiceMessageRead(metadata)};
    return true;
}
} // namespace chat::voice
