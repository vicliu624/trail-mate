#include "../support/team_chat_recovery.h"
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

namespace team_store_test
{
extern bool fail_flush;
extern uint32_t media_session;
} // namespace team_store_test

int main()
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("trailmate-team-recovery-" + std::to_string(getpid()));
    assert(fs::create_directories(root));
    setenv("TRAIL_MATE_TEST_SD_ROOT", root.c_str(), 1);
    auto& log = team::ui::team_ui_chat_log_store();
    auto& snapshots = team::ui::team_ui_snapshot_store();
    const team::TeamId id{1, 2, 3, 4, 5, 6, 7, 1};
    checkTeamChatRecovery(log, id);
    team::ui::TeamUiSnapshot state;
    state.has_team_id = state.in_team = true;
    state.team_id = id;
    state.team_chat_received = 9;
    assert(snapshots.trySave(state));
    using Type = team::proto::TeamChatType;
    const team::TeamChatSource source{5, 22, true};
    const std::vector<uint8_t> body{'r', 'x'};
    const auto write = log.recordIncoming(id, 22, 100, Type::Text, body, source, 9);
    assert(write.saved && write.inserted && write.received == 10);
    team_store_test::fail_flush = true;
    team::accountTeamChat(write.received, state.team_chat_received, state.team_chat_unread);
    assert(!snapshots.trySave(state));
    team_store_test::fail_flush = false;
    ++team_store_test::media_session;
    assert(snapshots.load(state) && state.team_chat_received == 10 && state.team_chat_unread == 1);
    const auto replay = log.recordIncoming(id, 22, 100, Type::Text, body, source, 9);
    assert(replay.saved && !replay.inserted && replay.received == 10);
    assert(snapshots.commitChatRead(state, 0));
    ++team_store_test::media_session;
    assert(snapshots.load(state) && state.team_chat_received == 10 && !state.team_chat_unread);
    const auto path = root / "team/T_ACBYGAUCAGAQB/chatlog.log";
    const std::string large(4096, 'a');
    for (int i = 0; i < 64; ++i) assert(log.appendText(id, 0, false, 100, large));
    assert(fs::exists(path.parent_path() / "chatlog.old"));
    ++team_store_test::media_session;
    assert(log.latestReceived(id) == 10);
    assert(log.recordIncoming(id, 22, 101, Type::Text, body, source, 10).received == 11);
    ++team_store_test::media_session;
    assert(snapshots.load(state) && state.team_chat_received == 11 && state.team_chat_unread == 1);
    snapshots.clear();
    assert(!snapshots.load(state));
    fs::remove_all(root);
}
