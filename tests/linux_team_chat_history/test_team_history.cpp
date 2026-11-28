#include "platform/linux/team_chat_log_store.h"
#include "platform/linux/team_snapshot_store.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "sys/feedback_runtime.h"
#include "ui/presentation_sources/team_chat_action_sink.h"
#include "ui/presentation_sources/team_chat_presentation_source.h"
#include "ui/screens/chat/chat_team_workflow.h"
#include "ui/screens/team/team_page_activity_sink.h"
#include "ui_feedback_capture.h"
#include "ui_presentation/chat/chat_workspace_model.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sqlite3.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

// Peripheral GPS UI is outside this storage/Team event fixture.
namespace gps::ui::runtime
{
uint32_t selected_map_member_id() { return 0; }
bool load_map_track_file(const char*, bool) { return false; }
} // namespace gps::ui::runtime

namespace
{
using Store = platform::linux_runtime::TeamChatLogStore;
using SnapshotStore = platform::linux_runtime::TeamSnapshotStore;
using Entry = team::ui::TeamChatLogEntry;
using Type = team::proto::TeamChatType;
namespace fs = std::filesystem;

team::TeamId id(uint8_t last = 1)
{
    team::TeamId value{1, 2, 3, 4, 5, 6, 7, last};
    return value;
}
std::string text(const Entry& entry)
{
    return {entry.payload.begin(), entry.payload.end()};
}
std::vector<Entry> rows(Store& store, team::TeamId team_id = id())
{
    std::vector<Entry> out;
    (void)store.loadRecent(team_id, 128, out);
    return out;
}
struct Database
{
    sqlite3* value = nullptr;
    explicit Database(const fs::path& path)
    {
        assert(sqlite3_open(path.c_str(), &value) == SQLITE_OK);
    }
    ~Database() { assert(sqlite3_close(value) == SQLITE_OK); }
    void exec(const char* sql) { assert(sqlite3_exec(value, sql, nullptr, nullptr, nullptr) == SQLITE_OK); }
};
struct TemporaryDirectory
{
    fs::path path;
    TemporaryDirectory()
    {
        char pattern[] = "/tmp/trailmate-team-history-XXXXXX";
        const char* result = ::mkdtemp(pattern);
        assert(result);
        path = result;
    }
    ~TemporaryDirectory() { fs::remove_all(path); }
};
struct Command final : ui::presentation_sources::ITeamChatCommandPort
{
    unsigned sends = 0;
    bool send_ok = true;
    bool setKeysFromPsk(const team::TeamId&, uint32_t, const uint8_t*, size_t) override { return true; }
    bool sendTeamChat(const team::proto::TeamChatMessage&, uint8_t) override
    {
        ++sends;
        return send_ok;
    }
};
struct ChatComposeScreen
{
    enum class ActionIntent
    {
        Send,
        Position
    };
    std::string value = "synthetic UI outgoing";
    std::string getText() const { return value; }
};
struct ControllerFixture
{
    explicit ControllerFixture(chat::ui::ChatTeamWorkflow& workflow) : team_workflow_(workflow) {}
    void send(const std::string& text);
    void compose(ChatComposeScreen::ActionIntent intent);
    void handleComposeSendDone(bool ok, bool timeout) { done_ok = ok && !timeout; }
    void openTeamPositionPicker() {}
    void switchToConversation(int) {}
    bool team_conv_active_ = true;
    chat::ui::ChatTeamWorkflow& team_workflow_;
    ChatComposeScreen screen;
    ChatComposeScreen* compose_ = &screen;
    int current_conv_ = 0;
    bool done_ok = false;
};
// Generated from the exact two production Team branches, with source/body hashes.
#include "team_ui_branches.inc"

void expectDrainedNotice(const char* expected)
{
    struct Presenter final : sys::runtime::IFeedbackPresenter
    {
        unsigned count = 0;
        std::string last;
        bool present(const sys::runtime::NoticeIntent& intent) override
        {
            ++count;
            last = intent.message;
            return true;
        }
    } presenter;
    struct Events final : sys::runtime::IFeedbackEventSink
    {
        bool publish(const sys::runtime::FeedbackEvent&) override { return true; }
    } events;
    sys::runtime::FeedbackQueue<8> queue;
    sys::runtime::DefaultFeedbackPolicy policy;
    sys::runtime::FeedbackRuntime<8> runtime(queue, policy, presenter, events);
    for (const auto& notice : test::feedback::notices())
    {
        sys::runtime::NoticeIntent intent;
        sys::runtime::setNoticeMessage(intent, notice.text.c_str());
        intent.severity = notice.severity == ui::feedback::Severity::Warning
                              ? sys::runtime::NoticeSeverity::Warning
                              : sys::runtime::NoticeSeverity::Info;
        assert(runtime.post(intent));
    }
    assert(runtime.drainToUi(0) == 1 && presenter.count == 1 && presenter.last == expected);
}
team::ui::TeamUiSnapshot snapshot()
{
    team::ui::TeamUiSnapshot value;
    value.has_team_id = true;
    value.in_team = true;
    value.has_team_psk = true;
    value.team_id = id();
    value.team_name = "Synthetic fixture";
    value.team_chat_unread = 6;
    return value;
}
void project(SnapshotStore& snapshots, Store& store, size_t count)
{
    ui::presentation_sources::TeamChatPresentationSource source(snapshots, store);
    Command command;
    ui::presentation_sources::TeamChatActionSink actions(snapshots, store, &command);
    ui::chat::ChatWorkspaceModel model(source, actions);
    chat::ui::ChatTeamWorkflow workflow(model, nullptr);
    // This is the production selection workflow, including its initial unselected projection.
    auto projected = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(workflow.buildSelectedSnapshot(*projected));
    assert(projected->conversation_count == 1);
    assert(projected->conversations[0].unread_count == 6);
    assert(projected->message_count == count);
    if (count == 6)
    {
        assert(projected->messages[0].sender_node_id == 100);
        assert(projected->messages[0].team_rich_payload.kind == ui::chat::TeamMessageRichPayloadKind::Text);
        assert(projected->messages[4].team_rich_payload.kind == ui::chat::TeamMessageRichPayloadKind::Location);
        assert(projected->messages[5].team_rich_payload.kind == ui::chat::TeamMessageRichPayloadKind::Command);
        assert(projected->messages[5].outgoing);
    }
}
void seed(const fs::path& directory)
{
    SnapshotStore snapshots(directory / "team.snapshot");
    snapshots.save(snapshot());
    Store store(directory / "team-chat.sqlite3");
    for (unsigned i = 0; i < 4; ++i)
        assert(store.appendText(id(), 100 + i, true, 1700000000 + i, "synthetic-" + std::to_string(i)));
    std::vector<uint8_t> payload;
    team::proto::TeamChatLocation location;
    location.lat_e7 = 310000000;
    location.lon_e7 = 1210000000;
    location.label = "Synthetic location";
    assert(team::proto::encodeTeamChatLocation(location, payload));
    assert(store.appendStructured(id(), 104, true, 1700000004, Type::Location, payload));
    team::proto::TeamChatCommand command;
    command.cmd_type = team::proto::TeamCommandType::Hold;
    command.note = "Synthetic command";
    assert(team::proto::encodeTeamChatCommand(command, payload));
    assert(store.appendStructured(id(), 0, false, 1700000005, Type::Command, payload));
    project(snapshots, store, 6);
    assert(store.appendText(id(2), 200, true, 1700000010, "different full TeamId"));
    Store other(directory / "other-profile" / "team-chat.sqlite3");
    assert(rows(other).empty());
    assert(other.appendText(id(), 300, false, 1700000020, "different profile"));
    ::_exit(0); // Both production providers still own open SQLite connections.
}
void coldRead(const fs::path& directory)
{
    // The process-global RAM provider starts empty. Bind exactly the production port.
    std::vector<Entry> memory;
    assert(!team::ui::team_ui_chat_log_store().loadRecent(id(), 128, memory));
    Store store(directory / "team-chat.sqlite3");
    SnapshotStore snapshots(directory / "team.snapshot");
    team::ui::team_ui_set_chat_log_store(&store);
    assert(&team::ui::team_ui_chat_log_store() == &store);
    assert(team::ui::team_ui_chat_log_store().loadRecent(id(), 128, memory));
    assert(memory.size() == 6 && text(memory[0]) == "synthetic-0");
    assert(memory[5].type == Type::Command && !memory[5].incoming);
    project(snapshots, store, 6);
    assert(rows(store, id(2)).size() == 1);
    assert(rows(store, id(3)).empty());
    Store other(directory / "other-profile" / "team-chat.sqlite3");
    assert(rows(other).size() == 1 && text(rows(other)[0]) == "different profile");
    assert(rows(store).size() == 6);
    team::ui::team_ui_set_chat_log_store(nullptr);
    assert(!team::ui::team_ui_chat_log_store().loadRecent(id(), 128, memory));
}
void retention(const fs::path& directory)
{
    Store::Limits limits;
    limits.entries_per_team = 3;
    limits.teams = 2;
    limits.payload_bytes = 32;
    Store store(directory / "retention.sqlite3", limits);
    assert(store.appendText(id(2), UINT32_MAX, false, UINT32_MAX, "other"));
    for (unsigned i = 0; i < 7; ++i)
        assert(store.appendText(id(), i, true, i, std::to_string(i)));
    auto history = rows(store);
    assert(history.size() == 3 && text(history[0]) == "4" && text(history[2]) == "6");
    history = rows(store, id(2));
    assert(history.size() == 1 && history[0].peer_id == UINT32_MAX && history[0].ts == UINT32_MAX);
    assert(!store.appendText(id(3), 0, true, 0, "quota"));
    assert(!store.appendText(team::TeamId{}, 0, true, 0, "invalid"));
    assert(!store.appendText(id(), 0, true, 0, ""));
    assert(!store.appendText(id(), 0, true, 0, std::string(33, 'x')));
    assert(rows(store).size() == 3);
    std::vector<Entry> limited;
    assert(store.loadRecent(id(), 1, limited) && limited.size() == 1 && text(limited[0]) == "6");
    struct stat info
    {
    };
    assert(::stat((directory / "retention.sqlite3").c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
}
void rollback(const fs::path& directory)
{
    const auto path = directory / "rollback.sqlite3";
    Store::Limits limits;
    limits.entries_per_team = 2;
    Store store(path, limits);
    assert(store.appendText(id(), 1, true, 1, "first"));
    assert(store.appendText(id(), 2, true, 2, "second"));
    Database db(path);
    db.exec("CREATE TRIGGER fail_insert BEFORE INSERT ON team_chat_entries BEGIN SELECT RAISE(ABORT,'fixture'); END;");
    assert(!store.appendText(id(), 3, true, 3, "failed insert"));
    assert(rows(store).size() == 2 && text(rows(store)[0]) == "first");
    db.exec("DROP TRIGGER fail_insert; CREATE TRIGGER fail_trim BEFORE DELETE ON team_chat_entries BEGIN SELECT RAISE(ABORT,'fixture'); END;");
    assert(!store.appendText(id(), 3, true, 3, "failed trim"));
    assert(rows(store).size() == 2 && text(rows(store)[0]) == "first");
    db.exec("DROP TRIGGER fail_trim; BEGIN; SELECT * FROM team_chat_entries;");
    // A real shared reader permits INSERT, but makes COMMIT return SQLITE_BUSY.
    assert(!store.appendText(id(), 3, true, 3, "failed commit"));
    db.exec("ROLLBACK;");
    assert(rows(store).size() == 2 && text(rows(store)[0]) == "first");
    db.exec("BEGIN IMMEDIATE;");
    assert(!store.appendText(id(), 3, true, 3, "failed begin"));
    db.exec("ROLLBACK;");
    assert(store.appendText(id(), 3, true, 3, "recovered"));
    assert(rows(store).size() == 2 && text(rows(store)[0]) == "second" && text(rows(store)[1]) == "recovered");
}
void failures(const fs::path& directory)
{
    Store relative("relative.sqlite3");
    assert(!relative.appendText(id(), 1, true, 0, "invalid path"));
    const auto blocked = directory / "blocked";
    std::ofstream(blocked) << "not a directory";
    Store invalid(blocked / "history.sqlite3");
    assert(!invalid.appendText(id(), 1, true, 0, "blocked"));
    Store readonly("/proc/trailmate-team-history.sqlite3");
    assert(!readonly.appendText(id(), 1, true, 0, "unwritable"));
    const auto bad = directory / "corrupt.sqlite3";
    std::ofstream(bad) << "invalid SQLite fixture";
    Store corrupt(bad);
    assert(!corrupt.appendText(id(), 1, true, 0, "must fail"));
    assert(rows(corrupt).empty() && fs::file_size(bad) == 22);
    const auto foreign = directory / "foreign.sqlite3";
    {
        Database db(foreign);
        db.exec("CREATE TABLE unrelated(value); INSERT INTO unrelated VALUES(1);");
    }
    Store unrelated(foreign);
    assert(!unrelated.appendText(id(), 1, true, 0, "wrong schema"));
    const auto full = directory / "full.sqlite3";
    Store::Limits limits;
    limits.database_pages = 16;
    limits.entries_per_team = 128;
    Store bounded(full, limits);
    unsigned accepted = 0;
    while (accepted < 128 && bounded.appendText(id(), accepted, true, accepted, std::string(4096, 'x'))) ++accepted;
    assert(accepted > 0 && accepted < 128);
    assert(rows(bounded).size() == accepted && fs::file_size(full) <= 16 * 4096);
    const auto typed_path = directory / "invalid-row.sqlite3";
    Store typed(typed_path);
    assert(typed.appendText(id(), 1, true, 1, "good"));
    {
        Database db(typed_path);
        db.exec("UPDATE team_chat_entries SET peer='invalid';");
    }
    assert(rows(typed).empty());
    // A failed persistent provider is still bound; there is no silent RAM success.
    team::ui::team_ui_set_chat_log_store(&invalid);
    assert(!team::ui::team_ui_chatlog_append(id(), 1, true, 0, "must not fall back"));
    team::ui::team_ui_set_chat_log_store(nullptr);
}
struct Position final : team::ui::ITeamPagePositionLog
{
    bool appendPosition(const team::TeamId&, uint32_t, int32_t, int32_t, int16_t, uint16_t, uint32_t) override { return true; }
    bool appendMemberTrack(const team::TeamId&, uint32_t, const team::proto::TeamTrackMessage&) override { return true; }
    bool memberTrackPath(const team::TeamId&, uint32_t, std::string&) override { return false; }
};
struct Gps final : team::ui::ITeamPageGpsTrackLoader
{
    uint32_t selectedMemberId() const override { return 0; }
    bool loadTrackFile(const char*, bool) override { return false; }
};
struct Unread final : team::ui::ITeamPageUnreadPublisher
{
    SnapshotStore& store;
    unsigned publishes = 0;
    explicit Unread(SnapshotStore& value) : store(value) {}
    void publishTeamUnread(uint32_t count) override
    {
        ++publishes;
        team::ui::TeamUiSnapshot value;
        assert(store.load(value));
        value.team_chat_unread = count;
        store.save(value);
    }
};
void producers(const fs::path& directory)
{
    const auto path = directory / "producer.sqlite3";
    Store store(path);
    SnapshotStore snapshots(directory / "producer.snapshot");
    snapshots.save(snapshot());
    assert(store.appendText(id(), 1, true, 1, "existing"));
    Database db(path);
    db.exec("CREATE TRIGGER fail_insert BEFORE INSERT ON team_chat_entries BEGIN SELECT RAISE(ABORT,'fixture'); END;");
    team::ui::team_ui_set_chat_log_store(&store);
    team::ui::TeamPageActivityStoreAdapter chats;
    Position positions;
    Gps gps;
    Unread unread(snapshots);
    team::ui::TeamPageActivityContext context;
    context.self_node_id = 99;
    team::ui::TeamPageActivitySink inbound(positions, chats, gps, unread, context);
    team::ui::TeamPageActivityState state;
    state.has_team_id = true;
    state.team_id = id();
    state.team_chat_unread = 6;
    team::TeamChatEvent event;
    event.msg.header.from = 100;
    event.msg.header.ts = 20;
    event.msg.payload = {'r', 'x'};
    test::feedback::notices().clear();
    inbound.consumeChat(state, event);
    assert(state.team_chat_unread == 6 && unread.publishes == 0);
    team::ui::TeamUiSnapshot persisted;
    assert(snapshots.load(persisted) && persisted.team_chat_unread == 6);
    assert(rows(store).size() == 1);
    assert(test::feedback::notices().size() == 1 && test::feedback::notices()[0].text == "Team message history was not saved");
    context.team_chat_visible = true;
    team::ui::TeamPageActivitySink visible(positions, chats, gps, unread, context);
    visible.consumeChat(state, event);
    assert(state.team_chat_unread == 6 && unread.publishes == 0);
    Command command;
    ui::presentation_sources::TeamChatPresentationSource source(snapshots, store);
    ui::presentation_sources::TeamChatActionSink outbound(snapshots, store, &command);
    ui::chat::ChatWorkspaceModel model(source, outbound);
    chat::ui::ChatTeamWorkflow workflow(model, nullptr);
    auto projection = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(workflow.buildSelectedSnapshot(*projection));
    const auto result = workflow.sendText("synthetic outgoing");
    assert(result.ok && result.failure == ui::UiActionFailure::StorageError && command.sends == 1);
    assert(rows(store).size() == 1);
    assert(test::feedback::notices().back().text == "Sent, but history was not saved");
    assert(test::feedback::notices().back().severity == ui::feedback::Severity::Warning);
    db.exec("DROP TRIGGER fail_insert;");
    // Retry only the previously failed incoming storage operation after recovery.
    inbound.consumeChat(state, event);
    assert(state.team_chat_unread == 7 && unread.publishes == 1);
    assert(rows(store).size() == 2 && rows(store)[1].peer_id == 100);
    assert(snapshots.load(persisted) && persisted.team_chat_unread == 7);
    assert(command.sends == 1); // Reading, recovery and projection never resend.
    command.send_ok = false;
    assert(!workflow.sendText("transport rejected").ok && command.sends == 2);
    assert(rows(store).size() == 2);
    Store empty(directory / "empty.sqlite3");
    snapshots.save(snapshot());
    project(snapshots, empty, 0);
    assert(snapshots.load(persisted) && persisted.team_chat_unread == 6);
    team::ui::team_ui_set_chat_log_store(nullptr);
}
void controllerNotices(const fs::path& directory)
{
    const auto path = directory / "ui-notices.sqlite3";
    Store store(path);
    SnapshotStore snapshots(directory / "ui-notices.snapshot");
    snapshots.save(snapshot());
    assert(store.appendText(id(), 1, true, 1, "existing"));
    Database db(path);
    db.exec("CREATE TRIGGER fail_insert BEFORE INSERT ON team_chat_entries BEGIN SELECT RAISE(ABORT,'fixture'); END;");
    Command command;
    ui::presentation_sources::TeamChatPresentationSource source(snapshots, store);
    ui::presentation_sources::TeamChatActionSink actions(snapshots, store, &command);
    ui::chat::ChatWorkspaceModel model(source, actions);
    chat::ui::ChatTeamWorkflow workflow(model, nullptr);
    auto projection = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(workflow.buildSelectedSnapshot(*projection));
    ControllerFixture controller(workflow);
    for (unsigned branch = 0; branch < 2; ++branch)
    {
        test::feedback::notices().clear();
        if (branch == 0) controller.send("synthetic UI outgoing");
        else controller.compose(ChatComposeScreen::ActionIntent::Send);
        assert(command.sends == branch + 1 && controller.done_ok && rows(store).size() == 1);
        expectDrainedNotice("Sent, but history was not saved");
    }
    db.exec("DROP TRIGGER fail_insert;");
    for (unsigned branch = 0; branch < 2; ++branch)
    {
        test::feedback::notices().clear();
        if (branch == 0) controller.send("synthetic saved UI outgoing");
        else controller.compose(ChatComposeScreen::ActionIntent::Send);
        assert(command.sends == branch + 3 && controller.done_ok && rows(store).size() == branch + 2);
        expectDrainedNotice("Sent");
    }
}
} // namespace

int main(int argc, char** argv)
{
    assert(argc >= 2);
    const std::string mode = argv[1];
    if (mode == "suite")
    {
        TemporaryDirectory scratch;
        retention(scratch.path);
        rollback(scratch.path);
        failures(scratch.path);
        producers(scratch.path);
        controllerNotices(scratch.path);
        std::cout << "Team history: retention, Team/profile isolation, insert/trim/commit/begin failure, recovery, capacity, corruption, actual producers and both exact Team UI branch notice drains passed\n";
        return 0;
    }
    assert(argc == 3);
    const fs::path directory(argv[2]);
    assert(directory.is_absolute());
    if (mode == "cold-write")
    {
        seed(directory);
        return 1; // seed must exit while its providers are still alive.
    }
    if (mode == "cold-read")
    {
        coldRead(directory);
        return 0;
    }
    assert(mode == "crash-write");
    Database db(directory / "team-chat.sqlite3");
    db.exec("BEGIN IMMEDIATE; INSERT INTO team_chat_entries(team,peer,incoming,ts,type,payload) VALUES(X'0102030405060701',999,1,99,1,X'756E636F6D6D6974746564');");
    ::_exit(0); // A cold production reader must roll back this transaction.
}
