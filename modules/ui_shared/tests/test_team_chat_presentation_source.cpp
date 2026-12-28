#include "platform/ui/team_ui_chat_log_store.h"
#include "platform/ui/team_ui_snapshot_store.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "team/protocol/team_chat.h"
#include "team/protocol/team_location_marker.h"
#include "ui/presentation_sources/team_chat_presentation_source.h"
#include "ui/presentation_sources/team_identity.h"

#include <cassert>
#include <cstring>
#include <vector>

namespace
{

team::TeamId testTeamId()
{
    team::TeamId id{};
    id[0] = 0xA1;
    id[1] = 0xB2;
    id[2] = 0xC3;
    id[3] = 0xD4;
    return id;
}

team::ui::TeamUiSnapshot makeSnapshot()
{
    team::ui::TeamUiSnapshot snap;
    snap.in_team = true;
    snap.has_team_id = true;
    snap.team_id = testTeamId();
    snap.team_name = "Alpha";
    snap.has_team_psk = true;
    snap.team_chat_unread = 2;

    team::ui::TeamMemberUi member;
    member.node_id = 0x12345678;
    member.name = "Ada";
    snap.members.push_back(member);
    return snap;
}

ui::chat::ChatWorkspaceSnapshot buildSnapshot(
    ui::presentation_sources::TeamChatPresentationSource& source,
    ui::chat::ConversationId selected = {})
{
    ui::chat::ChatWorkspaceRequest request;
    request.selected = selected;

    ui::chat::ChatWorkspaceSnapshot snapshot;
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.header.valid);
    return snapshot;
}

bool contains(const ui::FixedText<160>& text, const char* needle)
{
    return std::strstr(text.c_str(), needle) != nullptr;
}

const ui::chat::ConversationLocationParticipant* findLocationParticipant(
    const ui::chat::ChatWorkspaceSnapshot& snapshot,
    uint32_t node_id)
{
    for (size_t i = 0; i < snapshot.location_participant_count; ++i)
    {
        if (snapshot.location_participants[i].node_id == node_id)
        {
            return &snapshot.location_participants[i];
        }
    }
    return nullptr;
}

} // namespace

int main()
{
    team::ui::ITeamUiSnapshotStore& store = team::ui::team_ui_snapshot_store();
    store.clear();

    const team::ui::TeamUiSnapshot snap = makeSnapshot();
    store.save(snap);
    assert(team::ui::team_ui_posring_append(
        snap.team_id,
        0x12345678,
        312345678,
        1219876543,
        42,
        0,
        100));

    assert(team::ui::team_ui_chat_log_store().appendText(
        snap.team_id, 0x12345678, true, 100, "hello team"));

    team::proto::TeamChatLocation loc;
    loc.lat_e7 = 312345678;
    loc.lon_e7 = 1219876543;
    loc.source = static_cast<uint8_t>(team::proto::TeamLocationMarkerIcon::Rally);
    std::vector<uint8_t> location_payload;
    assert(team::proto::encodeTeamChatLocation(loc, location_payload));
    assert(team::ui::team_ui_chat_log_store().appendStructured(
        snap.team_id,
        0,
        false,
        101,
        team::proto::TeamChatType::Location,
        location_payload));

    team::proto::TeamChatCommand command;
    command.cmd_type = team::proto::TeamCommandType::Hold;
    command.note = "wait";
    std::vector<uint8_t> command_payload;
    assert(team::proto::encodeTeamChatCommand(command, command_payload));
    assert(team::ui::team_ui_chat_log_store().appendStructured(
        snap.team_id,
        0x12345678,
        true,
        102,
        team::proto::TeamChatType::Command,
        command_payload));

    ui::presentation_sources::TeamChatPresentationSource source(
        store,
        team::ui::team_ui_chat_log_store());
    std::vector<team::ui::TeamChatLogEntry> persisted;
    auto& log = team::ui::team_ui_chat_log_store();
    assert(log.loadRecent(snap.team_id, 3, persisted) && persisted.size() == 3);
    uint32_t after = 99;
    assert(log.countIncomingAfter(snap.team_id, persisted.front().local_id, after) && after == 1);
    assert(!log.countIncomingAfter(snap.team_id, persisted[1].local_id, after));
    assert(log.countIncomingAfter(snap.team_id, persisted.back().local_id, after) && !after);
    const auto first_id = persisted.front().local_id;
    size_t total = 0;
    assert(log.loadPage(snap.team_id, 2, 1, persisted, total) && total == 3);
    assert(persisted.size() == 1 && persisted[0].local_id == first_id);

    ui::chat::ChatWorkspaceSnapshot overview = buildSnapshot(source);
    assert(overview.conversation_count == 1);
    assert(overview.conversations[0].kind == ui::chat::ConversationKind::Team);
    assert(overview.conversations[0].protocol ==
           ui::chat::ChatProtocolKind::TrailMate);
    assert(std::strcmp(overview.conversations[0].title.c_str(), "Alpha") == 0);
    assert(overview.conversations[0].unread_count == 2);
    assert(overview.conversations[0].last_timestamp == 102);
    assert(overview.message_count == 0);

    const ui::chat::ConversationId team_id = overview.conversations[0].id;
    ui::chat::ConversationRow recent;
    assert(source.recentConversation(recent));
    const auto& listed = overview.conversations[0];
    assert(recent.id == team_id && recent.unread_count == listed.unread_count);
    assert(recent.last_timestamp == listed.last_timestamp && recent.last_delivery == listed.last_delivery);
    assert(!std::strcmp(recent.title.c_str(), listed.title.c_str()));
    assert(!std::strcmp(recent.subtitle.c_str(), listed.subtitle.c_str()));

    auto restricted = snap;
    restricted.has_team_psk = false;
    store.save(restricted);
    assert(source.recentConversation(recent));
    assert(!buildSnapshot(source, team_id).can_send);
    for (auto flag : {&team::ui::TeamUiSnapshot::pending_join, &team::ui::TeamUiSnapshot::kicked_out})
    {
        restricted = snap;
        restricted.*flag = true;
        store.save(restricted);
        assert(!ui::presentation_sources::isCurrentTeam(team_id, store));
        assert(ui::presentation_sources::teamChatUnread(restricted) == 0);
        assert(!source.recentConversation(recent) && !recent.id.isValid() && !recent.unread_count);
        assert(!buildSnapshot(source).conversation_count);
    }
    store.save(snap);
    ui::chat::ChatWorkspaceSnapshot selected = buildSnapshot(source, team_id);
    assert(selected.selected_conversation == team_id);
    assert(team_id.primary == 0xD4C3B2A1 && !team_id.secondary);
    assert(!std::strcmp(selected.workspace_title.c_str(), "Alpha"));
    assert(selected.messages[0].ref.kind == ui::chat::MessageKind::Text);
    assert(selected.messages[1].ref.kind == ui::chat::MessageKind::SharedLocation);
    assert(selected.messages[2].ref.kind == ui::chat::MessageKind::Command);
    assert(selected.conversation_count == 1);
    assert(selected.conversations[0].selected);
    assert(selected.message_count == 3);
    assert(selected.can_send);
    assert(selected.composer_enabled);
    assert(selected.location_participant_count == 1);
    const auto* member_location =
        findLocationParticipant(selected, 0x12345678);
    assert(member_location != nullptr);
    assert(member_location->valid);
    assert(member_location->lat > 31.23 && member_location->lat < 31.24);
    assert(member_location->lon > 121.98 && member_location->lon < 121.99);

    assert(selected.messages[0].conversation.kind ==
           ui::chat::ConversationKind::Team);
    assert(selected.messages[0].delivery ==
           ui::chat::MessageDeliveryState::Received);
    assert(selected.messages[0].ref.origin ==
           ui::chat::MessageOrigin::RemoteStored);
    assert(selected.messages[0].sender_node_id == 0x12345678);
    assert(std::strcmp(selected.messages[0].sender_label.c_str(), "Ada") == 0);
    assert(std::strcmp(selected.messages[0].text.c_str(), "hello team") == 0);
    assert(selected.messages[0].sender_explicit);
    assert(selected.messages[0].content_title.empty() && selected.messages[0].content_badge.empty());

    assert(selected.messages[1].outgoing);
    assert(selected.messages[1].sender_node_id == 0);
    assert(selected.messages[1].delivery ==
           ui::chat::MessageDeliveryState::Sent);
    assert(selected.messages[1].ref.origin ==
           ui::chat::MessageOrigin::LocalStored);
    assert(contains(selected.messages[1].text, "Rally"));
    assert(contains(selected.messages[1].text, "31.23457"));
    assert(!std::strcmp(selected.messages[1].content_badge.c_str(), "Marker"));
    assert(!std::strcmp(selected.messages[1].content_title.c_str(), "Rally"));

    assert(!selected.messages[2].outgoing);
    assert(contains(selected.messages[2].text, "Command: Hold"));
    assert(contains(selected.messages[2].text, "wait"));
    assert(!std::strcmp(selected.messages[2].content_badge.c_str(), "Command"));
    assert(!std::strcmp(selected.messages[2].content_title.c_str(), "Command"));

    // Keep unrecognized or damaged history readable without reinterpreting
    // its bytes as instructions or discarding surrounding valid messages.
    assert(log.appendStructured(snap.team_id, 1, true, 103, static_cast<team::proto::TeamChatType>(99), {0x01, 0x02}));
    assert(log.appendStructured(snap.team_id, 1, true, 104, team::proto::TeamChatType::Command, {0x03}));
    assert(log.appendText(snap.team_id, 1, true, 105, "still readable"));
    const auto history = buildSnapshot(source, team_id);
    assert(history.message_count == 6);
    for (const auto index : {3, 4})
    {
        const auto& row = history.messages[index];
        assert(row.ref.kind == ui::chat::MessageKind::Unsupported && !row.retry_allowed);
        assert(!row.text.empty() && row.content_title.empty() && row.content_badge.empty());
    }
    assert(history.messages[5].ref.kind == ui::chat::MessageKind::Text);
    assert(!std::strcmp(history.messages[5].text.c_str(), "still readable"));

    auto other = snap;
    other.team_id[7] = 0x80;
    store.save(other);
    assert(!ui::presentation_sources::isCurrentTeam(team_id, store));
    ui::chat::ChatWorkspaceRequest stale;
    stale.selected = team_id;
    assert(!source.buildChatWorkspaceSnapshot(stale, selected));
    assert(!selected.header.valid && !selected.conversation_count && !selected.message_count && !selected.can_send);
    const auto current = buildSnapshot(source);
    assert(current.conversations[0].id.primary == team_id.primary);
    assert(current.conversations[0].id.secondary == 0x80000000u);
    assert(current.conversations[0].id != team_id);
    assert(source.recentConversation(recent));
    assert(recent.id == current.conversations[0].id && recent.last_timestamp == 0);
    assert(!std::strcmp(recent.subtitle.c_str(), "No messages"));
    using team::ui::TeamKeyEventType;
    assert(team::ui::retainedTeamUnread(true, other.team_id, true, other.team_id, 2) == 2);
    assert(!team::ui::retainedTeamUnread(true, other.team_id, true, snap.team_id, 2));
    assert(!team::ui::retainedTeamUnread(true, other.team_id, false, other.team_id, 2));
    assert(team::ui::team_ui_save_keys_now(other.team_id, 9, other.team_psk));
    assert(team::ui::team_ui_append_key_event(other.team_id, TeamKeyEventType::EpochRotated, 3, 20, nullptr, 0));
    team::ui::TeamUiSnapshot owner;
    assert(store.load(owner) && owner.team_chat_unread == 2 && owner.has_team_psk && !owner.members.empty());
    assert(!team::ui::team_ui_save_keys_now(snap.team_id, 11, snap.team_psk));
    assert(!team::ui::team_ui_append_key_event(snap.team_id, TeamKeyEventType::MemberKicked, 4, 21, nullptr, 0));
    assert(store.load(owner) && owner.team_id == other.team_id && owner.team_chat_unread == 2);
    assert(team::ui::team_ui_append_key_event(snap.team_id, TeamKeyEventType::TeamCreated, 1, 22, nullptr, 0));
    assert(store.load(owner) && owner.team_id == snap.team_id && !owner.team_chat_unread);
    assert(!owner.has_team_psk && owner.members.empty() && !owner.security_round);
    store.clear();
    assert(!source.recentConversation(recent) && !recent.id.isValid());
    assert(!source.buildChatWorkspaceSnapshot(stale, selected));
    return 0;
}
