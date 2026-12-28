#pragma once

#include "app/app_config.h"
#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#include "platform/ui/reticulum_directory_runtime.h"
#include "platform/ui/reticulum_receive_runtime.h"
#include "ui/presentation_sources/contacts_broadcast_source.h"
#include "ui/presentation_sources/inbox_summary.h"
#include "ui/presentation_sources/peer_commands.h"

#include <cstdio>
#include <string>
#include <vector>

namespace chat::ui::mesh
{
namespace rtdir = ::platform::ui::reticulum_directory;

inline const char* protocol_short_label(chat::MeshProtocol protocol)
{
    return chat::infra::meshProtocolShortName(protocol);
}

inline std::string channel_display_name(chat::MeshProtocol protocol, chat::ChannelId channel)
{
    ::ui::presentation_sources::BroadcastTargetSpec spec;
    if (::ui::presentation_sources::readBroadcastTarget(static_cast<int>(channel), spec) &&
        spec.protocol == chat::infra::canonicalMeshProtocol(protocol) && spec.channel == channel &&
        spec.role != chat::channels::Role::Destination)
        return ::ui::presentation_sources::broadcastTargetLabel(spec);
    return ::ui::i18n::format("Slot %u", static_cast<unsigned>(channel));
}

inline bool has_reticulum_destination(const chat::ConversationId& conv)
{
    return conv.protocol == chat::MeshProtocol::Reticulum &&
           chat::hasReticulumDestinationIdentity(conv.reticulum_identity);
}

inline std::string reticulum_contact_display_name(const chat::ConversationId& conv)
{
    if (!has_reticulum_destination(conv))
    {
        return std::string();
    }
    std::string name = app::messagingFacade()
                           .getContactService()
                           .getReticulumContactName(conv.reticulum_identity);
    if (!name.empty())
    {
        return name;
    }

    rtdir::LxmfAddressRecord record{};
    const auto status =
        rtdir::find_lxmf_address_by_destination(
            conv.reticulum_identity.destination_hash,
            &record);
    if (status.loaded && record.valid && record.display_name[0] != '\0')
    {
        return record.display_name;
    }
    return std::string();
}

inline bool same_conversation_party(const chat::ConversationId& lhs,
                                    const chat::ConversationId& rhs)
{
    if (lhs.protocol != rhs.protocol)
    {
        return false;
    }

    const bool lhs_reticulum = has_reticulum_destination(lhs);
    const bool rhs_reticulum = has_reticulum_destination(rhs);
    if (lhs_reticulum || rhs_reticulum)
    {
        return lhs_reticulum && rhs_reticulum &&
               chat::sameReticulumDestinationHash(lhs.reticulum_identity,
                                                  rhs.reticulum_identity);
    }

    return lhs.peer == rhs.peer;
}

inline std::string base_conversation_name(const chat::ConversationId& conv)
{
    const std::string reticulum_name = reticulum_contact_display_name(conv);
    if (!reticulum_name.empty())
    {
        return reticulum_name;
    }

    if (has_reticulum_destination(conv))
    {
        return ::ui::i18n::tr("Anonymous Peer");
    }

    return ::ui::presentation_sources::defaultPeerTitle(conv.peer);
}

inline std::string node_display_name_for_info(const chat::ConversationId& conv,
                                              const chat::contacts::PeerDirectoryItem* node)
{
    if (node)
    {
        if (!node->display_name.empty())
        {
            return node->display_name;
        }
        if (node->long_name[0] != '\0')
        {
            return node->long_name;
        }
        if (node->short_name[0] != '\0')
        {
            return node->short_name;
        }
    }
    return base_conversation_name(conv);
}

inline void normalizeConversationNames(std::vector<chat::ConversationMeta>& convs)
{
    for (auto& conv : convs)
    {
        if (conv.id.channel == chat::ChannelId::TEAM)
        {
            continue;
        }

        const std::string reticulum_name =
            reticulum_contact_display_name(conv.id);
        if (!reticulum_name.empty())
        {
            conv.name = reticulum_name;
        }
        else if (conv.name.empty())
        {
            conv.name = base_conversation_name(conv.id);
        }
    }

    for (auto& conv : convs)
    {
        if (conv.id.channel == chat::ChannelId::TEAM)
        {
            continue;
        }

        int channel_variant_count = 0;
        for (const auto& other : convs)
        {
            if (other.id.channel == chat::ChannelId::TEAM)
            {
                continue;
            }
            if (other.id.protocol != conv.id.protocol)
            {
                continue;
            }
            if (!same_conversation_party(other.id, conv.id))
            {
                continue;
            }
            channel_variant_count++;
        }

        if (channel_variant_count > 1)
        {
            conv.name += " (";
            conv.name += channel_display_name(conv.id.protocol, conv.id.channel);
            conv.name += ")";
        }
    }
}

inline std::string displayName(const chat::ConversationId& conv, const std::vector<chat::ConversationMeta>& cached)
{
    if (conv.channel == chat::ChannelId::TEAM)
    {
        return "Team";
    }

    for (const auto& item : cached)
    {
        if (item.id == conv && !item.name.empty())
        {
            const std::string reticulum_name =
                reticulum_contact_display_name(conv);
            return reticulum_name.empty() ? item.name : reticulum_name;
        }
    }

    return base_conversation_name(conv);
}

inline auto receiveProgress()
{
    return ::platform::ui::reticulum_receive::snapshot();
}

inline bool cancelIncoming()
{
    return ::platform::ui::reticulum_receive::cancel();
}

template <class Visit>
void visitDetails(const chat::ConversationId& conv, Visit visit)
{
    auto& contact_service = app::messagingFacade().getContactService();
    chat::contacts::PeerDirectoryItem addressed{};
    const chat::contacts::PeerDirectoryItem* node = nullptr;
    if (has_reticulum_destination(conv))
    {
        const auto target = chat::peer_commands::historyTarget(conv);
        if (chat::peer_commands::readDetails(contact_service, target, addressed)) node = &addressed;
    }
    else if (!chat::infra::isReticulumMeshProtocol(conv.protocol) && conv.peer)
    {
        node = contact_service.getPeerByNodeId(conv.peer);
    }
    const uint32_t node_id = node ? node->node_id : conv.peer;
    const std::string display_name = node_display_name_for_info(conv, node);

    char node_id_text[16] = {};
    std::snprintf(node_id_text,
                  sizeof(node_id_text),
                  "%08lX",
                  static_cast<unsigned long>(node_id));

    char peer_text[16] = {};
    std::snprintf(peer_text,
                  sizeof(peer_text),
                  "%08lX",
                  static_cast<unsigned long>(conv.peer));

    visit("Display Name", display_name.c_str());
    visit("Protocol", protocol_short_label(conv.protocol));
    if (has_reticulum_destination(conv))
    {
        const ::ui::presentation_sources::peer_commands::AddressLabels address(
            node ? node->reticulum_identity : conv.reticulum_identity);
        visit("LXMF Address", address.destination);
        visit("Identity Hash", address.identity);
        visit("Node ID", node_id != 0 ? node_id_text : "--");
        if (node && node->hops_away != 0xFF)
        {
            char hops[16] = {};
            std::snprintf(hops, sizeof(hops), "%u", static_cast<unsigned>(node->hops_away));
            visit("Hops", hops);
        }
    }
    else
    {
        visit("Peer", peer_text);
        visit("Node ID", node_id != 0 ? node_id_text : "--");
    }
}
} // namespace chat::ui::mesh
