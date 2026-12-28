#include "platform/ui/team_ui_store_runtime.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

namespace team_store_test
{
extern uint32_t media_session;
extern bool fail_flush;
extern bool short_record_write;
extern bool fail_header_read;
extern std::size_t largest_read;
} // namespace team_store_test

namespace
{
namespace fs = std::filesystem;
using Rows = std::vector<team::ui::TeamChatLogEntry>;
constexpr team::TeamId first{1, 2, 3, 4, 5, 6, 7, 1};
constexpr team::TeamId collision{1, 2, 3, 4, 5, 6, 7, 2};
constexpr team::TeamId neighbor{2, 2, 3, 4, 5, 6, 7, 1};

std::string contents(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeFile(const fs::path& path, const std::string& data)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), data.size());
    assert(out.good());
}

void snapshotRecovery(const fs::path& root)
{
    auto& snapshots = team::ui::team_ui_snapshot_store();
    team::ui::TeamUiSnapshot value;
    value.in_team = value.has_team_id = value.has_team_psk = true;
    value.team_id = first;
    value.team_psk[0] = 55;
    value.security_round = 1;
    value.team_chat_unread = 3;
    assert(snapshots.trySave(value));
    const auto path = root / "T_ACBYGAUCAGAQB" / "snapshot.bin";
    assert(contents(root / "current.txt") == "T_ACBYGAUCAGAQB\n");
    const auto original = contents(path);
    team_store_test::fail_flush = true;
    assert(!snapshots.commitChatRead(value, 1));
    team_store_test::fail_flush = false;
    assert(!snapshots.readGeneration() && contents(path) == original);
    assert(snapshots.load(value) && value.team_chat_unread == 3);
    assert(snapshots.commitChatRead(value, 1));
    assert(snapshots.readGeneration() == 1);
    // Reopen from disk with a power interruption between SdFat renames.
    fs::rename(path, path.string() + ".bak");
    ++team_store_test::media_session;
    assert(snapshots.load(value) && value.team_id == first && value.team_chat_unread == 1);
    assert(value.has_team_psk && value.team_psk[0] == 55);
    assert(snapshots.commitChatRead(value, 0));
    ++team_store_test::media_session;
    assert(snapshots.load(value) && value.team_id == first && value.team_chat_unread == 0);
}

void isolatedLegacyHistory(const fs::path& root)
{
    auto& snapshots = team::ui::team_ui_snapshot_store();
    auto& log = team::ui::team_ui_chat_log_store();
    const auto full = root / "T_ACBYGAUCAGAQB";
    const auto legacy = root / "T_YGAUCAGAQB";
    fs::rename(full, legacy);
    writeFile(root / "current.txt", "T_YGAUCAGAQB\n");
    const auto legacy_chat = legacy / "chatlog.log";
    const uint8_t v1[] = {'C', 'H', 1, 1, 10, 0, 0, 0, 99, 0, 0, 0, 4, 0, 0, 0, 's', 'a', 'm', 'e'};
    writeFile(legacy_chat, {reinterpret_cast<const char*>(v1), sizeof(v1)});
    ++team_store_test::media_session;
    team::ui::TeamUiSnapshot snap;
    assert(snapshots.load(snap) && snap.team_id == first);
    Rows rows;
    assert(log.loadRecent(first, 1, rows) && rows[0].incoming && rows[0].ts == 10 && rows[0].peer_id == 99);
    const auto v1_id = rows[0].local_id;
    assert(log.appendText(first, 99, true, 10, "same"));
    assert(log.appendText(first, 0, false, 10, "same"));
    uint32_t remaining = 99;
    assert(log.countIncomingAfter(first, v1_id, remaining) && remaining == 1);
    assert(log.loadRecent(first, 3, rows) && rows.size() == 3);
    assert(rows[0].local_id == v1_id && rows[1].local_id != v1_id && rows[0].payload == rows[1].payload);
    assert(!log.countIncomingAfter(first, rows[2].local_id, remaining));
    const auto original = contents(legacy_chat);
    assert(!log.loadRecent(collision, 1, rows) && rows.empty());
    assert(!log.countIncomingAfter(collision, v1_id, remaining));
    assert(log.appendText(collision, 99, true, 10, "separate"));
    assert(log.appendText(neighbor, 99, true, 10, "neighbor"));
    assert(fs::exists(root / "T_AEBYGAUCAGAQB" / "chatlog.log"));
    assert(fs::exists(root / "T_ACBYGAUCAGAQC" / "chatlog.log"));
    assert(contents(legacy_chat) == original && contents(root / "current.txt") == "T_YGAUCAGAQB\n");

    const auto old_snapshot = contents(legacy / "snapshot.bin");
    const auto old_keys = contents(legacy / "keys.bin");
    fs::remove(legacy / "snapshot.bin");
    assert(log.loadRecent(first, 3, rows) && rows.size() == 3); // Full ID from TMK1.
    writeFile(legacy / "keys.bin", old_keys.substr(0, 16));
    assert(!log.loadRecent(first, 3, rows));
    fs::remove(legacy / "keys.bin");
    assert(!log.loadRecent(first, 3, rows)); // No ownership evidence.
    writeFile(legacy / "snapshot.bin", old_snapshot);
    assert(log.loadRecent(first, 3, rows) && rows.size() == 3); // Full ID from TMS1.
    auto conflicting = old_keys;
    conflicting[15] = 2;
    writeFile(legacy / "keys.bin", conflicting);
    assert(!log.loadRecent(first, 3, rows));
    writeFile(legacy / "keys.bin", old_keys);

    // Both folders exist, but current.txt still points to the older one.
    fs::create_directory(full);
    writeFile(full / "snapshot.bin", old_snapshot);
    writeFile(full / "keys.bin", old_keys);
    assert(!log.loadRecent(first, 3, rows));
    assert(log.appendText(first, 99, true, 10, "current"));
    assert(log.loadRecent(first, 3, rows) && rows.size() == 1);
    assert(contents(legacy_chat) == original);
    ++team_store_test::media_session;
    assert(snapshots.load(snap) && snap.team_id == first);
    snap.team_chat_unread = 1;
    assert(snapshots.trySave(snap));
    assert(contents(legacy / "snapshot.bin") == old_snapshot && contents(root / "current.txt") == "T_ACBYGAUCAGAQB\n");
    assert(!log.countIncomingAfter(first, v1_id, remaining));

    // A Team switch must persist even if the two snapshots otherwise match.
    snap.team_id = collision;
    snapshots.save(snap);
    ++team_store_test::media_session;
    assert(snapshots.load(snap) && snap.team_id == collision && snap.team_chat_unread == 1);
    snap.team_id = first;
    assert(!snapshots.commitChatRead(snap, 0));
}

void pagesAndRotation(const fs::path& root)
{
    auto& log = team::ui::team_ui_chat_log_store();
    const auto file = root / "T_AEBYGAUCAGAQB" / "chatlog.log";
    Rows rows;
    assert(log.loadRecent(collision, 1, rows));
    const auto old = rows[0].local_id;
    fs::remove(file);
    assert(log.appendText(collision, 99, true, 10, "separate"));
    uint32_t remaining = 0;
    assert(!log.countIncomingAfter(collision, old, remaining));
    assert(log.loadRecent(collision, 1, rows) && rows[0].local_id != old);
    const auto before_remount = rows[0].local_id;
    ++team_store_test::media_session;
    assert(!log.countIncomingAfter(collision, before_remount, remaining));

    for (int i = 0; i < 16; ++i)
        assert(log.appendText(collision, 99, true, 10, std::to_string(i)));
    size_t total = 0;
    assert(log.loadPage(collision, 5, 4, rows, total) && total == 17 && rows.size() == 4);
    assert(std::string(rows.front().payload.begin(), rows.front().payload.end()) == "7");
    const auto seventh = rows.front().local_id;
    assert(log.countIncomingAfter(collision, seventh, remaining) && remaining == 8);
    assert(!log.loadPage(collision, 17, 3, rows, total) && total == 17 && rows.empty());
    const std::string large(4096, 'z');
    for (int i = 0; i < 63; ++i) assert(log.appendText(collision, 99, true, 10, large));
    team_store_test::largest_read = 0;
    assert(log.loadPage(collision, 63, 2, rows, total) && total == 80 && rows.size() == 2);
    assert(team_store_test::largest_read <= 512);
    assert(log.appendText(collision, 99, true, 10, large)); // Rotate.
    assert(!log.countIncomingAfter(collision, seventh, remaining));
    assert(log.loadRecent(collision, 1, rows));
    const auto rotated = rows[0].local_id;
    assert(rotated != seventh && log.countIncomingAfter(collision, rotated, remaining) && !remaining);
    team_store_test::fail_header_read = true;
    assert(!log.countIncomingAfter(collision, rotated, remaining));
    team_store_test::fail_header_read = false;
    team_store_test::short_record_write = true;
    assert(!log.appendText(collision, 99, true, 10, "short"));
    team_store_test::short_record_write = false;
    assert(!log.countIncomingAfter(collision, rotated, remaining));
    assert(log.loadRecent(collision, 2, rows) && rows.size() == 1 && rows[0].payload.size() == large.size());
    assert(!log.countIncomingAfter(collision, rows[0].local_id, remaining));
    assert(!log.appendText(collision, 99, true, 10, "must not be hidden behind damage"));
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("trailmate-team-read-" + std::to_string(getpid()));
    fs::create_directories(root);
    setenv("TRAIL_MATE_TEST_SD_ROOT", root.c_str(), 1);
    snapshotRecovery(root / "team");
    isolatedLegacyHistory(root / "team");
    pagesAndRotation(root / "team");
    fs::remove_all(root);
}
