#include "../support/team_chat_recovery.h"
#include "platform/linux/team_chat_log_store.h"
#include "platform/linux/team_snapshot_store.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "sys/feedback_runtime.h"
#include "ui/presentation_sources/draft_submission.h"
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
        std::string pattern = (fs::temp_directory_path() / "trailmate-team-history-XXXXXX").string();
        const char* result = ::mkdtemp(pattern.data());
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
ui::chat::ConversationActions writableTeam(const ui::chat::ConversationId& id)
{
    ui::chat::ConversationActions actions;
    actions.compose = id.kind == ui::chat::ConversationKind::Team;
    actions.send_failure = ui::UiActionFailure::None;
    return actions;
}

bool openTeam(ui::chat::ChatWorkspaceModel& model, ui::chat::ChatWorkspaceSnapshot& snapshot)
{
    return model.buildConversationPage(ui::chat::ChatProtocolKind::TrailMate, 0, snapshot) &&
           snapshot.conversation_count == 1 && model.selectConversation(snapshot.conversations[0].id).ok &&
           model.buildSnapshot(snapshot);
}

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
    const auto route = chat::ui::ChatTeamWorkflow::provider(source, actions, writableTeam);
    ui::chat::ChatWorkspaceModel model(ui::chat::ConversationBindings{&route, 1});
    // This is the production selection workflow, including its initial unselected projection.
    auto projected = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(openTeam(model, *projected));
    assert(projected->conversation_count == 1);
    assert(projected->conversations[0].unread_count == 6);
    assert(projected->message_count == count);
    if (count == 6)
    {
        assert(projected->messages[0].sender_node_id == 100);
        assert(projected->messages[0].ref.kind == ui::chat::MessageKind::Text);
        assert(projected->messages[4].ref.kind == ui::chat::MessageKind::SharedLocation);
        assert(projected->messages[5].ref.kind == ui::chat::MessageKind::Command);
        assert(!projected->messages[4].text.empty() && !projected->messages[4].content_badge.empty());
        assert(!projected->messages[5].text.empty() && !projected->messages[5].content_badge.empty());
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
    bool appendPosition(const team::TeamId&, uint32_t, int32_t, int32_t, int16_t, uint16_t, uint32_t, team::PositionKind) override { return true; }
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
void retryAccounting(const fs::path& directory)
{
    const auto path = directory / "retry.sqlite3";
    const auto file = directory / "retry.snapshot";
    const auto block = directory / "retry.snapshot.new";
    team::ui::TeamPageActivityStoreAdapter chats;
    Position positions;
    Gps gps;
    team::ui::TeamPageActivityContext context;
    context.self_node_id = 99;
    context.commit_chat = [](const team::ui::TeamPageActivityState& activity)
    {
        auto& snapshots = team::ui::team_ui_snapshot_store();
        team::ui::TeamUiSnapshot current;
        if (!snapshots.load(current) || current.team_id != activity.team_id) return false;
        current.team_chat_unread = activity.team_chat_unread;
        current.team_chat_received = activity.team_chat_received;
        return snapshots.trySave(current);
    };
    team::ui::TeamPageActivityState state;
    state.has_team_id = true;
    state.team_id = id();
    state.team_chat_unread = 6;
    team::TeamChatEvent event;
    event.ctx.team_id = id();
    event.ctx.key_id = 4;
    event.msg.header.from = 100;
    event.msg.header.msg_id = 40;
    event.msg.header.ts = 10;
    event.msg.payload = {'r', 'x'};
    unsigned alerts = 0;
    team::ui::bindTeamChatArrival([](void* p, const team::TeamChatEvent&)
                                  { ++*static_cast<unsigned*>(p); },
                                  &alerts);
    {
        Store history(path);
        SnapshotStore snapshots(file);
        team::ui::team_ui_set_snapshot_store(&snapshots);
        team::ui::team_ui_set_chat_log_store(&history);
        assert(snapshots.trySave(snapshot()));
        Unread unread(snapshots);
        team::ui::TeamPageActivitySink sink(positions, chats, gps, unread, context);
        assert(fs::create_directory(block));
        sink.consumeChat(state, event);
        assert(!alerts && !unread.publishes && state.team_chat_unread == 6 && rows(history).size() == 1);
        assert(fs::remove(block));
        sink.consumeChat(state, event);
        assert(!alerts && unread.publishes == 1 && state.team_chat_unread == 7 && rows(history).size() == 1);
        sink.consumeChat(state, event);
        assert(unread.publishes == 1 && rows(history).size() == 1);
        event.msg.header.msg_id++;
        sink.consumeChat(state, event);
        sink.consumeChat(state, event);
        assert(alerts == 1 && unread.publishes == 2 && state.team_chat_unread == 8 && rows(history).size() == 2);
        ++event.ctx.key_id;
        assert(fs::create_directory(block));
        sink.consumeChat(state, event);
        assert(rows(history).size() == 3 && alerts == 1 && state.team_chat_unread == 8);
        team::ui::team_ui_set_snapshot_store(nullptr);
        team::ui::team_ui_set_chat_log_store(nullptr);
    }
    {
        assert(fs::remove(block));
        Store history(path);
        SnapshotStore snapshots(file);
        team::ui::team_ui_set_snapshot_store(&snapshots);
        team::ui::team_ui_set_chat_log_store(&history);
        team::ui::TeamUiSnapshot recovered;
        assert(snapshots.load(recovered) && recovered.team_chat_unread == 9 && recovered.team_chat_received == 3);
        assert(snapshots.load(recovered) && recovered.team_chat_unread == 9 && alerts == 1);
        state.team_chat_received = recovered.team_chat_received;
        state.team_chat_unread = recovered.team_chat_unread;
        Unread unread(snapshots);
        team::ui::TeamPageActivitySink sink(positions, chats, gps, unread, context);
        sink.consumeChat(state, event);
        assert(rows(history).size() == 3 && !unread.publishes && alerts == 1);
        assert(snapshots.commitChatRead(recovered, 0));
        assert(snapshots.load(recovered) && recovered.team_chat_received == 3 && !recovered.team_chat_unread);
        snapshots.clear();
        assert(!snapshots.load(recovered));
        team::ui::team_ui_set_snapshot_store(nullptr);
        team::ui::team_ui_set_chat_log_store(nullptr);
    }
    team::ui::bindTeamChatArrival(nullptr, nullptr);
    const auto legacy = directory / "receipts.sqlite3";
    {
        Database old(legacy);
        old.exec("CREATE TABLE team_chat_meta(version INTEGER NOT NULL);INSERT INTO team_chat_meta VALUES(1);"
                 "CREATE TABLE team_chat_entries(sequence INTEGER PRIMARY KEY AUTOINCREMENT, team BLOB NOT NULL,"
                 "peer INTEGER NOT NULL,incoming INTEGER NOT NULL,ts INTEGER NOT NULL,type INTEGER NOT NULL,payload BLOB NOT NULL);"
                 "INSERT INTO team_chat_entries(team,peer,incoming,ts,type,payload) VALUES(X'0102030405060701',9,1,1,1,X'6f6c64');");
    }
    Store sqlite(legacy);
    assert(rows(sqlite).size() == 1 && text(rows(sqlite).front()) == "old" && !sqlite.latestReceived(id()));
    checkTeamChatRecovery(sqlite, id(9));
    checkTeamChatRecovery(team::ui::team_ui_chat_log_store(), id(9));
    auto& memory = team::ui::team_ui_snapshot_store();
    auto pending = snapshot();
    pending.team_id = id(9);
    pending.team_chat_received = 7;
    memory.save(pending);
    assert(memory.load(pending) && pending.team_chat_unread == 8 && pending.team_chat_received == 9);
    assert(memory.commitChatRead(pending, 0));
    assert(memory.load(pending) && !pending.team_chat_unread && pending.team_chat_received == 9);
    memory.clear();
}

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
    event.ctx.team_id = state.team_id;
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
    const auto route = chat::ui::ChatTeamWorkflow::provider(source, outbound, writableTeam);
    ui::chat::ChatWorkspaceModel model(ui::chat::ConversationBindings{&route, 1});
    auto projection = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(openTeam(model, *projection));
    const auto result = model.sendMessage("synthetic outgoing");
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
    assert(openTeam(model, *projection));
    const auto blocked = directory / "producer.snapshot.new";
    assert(fs::create_directory(blocked));
    const auto failed = model.markVisibleRead(*projection);
    assert(!failed.ok && failed.failure == ui::UiActionFailure::StorageError);
    assert(snapshots.load(persisted) && persisted.team_chat_unread == 7);
    assert(fs::remove(blocked));
    assert(model.markVisibleRead(*projection).ok);
    SnapshotStore reopened(directory / "producer.snapshot");
    assert(reopened.load(persisted) && persisted.team_chat_unread == 0);
    assert(command.sends == 1); // Reading, recovery and projection never resend.
    command.send_ok = false;
    assert(!model.sendMessage("transport rejected").ok && command.sends == 2);
    assert(rows(store).size() == 2);
    Store empty(directory / "empty.sqlite3");
    snapshots.save(snapshot());
    project(snapshots, empty, 0);
    assert(snapshots.load(persisted) && persisted.team_chat_unread == 6);
    team::ui::team_ui_set_chat_log_store(nullptr);
}
void preciseReads(const fs::path& directory)
{
    const auto history_path = directory / "read-boundary.sqlite3";
    const auto snapshot_path = directory / "read-boundary.snapshot";
    Store::Limits limits;
    limits.entries_per_team = 4;
    Store history(history_path, limits);
    SnapshotStore snapshots(snapshot_path);
    auto current = snapshot();
    current.team_chat_unread = 1;
    assert(snapshots.trySave(current));
    assert(history.appendText(id(), 99, true, 10, "same"));
    ui::presentation_sources::TeamChatPresentationSource source(snapshots, history);
    Command command;
    ui::presentation_sources::TeamChatActionSink actions(snapshots, history, &command);
    const auto route = chat::ui::ChatTeamWorkflow::provider(source, actions, writableTeam);
    ui::chat::ChatWorkspaceModel model(ui::chat::ConversationBindings{&route, 1});
    auto page = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(openTeam(model, *page) && page->message_count == 1);
    const auto first = page->messages[0].ref;
    assert(first.local_id);
    // Same sender, timestamp and payload. Only the earlier record was seen.
    assert(history.appendText(id(), 0, false, 10, "same"));
    assert(history.appendText(id(), 99, true, 10, "same"));
    assert(history.appendText(id(2), 99, true, 10, "same"));
    current.team_chat_unread = 2;
    assert(snapshots.trySave(current));
    assert(model.markVisibleRead(*page).ok);
    SnapshotStore reopened(snapshot_path);
    assert(reopened.load(current) && current.team_chat_unread == 1);
    assert(model.markVisibleRead(*page).ok);
    assert(snapshots.readGeneration() == 1);
    uint32_t after = 99;
    Store reopened_history(history_path, limits);
    assert(reopened_history.countIncomingAfter(id(), first.local_id, after) && after == 1);
    assert(!history.countIncomingAfter(id(2), first.local_id, after));
    assert(!history.countIncomingAfter(id(), 0, after));
    assert(!history.countIncomingAfter(id(), UINT64_MAX, after));
    assert(openTeam(model, *page) && page->message_count == 3);
    const auto later = page->messages[2].ref;
    assert(later.local_id && later.local_id != first.local_id);
    assert(page->messages[0].ref.local_id == first.local_id);
    assert(!history.countIncomingAfter(id(), page->messages[1].ref.local_id, after));
    uint64_t ticket = 42;
    const auto selected = page->selected_conversation;
    assert(!actions.markReadThrough(selected, page->messages[1].ref, ticket).ok && !ticket);
    assert(!actions.markReadThrough(selected, {}, ticket).ok);
    current.team_id = id(2);
    assert(snapshots.trySave(current));
    assert(!actions.markReadThrough(selected, later, ticket).ok);
    assert(reopened.load(current) && current.team_id == id(2) && current.team_chat_unread == 1);
    current.team_id = id();
    assert(snapshots.trySave(current));
    assert(model.markVisibleRead(*page).ok);
    assert(reopened.load(current) && current.team_chat_unread == 0);
    assert(actions.markReadThrough(selected, first, ticket).ok);
    assert(reopened.load(current) && current.team_chat_unread == 0);
    assert(history.appendText(id(), 99, true, 10, "same"));
    assert(history.appendText(id(), 99, true, 10, "same"));
    current.team_chat_unread = 2;
    assert(snapshots.trySave(current));
    assert(!actions.markReadThrough(selected, first, ticket).ok); // Retention evicted the row.
    assert(reopened.load(current) && current.team_chat_unread == 2);
    assert(openTeam(model, *page) && page->message_count == 4);
    assert(page->messages[1].ref.local_id == later.local_id);
    assert(model.markVisibleRead(*page).ok);
    assert(reopened.load(current) && current.team_chat_unread == 0 && !command.sends);
}

void historyPages(const fs::path& directory)
{
    Store history(directory / "pages.sqlite3");
    SnapshotStore snapshots(directory / "pages.snapshot");
    auto current = snapshot();
    constexpr auto page_size = ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
    current.team_chat_unread = page_size + 1;
    assert(snapshots.trySave(current));
    for (std::size_t i = 0; i < page_size + 1; ++i) assert(history.appendText(id(), 99, true, 10, "same"));
    assert(history.appendText(id(), 0, false, 10, "outgoing"));
    ui::presentation_sources::TeamChatPresentationSource source(snapshots, history);
    Command command;
    ui::presentation_sources::TeamChatActionSink actions(snapshots, history, &command);
    const auto route = chat::ui::ChatTeamWorkflow::provider(source, actions, writableTeam);
    ui::chat::ChatWorkspaceModel model(ui::chat::ConversationBindings{&route, 1});
    auto page = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(openTeam(model, *page) && page->message_count == page_size);
    assert(page->has_older_messages && !page->has_newer_messages && page->message_total_count == page_size + 2);
    const auto latest = page->messages[page_size - 2].ref.local_id;
    model.setMessageOffset(page_size);
    assert(model.buildSnapshot(*page) && page->message_count == 2);
    assert(page->message_offset == page_size && !page->has_older_messages && page->has_newer_messages);
    assert(page->messages[1].ref.local_id < latest);
    assert(std::string(page->conversations[0].subtitle.c_str()) == "outgoing");
    (void)model.markVisibleRead(*page);
    assert(snapshots.load(current) && current.team_chat_unread == page_size + 1);
    model.setMessageOffset(0);
    assert(model.buildSnapshot(*page) && page->messages[page_size - 2].ref.local_id == latest);
    assert(page->messages[page_size - 1].outgoing);
    assert(model.markVisibleRead(*page).ok);
    assert(snapshots.load(current) && !current.team_chat_unread && !command.sends);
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
    const auto route = chat::ui::ChatTeamWorkflow::provider(source, actions, writableTeam);
    ui::chat::ChatWorkspaceModel model(ui::chat::ConversationBindings{&route, 1});
    auto projection = std::make_unique<ui::chat::ChatWorkspaceSnapshot>();
    assert(openTeam(model, *projection));
    using ui::presentation_sources::DraftOutcome;
    for (unsigned branch = 0; branch < 2; ++branch)
    {
        test::feedback::notices().clear();
        assert(ui::presentation_sources::submitDraft(model, "synthetic UI outgoing") == DraftOutcome::Accepted);
        assert(command.sends == branch + 1 && rows(store).size() == 1);
        expectDrainedNotice("Sent, but history was not saved");
    }
    db.exec("DROP TRIGGER fail_insert;");
    for (unsigned branch = 0; branch < 2; ++branch)
    {
        test::feedback::notices().clear();
        assert(ui::presentation_sources::submitDraft(model, "synthetic saved UI outgoing") == DraftOutcome::Accepted);
        assert(command.sends == branch + 3 && rows(store).size() == branch + 2);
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
        retryAccounting(scratch.path);
        preciseReads(scratch.path);
        historyPages(scratch.path);
        controllerNotices(scratch.path);
        std::cout << "Team history: retention, Team/profile isolation, insert/trim/commit/begin failure, recovery, capacity, corruption, actual producers and shared composer notice drains passed\n";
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
