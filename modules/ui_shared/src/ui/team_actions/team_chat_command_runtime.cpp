#include "ui/team_actions/team_chat_command_runtime.h"

#include "platform/ui/team_ui_chat_log_store.h"
#include "platform/ui/team_ui_snapshot_store.h"
#include "sys/clock.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/runtime/ui_feedback.h"

#include <atomic>

namespace ui::team_actions
{
namespace
{

// Shared across views, temporary Hostlink adapters and protocols for this
// process. Zero is reserved; relaxed atomics need no lock or background owner.
std::atomic<uint32_t> next_message_id{1};
static_assert(std::atomic<uint32_t>::is_always_lock_free,
              "Team IDs must not introduce a hidden locking allocation");

uint32_t allocateMessageId()
{
    uint32_t id = next_message_id.fetch_add(1, std::memory_order_relaxed);
    if (id == 0)
    {
        id = next_message_id.fetch_add(1, std::memory_order_relaxed);
    }
    return id;
}

} // namespace

TeamChatCommandRuntime::TeamChatCommandRuntime(
    ::team::ui::ITeamUiSnapshotStore& snapshots,
    ::team::ui::ITeamUiChatLogStore& history,
    ::ui::presentation_sources::ITeamChatCommandPort* port,
    uint8_t channel)
    : snapshots_(snapshots), history_(history), port_(port), channel_(channel)
{
}

uint32_t TeamChatCommandRuntime::timestamp()
{
    const uint32_t epoch = sys::epoch_seconds_now();
    return epoch >= 1577836800U ? epoch : sys::millis_now() / 1000U;
}

ui::UiActionResult TeamChatCommandRuntime::sendText(const char* text, size_t length,
                                                    uint32_t* message_id, const ui::chat::ConversationId* expected_team)
{
    if (message_id) *message_id = 0;
    if (!text || length == 0)
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }
    ::team::ui::TeamUiSnapshot snapshot;
    if (!prepare(snapshot, expected_team)) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    ::team::proto::TeamChatMessage message;
    message.header.type = ::team::proto::TeamChatType::Text;
    message.payload.assign(text, text + length);
    return send(message, snapshot.team_id, message_id);
}

bool TeamChatCommandRuntime::isCurrentTeam(const ui::chat::ConversationId& id) const
{
    return ui::presentation_sources::isCurrentTeam(id, snapshots_);
}

bool TeamChatCommandRuntime::prepare(::team::ui::TeamUiSnapshot& snapshot, const ui::chat::ConversationId* expected_team)
{
    return port_ && snapshots_.load(snapshot) && snapshot.has_team_id && snapshot.has_team_psk &&
           (!expected_team || ui::presentation_sources::isCurrentTeam(*expected_team, snapshot)) &&
           port_->setKeysFromPsk(snapshot.team_id, snapshot.security_round,
                                 snapshot.team_psk.data(), snapshot.team_psk.size());
}

ui::UiActionResult TeamChatCommandRuntime::sendLocation(const ::team::proto::TeamChatLocation& location, const ui::chat::ConversationId* expected_team)
{
    ::team::ui::TeamUiSnapshot snapshot;
    if (!prepare(snapshot, expected_team)) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    ::team::proto::TeamChatMessage message;
    message.header.type = ::team::proto::TeamChatType::Location;
    message.header.ts = location.ts;
    if (!::team::proto::encodeTeamChatLocation(location, message.payload))
        return ui::UiActionResult::fail(ui::UiActionFailure::Rejected);
    return send(message, snapshot.team_id);
}

ui::UiActionResult TeamChatCommandRuntime::sendCommand(const ::team::proto::TeamChatCommand& command, const ui::chat::ConversationId* expected_team)
{
    ::team::ui::TeamUiSnapshot snapshot;
    if (!prepare(snapshot, expected_team)) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    ::team::proto::TeamChatMessage message;
    message.header.type = ::team::proto::TeamChatType::Command;
    if (!::team::proto::encodeTeamChatCommand(command, message.payload))
        return ui::UiActionResult::fail(ui::UiActionFailure::Rejected);
    return send(message, snapshot.team_id);
}

ui::UiActionResult TeamChatCommandRuntime::send(::team::proto::TeamChatMessage& message,
                                                const ::team::TeamId& team_id,
                                                uint32_t* message_id)
{
    message.header.msg_id = allocateMessageId();
    if (message.header.ts == 0) message.header.ts = timestamp();
    if (!port_->sendTeamChat(message, channel_))
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::Rejected);
    }
    if (message_id) *message_id = message.header.msg_id;
    if (!history_.appendStructured(team_id, 0, false, message.header.ts,
                                   message.header.type, message.payload))
    {
        (void)::ui::feedback::show_notice({"Sent, but history was not saved", 5000,
                                           ::ui::feedback::Severity::Warning});
        // Transport success must not turn into a retry and duplicate send.
        return {true, ui::UiActionFailure::StorageError};
    }
    return ui::UiActionResult::success();
}

ui::UiActionResult TeamChatCommandRuntime::markReadThrough(const ui::chat::ConversationId& expected_team, uint64_t through)
{
    ::team::ui::TeamUiSnapshot snapshot;
    if (!through || !snapshots_.load(snapshot) || !ui::presentation_sources::isCurrentTeam(expected_team, snapshot))
        return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    uint32_t remaining = 0;
    if (!history_.countIncomingAfter(snapshot.team_id, through, remaining) ||
        !snapshots_.commitChatRead(snapshot, remaining))
        return ui::UiActionResult::fail(ui::UiActionFailure::StorageError);
    return ui::UiActionResult::success();
}

} // namespace ui::team_actions
