#pragma once

#include "../../../../core_communication/include/communication/peer.h"
#include "ui/presentation_sources/team_access.h"
#include "ui_presentation/chat/chat_identity.h"

namespace ui::presentation_sources
{
inline ::ui::chat::ConversationId teamConversationId(const ::team::TeamId& team)
{
    static_assert(::team::proto::kTeamIdSize == 8);
    ::ui::chat::ConversationId id;
    id.kind = ::ui::chat::ConversationKind::Team;
    id.protocol = ::ui::chat::ChatProtocolKind::TrailMate;
    for (unsigned i = 0; i < 4; ++i)
    {
        id.primary |= static_cast<uint32_t>(team[i]) << (8 * i);
        id.secondary |= static_cast<uint32_t>(team[4 + i]) << (8 * i);
    }
    return id;
}

inline ::communication::business::PeerKey teamMemberKey(const ::team::TeamId& team, uint32_t member)
{
    if (!member || member == UINT32_MAX) return {};
    uint8_t address[12];
    static_assert(::team::proto::kTeamIdSize == 8);
    memcpy(address, team.data(), 8);
    for (unsigned i = 0; i < 4; ++i) address[8 + i] = static_cast<uint8_t>(member >> (8 * i));
    return ::communication::business::PeerKey::fromBytes(::ui::chat::ChatProtocolKind::TrailMate,
                                                         address, sizeof(address));
}

inline bool teamMemberPeer(const ::team::ui::TeamUiSnapshot& snapshot, uint32_t member,
                           ::communication::business::Peer& out)
{
    out = {};
    if (!canReadTeamChat(snapshot)) return false;
    for (const auto& row : snapshot.members)
    {
        if (row.node_id != member) continue;
        out.key = teamMemberKey(snapshot.team_id, member);
        if (!out.key.isValid()) return false;
        out.stable = true;
        out.heard_at = row.last_seen_s;
        out.addressing = ::communication::business::PeerAddressing::Shared;
        out.capabilities.details = true;
        out.capabilities.message = snapshot.has_team_psk;
        return true;
    }
    return false;
}

inline uint16_t teamChatUnread(const ::team::ui::TeamUiSnapshot& snapshot)
{
    if (!canReadTeamChat(snapshot)) return 0;
    return static_cast<uint16_t>(snapshot.team_chat_unread > UINT16_MAX ? UINT16_MAX : snapshot.team_chat_unread);
}

inline bool isCurrentTeam(const ::ui::chat::ConversationId& id, const ::team::ui::TeamUiSnapshot& snapshot)
{
    return canReadTeamChat(snapshot) && id == teamConversationId(snapshot.team_id);
}

inline bool isCurrentTeam(const ::ui::chat::ConversationId& id, ::team::ui::ITeamUiSnapshotStore& store)
{
    ::team::ui::TeamUiSnapshot snapshot;
    return store.load(snapshot) && isCurrentTeam(id, snapshot);
}

inline bool isCurrentTeam(const ::ui::chat::ConversationId& id)
{
    return isCurrentTeam(id, ::team::ui::team_ui_snapshot_store());
}
} // namespace ui::presentation_sources
