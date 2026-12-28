#include "platform/esp/arduino_common/hostlink/team_history.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace team_store_test
{
extern uint32_t media_session;
extern std::size_t largest_read, requested_bytes;
extern unsigned key_opens, rotated_opens;
extern bool fail_header_read, fail_seek;
bool external = false;
bool exchange_media = false;
bool busy = false;
bool revoke = false;
} // namespace team_store_test

namespace platform::esp::arduino_common::storage
{
bool sd_external_block_owner_active() { return team_store_test::external; }

bool SdRuntimeFile::open(const char* path, const char* mode, uint32_t session)
{
    using namespace team_store_test;
    assert(!std::strcmp(mode, "r"));
    if (session != sd_media_session()) return false;
    if (std::strstr(path, "/chatlog.log"))
    {
        if (busy)
        {
            read_busy_ = true;
            return false;
        }
        if (exchange_media) ++media_session;
        if (team_store_test::revoke) team::ui::team_ui_snapshot_store().clear();
    }
    return open(path, mode);
}
} // namespace platform::esp::arduino_common::storage

namespace
{
namespace fs = std::filesystem;
using hostlink::management::Status;
using namespace team::ui;
constexpr team::TeamId first{1, 2, 3, 4, 5, 6, 7, 1};
constexpr team::TeamId collision{1, 2, 3, 4, 5, 6, 7, 2};
constexpr uint32_t epoch = 9;

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeFile(const fs::path& path, const std::string& bytes)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), bytes.size());
    assert(out.good());
}

struct Transfer
{
    uint32_t total = 0, media = 0;
    size_t count = 0;
    std::array<uint8_t, 320> data{};
    Status read(uint32_t offset, size_t capacity = 300,
                team::TeamId id = first, uint32_t round = epoch)
    {
        count = 999;
        const auto status = readTeamHistoryChunk(id, round, offset, total, media, data.data(), capacity, count);
        assert(status == Status::Ok || count == 0);
        return status;
    }
};

void verifyPages(const std::string& expected, size_t limit)
{
    Transfer t;
    uint32_t offset = 0, token = 0;
    do
    {
        const auto before = team_store_test::requested_bytes;
        assert(t.read(offset, limit) == Status::Ok);
        assert(t.media && (!token || token == t.media));
        token = t.media;
        assert(t.total == expected.size() && t.count == std::min({limit, size_t(300), expected.size() - offset}));
        assert(!std::memcmp(t.data.data(), expected.data() + offset, t.count));
        assert(team_store_test::requested_bytes - before <= t.count + 17 + 44 + 28);
        if (offset == limit)
        {
            const auto page = t.data;
            assert(t.read(offset, limit) == Status::Ok && page == t.data);
        }
        offset += static_cast<uint32_t>(t.count);
    } while (offset < t.total);
    assert(offset == t.total);
    assert(t.read(offset, limit) == Status::Conflict);
}

void accessRules(const TeamUiSnapshot& active)
{
    TeamChatAccess out;
    assert(projectTeamChatAccess(active, out) && out.team_id == first && out.security_round == epoch);
    for (auto flag : {&TeamUiSnapshot::in_team, &TeamUiSnapshot::has_team_id, &TeamUiSnapshot::has_team_psk,
                      &TeamUiSnapshot::pending_join, &TeamUiSnapshot::kicked_out})
    {
        auto denied = active;
        denied.*flag = !(active.*flag);
        assert(!projectTeamChatAccess(denied, out) && !out.security_round && out.team_id == team::TeamId{});
    }
    auto denied = active;
    denied.team_id = {};
    assert(!projectTeamChatAccess(denied, out));
    denied = active;
    denied.security_round = 0;
    assert(!projectTeamChatAccess(denied, out));
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("tm-team-export-" + std::to_string(getpid()));
    assert(fs::create_directories(root));
    setenv("TRAIL_MATE_TEST_SD_ROOT", root.c_str(), 1);
    auto& snapshots = team_ui_snapshot_store();
    auto& log = team_ui_chat_log_store();
    TeamUiSnapshot active;
    active.in_team = active.has_team_id = active.has_team_psk = true;
    active.team_id = first;
    active.security_round = epoch;
    active.team_psk.fill(0x6a);
    active.team_chat_unread = 3;
    accessRules(active);
    assert(teamHistorySupported() && Transfer{}.read(0) == Status::Unauthorized);
    assert(fs::is_empty(root));
    assert(snapshots.trySave(active));

    const auto current = root / "team/current.txt";
    const auto full = root / "team/T_ACBYGAUCAGAQB";
    const auto legacy = root / "team/T_YGAUCAGAQB";
    const auto file = full / "chatlog.log";
    const auto binding = readFile(current);
    const auto baseline = readFile(full / "snapshot.bin");
    writeFile(full / "chatlog.old", "not part of this transfer");
    Transfer empty;
    assert(empty.read(0) == Status::Ok && empty.total == 0 && !empty.count && !fs::exists(file));
    assert(Transfer{}.read(0, 300, collision) == Status::StaleIdentity);
    assert(Transfer{}.read(0, 300, first, epoch + 1) == Status::StaleIdentity);
    assert(Transfer{}.read(0, 0) == Status::InvalidField);

    const uint8_t first_record[] = {'C', 'H', 1, 1, 10, 0, 0, 0, 22, 0, 0, 0, 3, 0, 0, 0, 'o', 'l', 'd'};
    writeFile(file, {reinterpret_cast<const char*>(first_record), sizeof(first_record)});
    assert(log.appendText(first, 0, false, 10, "V2"));
    using Type = team::proto::TeamChatType;
    const std::vector<uint8_t> bytes(410, 'q');
    assert(log.recordIncoming(first, 22, 123, Type::Command, bytes, {epoch - 1, 77, true}, 0).inserted);
    const auto expected = readFile(file);
    std::vector<TeamChatLogEntry> rows;
    assert(log.loadRecent(first, 4, rows) && rows.size() == 3 && rows.back().payload == bytes);
    const auto visible = rows.back().local_id;
    const auto generation = snapshots.readGeneration();
    TeamUiSnapshot before;
    assert(snapshots.load(before));
    team_store_test::largest_read = team_store_test::key_opens = team_store_test::rotated_opens = 0;
    for (const size_t limit : {1U, 17U, 29U, 127U, 300U, 320U}) verifyPages(expected, limit);
    assert(!team_store_test::key_opens && !team_store_test::rotated_opens && team_store_test::largest_read <= 300);
    assert(binding == readFile(current) && baseline == readFile(full / "snapshot.bin") && expected == readFile(file));
    TeamUiSnapshot after;
    assert(snapshots.load(after) && after.team_chat_unread == before.team_chat_unread &&
           after.team_chat_received == before.team_chat_received && snapshots.readGeneration() == generation);
    assert(log.loadRecent(first, 4, rows) && rows.back().local_id == visible);

    Transfer t;
    assert(t.read(0, 40) == Status::Ok);
    auto wrong = t;
    ++wrong.media;
    assert(wrong.read(40) == Status::Conflict);
    wrong = t;
    ++wrong.total;
    assert(wrong.read(40) == Status::Conflict);
    assert(t.read(41) == Status::Conflict);
    assert(log.appendText(first, 0, false, 200, "changed"));
    assert(t.read(40) == Status::Conflict);
    writeFile(file, expected);
    assert(t.read(40) == Status::Conflict);
    t = {};
    assert(t.read(0, 40) == Status::Ok);
    auto changed = active;
    changed.security_round++;
    assert(snapshots.trySave(changed));
    assert(t.read(40) == Status::StaleIdentity);
    assert(snapshots.trySave(active));
    assert(t.read(40) == Status::Conflict);
    t = {};
    assert(t.read(0, 40) == Status::Ok);
    changed = active;
    changed.team_id = collision;
    snapshots.save(changed);
    assert(t.read(40) == Status::StaleIdentity);
    snapshots.save(active);
    assert(t.read(40) == Status::Conflict);
    changed = active;
    changed.kicked_out = true;
    snapshots.save(changed);
    assert(Transfer{}.read(0) == Status::Unauthorized);
    snapshots.save(active);

    team_store_test::external = true;
    assert(Transfer{}.read(0) == Status::Busy);
    team_store_test::external = false;
    team_store_test::busy = true;
    assert(Transfer{}.read(0) == Status::Busy);
    team_store_test::busy = false;
    team_store_test::fail_seek = true;
    assert(Transfer{}.read(0) == Status::StorageUnavailable);
    team_store_test::fail_seek = false;
    team_store_test::fail_header_read = true;
    assert(Transfer{}.read(0) == Status::StorageUnavailable);
    team_store_test::fail_header_read = false;

    auto invalid = baseline;
    invalid[19] ^= 1;
    writeFile(full / "snapshot.bin", invalid);
    assert(Transfer{}.read(0) == Status::StaleIdentity);
    invalid = baseline;
    invalid[20]++;
    writeFile(full / "snapshot.bin", invalid);
    assert(Transfer{}.read(0) == Status::StaleIdentity);
    writeFile(full / "snapshot.bin", baseline.substr(0, 24));
    assert(Transfer{}.read(0) == Status::StorageUnavailable);
    writeFile(full / "snapshot.bin", baseline);
    writeFile(current, "T_AEBYGAUCAGAQB\n");
    assert(Transfer{}.read(0) == Status::StaleIdentity);
    fs::create_directories(legacy);
    writeFile(current, "T_YGAUCAGAQB\n");
    invalid = baseline;
    invalid[19] ^= 1;
    writeFile(legacy / "snapshot.bin", invalid);
    assert(Transfer{}.read(0) == Status::StaleIdentity);
    writeFile(legacy / "snapshot.bin", baseline);
    writeFile(legacy / "chatlog.log", "old, never selected");
    t = {};
    assert(t.read(0) == Status::Ok && t.total == expected.size() && !std::memcmp(t.data.data(), expected.data(), t.count));
    fs::remove_all(legacy);
    writeFile(current, binding);
    writeFile(file, "CH");
    assert(Transfer{}.read(0) == Status::Conflict);
    writeFile(file, expected.substr(0, expected.size() - 1));
    assert(Transfer{}.read(0) == Status::Conflict);
    invalid = expected;
    invalid[2] = 4;
    writeFile(file, invalid);
    assert(Transfer{}.read(0) == Status::Conflict);
    fs::resize_file(file, 262145);
    assert(Transfer{}.read(0) == Status::LimitExceeded);
    writeFile(file, expected);

    fs::rename(full, legacy);
    writeFile(current, "T_YGAUCAGAQB\n");
    team_store_test::key_opens = team_store_test::rotated_opens = 0;
    verifyPages(expected, 200);
    assert(!team_store_test::key_opens && !team_store_test::rotated_opens);
    assert(!fs::exists(full) && readFile(current) == "T_YGAUCAGAQB\n");
    team_store_test::exchange_media = true;
    t = {};
    t.data.fill(1);
    assert(t.read(0) == Status::Conflict && !t.total && !t.media && !t.count);
    assert(std::all_of(t.data.begin(), t.data.begin() + 300, [](uint8_t b)
                       { return b == 0; }));
    team_store_test::exchange_media = false;
    assert(Transfer{}.read(0) == Status::Unauthorized);
    assert(snapshots.load(after));
    team_store_test::revoke = true;
    assert(Transfer{}.read(0) == Status::StaleIdentity);
    team_store_test::revoke = false;
    assert(Transfer{}.read(0) == Status::Unauthorized);
    team_ui_set_snapshot_store(nullptr);
    assert(!teamHistorySupported() && Transfer{}.read(0) == Status::Unsupported);
    fs::remove_all(root);
}
