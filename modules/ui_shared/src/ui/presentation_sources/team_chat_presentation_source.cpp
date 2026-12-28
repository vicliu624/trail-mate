#include "ui/presentation_sources/team_chat_presentation_source.h"

#include "platform/ui/team_ui_chat_log_store.h"
#include "platform/ui/team_ui_snapshot_store.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/presentation_sources/team_position_view.h"
#include "ui/team_presentation/team_member_label.h"
#include "ui/team_presentation/team_rich_payload_projector.h"
#include "ui_presentation/common/fixed_text.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace ui::presentation_sources
{
namespace
{

constexpr std::size_t kMaxMessageRows = ::ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
constexpr double kCoordinateScale = 10000000.0;

const char* teamTitle(const ::team::ui::TeamUiSnapshot& snap)
{
    return snap.team_name.empty() ? "Team" : snap.team_name.c_str();
}

template <size_t N>
void copyTeamLabel(ui::FixedText<N>& out, const char* text)
{
    size_t size = 0;
    while (size + 1 < N && text[size]) ++size;
    while (size && (static_cast<unsigned char>(text[size]) & 0xC0U) == 0x80U) --size;
    for (size_t i = 0; i < size; ++i) out.data[i] = text[i];
    out.data[size] = '\0';
}

bool projectTeamConversation(::team::ui::ITeamUiSnapshotStore& snapshots,
                             ::team::ui::ITeamUiChatLogStore& log,
                             const ui::chat::ConversationId& selected,
                             ::team::ui::TeamUiSnapshot& snap,
                             std::vector<::team::ui::TeamChatLogEntry>& entries,
                             ui::chat::ConversationRow& row,
                             ui::chat::ChatWorkspaceSnapshot* page = nullptr,
                             std::size_t offset = 0)
{
    ui::chat::resetConversationRow(row);
    if (!snapshots.load(snap) || !canReadTeamChat(snap)) return false;
    const auto id = teamConversationId(snap.team_id);
    if (selected.isValid() && selected != id) return false;

    row.id = id;
    row.kind = id.kind;
    row.protocol = id.protocol;
    row.unread_count = teamChatUnread(snap);
    row.selected = selected == id;
    copyTeamLabel(row.title, teamTitle(snap));
    ui::copyText(row.subtitle, "No messages");
    std::size_t total = 0;
    // The list preview always describes the newest record, even while
    // paging through older messages in the selected conversation.
    if (!row.selected || offset)
    {
        if (!log.loadRecent(snap.team_id, 1U, entries)) entries.clear();
    }
    else if (!log.loadPage(snap.team_id, 0, kMaxMessageRows, entries, total)) entries.clear();
    if (!entries.empty())
    {
        const auto& last = entries.back();
        ::ui::team_presentation::TeamRichPayloadDisplay display;
        (void)::ui::team_presentation::TeamRichPayloadProjector{}.project(last, display);
        copyTeamLabel(row.subtitle, display.summary.c_str());
        row.last_timestamp = last.ts;
        row.last_delivery = last.incoming ? ui::chat::MessageDeliveryState::Received
                                          : ui::chat::MessageDeliveryState::Sent;
    }
    if (row.selected && page)
    {
        if (offset && !log.loadPage(snap.team_id, offset, kMaxMessageRows, entries, total)) entries.clear();
        page->message_offset = static_cast<uint16_t>(offset);
        page->message_total_count = static_cast<uint16_t>(total > UINT16_MAX ? UINT16_MAX : total);
        page->has_newer_messages = offset > 0;
        page->has_older_messages = total > offset + entries.size();
    }
    return true;
}

void copyTimeLabel(ui::FixedText<24>& out, uint32_t timestamp)
{
    if (timestamp == 0)
    {
        out.clear();
        return;
    }

    char buffer[24]{};
    std::snprintf(buffer, sizeof(buffer), "%lu",
                  static_cast<unsigned long>(timestamp));
    ui::copyText(out, buffer);
}

void copySenderLabel(ui::FixedText<32>& out,
                     const ::team::ui::TeamUiSnapshot& snap,
                     const ::team::ui::TeamChatLogEntry& entry)
{
    if (!entry.incoming)
    {
        ui::copyText(out, "Me");
        return;
    }

    for (const auto& member : snap.members)
    {
        if (member.node_id == entry.peer_id && !member.name.empty())
        {
            copyTeamLabel(out, member.name.c_str());
            return;
        }
    }

    char buffer[16]{};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%04lX",
                  static_cast<unsigned long>(entry.peer_id & 0xFFFFU));
    ui::copyText(out, buffer);
}

void appendTeamLocationParticipants(ui::chat::ChatWorkspaceSnapshot& out,
                                    const ::team::ui::TeamUiSnapshot& snap)
{
    if (!snap.in_team || !snap.has_team_id)
    {
        return;
    }

    std::vector<::team::ui::TeamPosSample> samples;
    if (!::team::ui::team_ui_posring_load_latest(snap.team_id, samples))
    {
        return;
    }

    for (const auto& sample : samples)
    {
        if (!visibleTeamMemberPosition(snap, sample))
        {
            continue;
        }

        const double lat = static_cast<double>(sample.lat_e7) / kCoordinateScale;
        const double lon = static_cast<double>(sample.lon_e7) / kCoordinateScale;
        if (out.location_participant_count >=
            ui::chat::ChatWorkspaceSnapshot::kMaxLocationParticipants)
        {
            out.location_participants_truncated = true;
            break;
        }

        auto& participant =
            out.location_participants[out.location_participant_count++];
        participant.node_id = sample.member_id;
        participant.lat = lat;
        participant.lon = lon;
        participant.timestamp = sample.ts;
        participant.valid = true;
        participant.self = false;
        const std::string label =
            ::ui::team_presentation::shortTeamMemberLabel(sample.member_id);
        ui::copyText(participant.label, label.c_str());
    }
}

} // namespace

TeamChatPresentationSource::TeamChatPresentationSource(
    ::team::ui::ITeamUiSnapshotStore& snapshot_store,
    ::team::ui::ITeamUiChatLogStore& chat_log_store)
    : snapshot_store_(snapshot_store),
      chat_log_store_(chat_log_store)
{
}

bool TeamChatPresentationSource::recentConversation(ui::chat::ConversationRow& out) const
{
    ::team::ui::TeamUiSnapshot snap;
    std::vector<::team::ui::TeamChatLogEntry> entries;
    return projectTeamConversation(snapshot_store_, chat_log_store_, {}, snap, entries, out);
}

bool TeamChatPresentationSource::buildChatWorkspaceSnapshot(
    const ui::chat::ChatWorkspaceRequest& request,
    ui::chat::ChatWorkspaceSnapshot& out) const
{
    (void)request.conversation_offset;

    ui::chat::resetChatWorkspaceSnapshot(out);
    out.header.version = 1;
    ui::copyText(out.workspace_title, "Team");
    ui::copyText(out.composer_placeholder, "Team message");

    ::team::ui::TeamUiSnapshot snap;
    std::vector<::team::ui::TeamChatLogEntry> entries;
    auto& conversation = out.conversations[0];
    if (!projectTeamConversation(snapshot_store_, chat_log_store_, request.selected, snap, entries, conversation,
                                 &out, request.message_offset))
    {
        out.header.valid = !request.selected.isValid();
        return out.header.valid;
    }

    const auto team_id = conversation.id;
    out.header.valid = true;
    out.selected_conversation = request.selected;

    out.conversation_count = 1;
    if (request.selected != team_id)
    {
        return true;
    }

    copyTeamLabel(out.workspace_title, teamTitle(snap));
    out.can_send = snap.has_team_psk;
    out.composer_enabled = out.can_send;
    appendTeamLocationParticipants(out, snap);
    out.message_count =
        entries.size() < kMaxMessageRows ? entries.size() : kMaxMessageRows;

    ::ui::team_presentation::TeamRichPayloadProjector projector;
    for (std::size_t i = 0; i < out.message_count; ++i)
    {
        const ::team::ui::TeamChatLogEntry& entry = entries[i];
        ::ui::team_presentation::TeamRichPayloadDisplay display;
        (void)projector.project(entry, display);
        ui::chat::MessageRow& row = out.messages[i];
        row.conversation = team_id;
        row.outgoing = !entry.incoming;
        row.sender_node_id = entry.incoming ? entry.peer_id : 0;
        row.sender_explicit = entry.incoming;
        row.delivery = entry.incoming ? ui::chat::MessageDeliveryState::Received
                                      : ui::chat::MessageDeliveryState::Sent;
        row.failure = ui::chat::MessageFailureKind::None;
        row.ref.origin = entry.incoming ? ui::chat::MessageOrigin::RemoteStored
                                        : ui::chat::MessageOrigin::LocalStored;
        row.ref.local_id = entry.local_id;
        row.ref.kind = display.kind;
        row.text = display.summary;
        row.content_title = display.title;
        row.content_badge = display.badge;
        copyTimeLabel(row.time_label, entry.ts);
        copySenderLabel(row.sender_label, snap, entry);
    }

    return true;
}

} // namespace ui::presentation_sources
