#include "platform/ui/team_ui_chat_log_store.h"
#include "platform/ui/team_ui_snapshot_store.h"
#include "ui/presentation_sources/team_chat_action_sink.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui/team_actions/team_action_runtime_sink.h"
#include "ui/team_actions/team_chat_command_runtime.h"
#include "ui_feedback_capture.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <thread>

namespace
{

struct Snapshots final : team::ui::ITeamUiSnapshotStore
{
    team::ui::TeamUiSnapshot value;
    bool writable = true;
    Snapshots()
    {
        value.in_team = value.has_team_id = value.has_team_psk = true;
        value.team_id[0] = 42;
    }
    bool load(team::ui::TeamUiSnapshot& out) override
    {
        out = value;
        return true;
    }
    void save(const team::ui::TeamUiSnapshot& in) override
    {
        if (writable) value = in;
    }
    void clear() override { value = {}; }
};

struct History final : team::ui::ITeamUiChatLogStore
{
    unsigned appends = 0;
    bool saved = true;
    bool appendText(const team::TeamId&, uint32_t, bool, uint32_t, const std::string&) override { return false; }
    bool appendStructured(const team::TeamId&, uint32_t, bool, uint32_t,
                          team::proto::TeamChatType, const std::vector<uint8_t>&) override
    {
        ++appends;
        return saved;
    }
    bool loadRecent(const team::TeamId&, size_t, std::vector<team::ui::TeamChatLogEntry>&) override { return true; }
    bool countIncomingAfter(const team::TeamId&, uint64_t through, uint32_t& remaining) override
    {
        remaining = 0;
        return through == 42;
    }
};

struct Port final : ui::presentation_sources::ITeamChatCommandPort
{
    bool accepted = true;
    bool keys = true;
    unsigned sends = 0;
    team::proto::TeamChatMessage last;
    bool setKeysFromPsk(const team::TeamId&, uint32_t, const uint8_t*, size_t) override { return keys; }
    bool sendTeamChat(const team::proto::TeamChatMessage& message, uint8_t channel) override
    {
        assert(channel == 2);
        ++sends;
        last = message;
        return accepted;
    }
};

ui::chat::SendMessageView textView(const char* text, size_t length)
{
    ui::chat::SendMessageView view;
    view.conversation = ui::presentation_sources::teamConversationId(::team::TeamId{42});
    view.text = text;
    view.text_len = length;
    return view;
}

void sharedSequenceAndOutcomes()
{
    Snapshots snapshots;
    History history;
    Port port;
    ui::presentation_sources::TeamChatActionSink text(snapshots, history, &port);
    ui::team_actions::TeamActionRuntimeSink actions(snapshots, history, &port);
    assert(text.sendMessage(textView("first", 5)).ok);
    uint32_t previous = port.last.header.msg_id;
    assert(previous != 0);

    ui::team_actions::TeamActionRequest marker;
    marker.kind = ui::team_actions::TeamActionKind::LocationMarker;
    marker.location.lat = 31;
    marker.location.lon = 121;
    marker.location.marker_icon = 1;
    assert(actions.sendTeamAction(marker).ok);
    assert(port.last.header.msg_id == previous + 1);
    previous = port.last.header.msg_id;

    // Recreating a presentation adapter must not restart its sequence.
    ui::presentation_sources::TeamChatActionSink reopened(snapshots, history, &port);
    assert(reopened.sendMessage(textView("again", 5)).ok);
    assert(port.last.header.msg_id == previous + 1);
    previous = port.last.header.msg_id;

    // Hostlink uses a temporary runtime and a separate port, with the same ID owner.
    Port hostlink_port;
    ui::team_actions::TeamChatCommandRuntime hostlink(snapshots, history, &hostlink_port);
    const char bytes[] = {'a', 'b', '\0', 'c', 'd'};
    uint32_t recorded_id = 0;
    assert(hostlink.sendText(bytes, sizeof(bytes), &recorded_id).ok);
    assert(recorded_id == previous + 1 && recorded_id == hostlink_port.last.header.msg_id);
    assert(hostlink_port.last.payload.size() == sizeof(bytes));
    assert(std::memcmp(hostlink_port.last.payload.data(), bytes, sizeof(bytes)) == 0);

    history.saved = false;
    test::feedback::notices().clear();
    const auto check_storage = [](ui::UiActionResult result)
    {
        assert(result.ok && result.failure == ui::UiActionFailure::StorageError);
        assert(test::feedback::notices().back().text == "Sent, but history was not saved");
        assert(test::feedback::notices().back().severity == ui::feedback::Severity::Warning);
    };
    check_storage(text.sendMessage(textView("text", 4)));
    check_storage(actions.sendTeamAction(marker));
    ui::team_actions::TeamActionRequest share;
    share.kind = ui::team_actions::TeamActionKind::LocationShare;
    share.location_share.lat = 31;
    share.location_share.lon = 121;
    check_storage(actions.sendTeamAction(share));
    ui::team_actions::TeamActionRequest command;
    command.kind = ui::team_actions::TeamActionKind::Command;
    command.command.kind = ui::team_actions::TeamCommandKind::Hold;
    command.command.lat = 31;
    command.command.lon = 121;
    check_storage(actions.sendTeamAction(command));
    check_storage(hostlink.sendText("hostlink", 8, &recorded_id));
    assert(recorded_id == hostlink_port.last.header.msg_id);
    assert(test::feedback::notices().size() == 5);

    const unsigned before = history.appends;
    port.accepted = false;
    const auto rejected = actions.sendTeamAction(marker);
    assert(!rejected.ok && rejected.failure == ui::UiActionFailure::Rejected);
    assert(history.appends == before && test::feedback::notices().size() == 5);
    port.keys = false;
    const unsigned sends = port.sends;
    assert(text.sendMessage(textView("blocked", 7)).failure == ui::UiActionFailure::NotReady);
    assert(port.sends == sends && history.appends == before);
    recorded_id = 123;
    assert(hostlink.sendText(nullptr, 1, &recorded_id).failure == ui::UiActionFailure::InvalidInput);
    assert(recorded_id == 0);
}

void concurrentTemporarySenders()
{
    std::array<uint32_t, 32> ids{};
    const auto send = [&](size_t begin)
    {
        Snapshots snapshots;
        History history;
        Port port;
        for (size_t i = begin; i < begin + 16; ++i)
        {
            ui::team_actions::TeamChatCommandRuntime temporary(snapshots, history, &port);
            assert(temporary.sendText("x", 1, &ids[i]).ok);
        }
    };
    std::thread first(send, 0), second(send, 16);
    first.join();
    second.join();
    std::sort(ids.begin(), ids.end());
    assert(ids.front() != 0);
    assert(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
}

} // namespace

int main()
{
    {
        Snapshots snapshots;
        History history;
        Port port;
        ui::team_actions::TeamChatCommandRuntime commands(snapshots, history, &port);
        auto selected = ui::presentation_sources::teamConversationId(snapshots.value.team_id);
        snapshots.value.team_chat_unread = 5;
        snapshots.writable = false;
        assert(commands.markReadThrough(selected, 42).failure == ui::UiActionFailure::StorageError);
        assert(snapshots.value.team_chat_unread == 5 && snapshots.readGeneration() == 0);
        snapshots.writable = true;
        selected.secondary ^= 0x100U;
        assert(!commands.markReadThrough(selected, 42).ok && snapshots.value.team_chat_unread == 5);
        selected.secondary ^= 0x100U;
        assert(!commands.markReadThrough(selected, 41).ok && snapshots.value.team_chat_unread == 5);
        assert(commands.markReadThrough(selected, 42).ok && !snapshots.value.team_chat_unread);
        assert(snapshots.readGeneration() == 1);
    }
    static_assert(sizeof(ui::presentation_sources::TeamChatActionSink) <= 5 * sizeof(void*));
    static_assert(sizeof(ui::team_actions::TeamActionRuntimeSink) <= 6 * sizeof(void*));
    sharedSequenceAndOutcomes();
    concurrentTemporarySenders();
}
