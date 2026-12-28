#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "chat/infra/mesh_protocol_traits.h"

namespace chat_presentation_adapters
{

static_assert(ui::chat::kReticulumDestinationHashSize ==
              chat::kReticulumPeerHashSize);

bool hasReticulumConversationKey(const chat::ConversationId& id)
{
    return chat::infra::canonicalMeshProtocol(id.protocol) == chat::MeshProtocol::Reticulum &&
           chat::hasReticulumDestinationIdentity(id.reticulum_identity);
}

void copyReticulumDestinationHash(
    ui::chat::ConversationId& out,
    const chat::ReticulumPeerIdentity& identity)
{
    out.has_reticulum_destination_hash =
        chat::copyReticulumDestinationHash(out.reticulum_destination_hash,
                                           identity);
}

void copyReticulumDestinationHash(
    chat::ConversationId& out,
    const ui::chat::ConversationId& id)
{
    if (out.protocol != chat::MeshProtocol::Reticulum ||
        !id.has_reticulum_destination_hash)
    {
        return;
    }

    out.reticulum_identity =
        chat::makeReticulumDestinationIdentity(id.reticulum_destination_hash);
}

ui::chat::ChatProtocolKind mapProtocol(chat::MeshProtocol protocol)
{
    const auto* traits = chat::infra::protocolTraits(protocol);
    return traits ? traits->owner : ui::chat::ChatProtocolKind::None;
}

bool tryMapProtocol(ui::chat::ChatProtocolKind protocol, chat::MeshProtocol& out)
{
    if (protocol == ui::chat::ChatProtocolKind::RNode) protocol = ui::chat::ChatProtocolKind::Reticulum;
    for (const auto& traits : chat::infra::kProtocolTraits)
    {
        if (traits.owner != protocol) continue;
        out = traits.protocol;
        return true;
    }
    return false;
}

ui::chat::ConversationId toUiConversationId(const chat::ConversationId& id)
{
    ui::chat::ConversationId out;
    if (id.channel != chat::ChannelId::TEAM && !chat::infra::validMeshChannel(id.protocol, id.channel))
    {
        return out;
    }
    out.protocol = mapProtocol(id.protocol);
    const uint32_t channel = static_cast<uint32_t>(id.channel);
    const bool has_reticulum_key = hasReticulumConversationKey(id);
    if (has_reticulum_key)
    {
        copyReticulumDestinationHash(out, id.reticulum_identity);
    }

    if (id.peer != 0 || has_reticulum_key)
    {
        out.kind = ui::chat::ConversationKind::DirectPeer;
        out.primary = id.peer;
        out.secondary = channel;
        return out;
    }

    out.kind = ui::chat::ConversationKind::Channel;
    out.primary = channel;
    out.secondary = 0;
    return out;
}

bool toCoreConversationId(const ui::chat::ConversationId& id,
                          chat::ConversationId& out)
{
    if (!id.isValid())
    {
        return false;
    }

    chat::MeshProtocol protocol;
    if (!tryMapProtocol(id.protocol, protocol))
    {
        return false;
    }
    const auto raw_channel = id.kind == ui::chat::ConversationKind::DirectPeer ? id.secondary : id.primary;
    const auto* traits = chat::infra::protocolTraits(protocol);
    if (!traits || (raw_channel >= traits->channels && raw_channel != static_cast<uint32_t>(chat::ChannelId::TEAM)))
    {
        return false;
    }
    if (id.has_reticulum_destination_hash &&
        (protocol != chat::MeshProtocol::Reticulum || id.kind != ui::chat::ConversationKind::DirectPeer))
    {
        return false;
    }

    if (id.kind == ui::chat::ConversationKind::DirectPeer)
    {
        if (id.primary == 0 && !id.has_reticulum_destination_hash) return false;
        out = chat::ConversationId(static_cast<chat::ChannelId>(id.secondary),
                                   id.primary,
                                   protocol);
        copyReticulumDestinationHash(out, id);
        return true;
    }

    if (id.kind == ui::chat::ConversationKind::Channel && id.secondary == 0)
    {
        out = chat::ConversationId(static_cast<chat::ChannelId>(id.primary),
                                   0,
                                   protocol);
        copyReticulumDestinationHash(out, id);
        return true;
    }

    return false;
}

} // namespace chat_presentation_adapters
