#include "platform/ui/team_ui_store_runtime.h"
#include "gps/gpx/ostream_sink.h"
#include "gps/gpx/track_writer.h"

#include "platform/linux/runtime_paths.h"
#include "platform/linux/team_chat_log_store.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <utility>

namespace team::ui
{
namespace
{

constexpr const char* kSdRootEnv = "TRAIL_MATE_SD_ROOT";
constexpr const char* kSettingsRootEnv = "TRAIL_MATE_SETTINGS_ROOT";
constexpr const char* kTeamBaseDirName = "team";
constexpr const char* kTracksDirName = "tracks";
constexpr const char* kGpxHeader =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<gpx version=\"1.1\" creator=\"Trail-Mate\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
    "<trk>\n"
    "<trkseg>\n";
constexpr uint32_t kMinValidEpoch = 1577836800U; // 2020-01-01

uint64_t team_id_to_u64(const TeamId& id)
{
    uint64_t value = 0;
    for (size_t i = 0; i < id.size(); ++i)
    {
        value |= (static_cast<uint64_t>(id[i]) << (8U * i));
    }
    return value;
}

std::filesystem::path default_storage_root()
{
    return ::platform::linux_runtime::resolve_paths().sd_root;
}

std::string base32_from_u64(uint64_t value)
{
    static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    char buf[13] = {0};
    for (int i = 12; i >= 0; --i)
    {
        buf[i] = kAlphabet[value & 0x1F];
        value >>= 5;
    }
    return std::string(buf, 13);
}

std::string team_dir_from_id(const TeamId& id)
{
    std::string full = base32_from_u64(team_id_to_u64(id));
    const std::size_t first = full.find_first_not_of('A');
    if (first == std::string::npos)
    {
        full = "AAAA";
    }
    else
    {
        full = full.substr(first);
    }
    if (full.size() > 10)
    {
        full = full.substr(full.size() - 10);
    }
    if (full.size() < 4)
    {
        full = std::string(4 - full.size(), 'A') + full;
    }
    return std::string("T_") + full;
}

std::filesystem::path team_base_dir()
{
    return default_storage_root() / kTeamBaseDirName;
}

bool ensure_dir(const std::filesystem::path& dir)
{
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return !ec;
}

bool ensure_team_dir_for_id(const TeamId& id, std::filesystem::path& out_dir)
{
    out_dir = team_base_dir() / team_dir_from_id(id);
    return ensure_dir(out_dir);
}

std::filesystem::path member_track_path_for(const TeamId& team_id, uint32_t member_id)
{
    std::filesystem::path team_dir;
    if (!ensure_team_dir_for_id(team_id, team_dir))
    {
        return {};
    }
    const std::filesystem::path tracks_dir = team_dir / kTracksDirName;
    if (!ensure_dir(tracks_dir))
    {
        return {};
    }

    char name[24] = {0};
    std::snprintf(name, sizeof(name), "%08lX.gpx", static_cast<unsigned long>(member_id));
    return tracks_dir / name;
}

std::string iso_time(std::time_t t)
{
    if (t <= 0)
    {
        t = std::time(nullptr);
    }

    std::tm tm_utc{};
    char buf[32] = {0};
#if defined(_MSC_VER)
    if (gmtime_s(&tm_utc, &t) == 0)
#elif defined(_WIN32)
    if (std::tm* tm_ptr = std::gmtime(&t))
#else
    if (gmtime_r(&t, &tm_utc) != nullptr)
#endif
    {
#if defined(_WIN32) && !defined(_MSC_VER)
        tm_utc = *tm_ptr;
#endif
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        return std::string(buf);
    }
    return std::string("1970-01-01T00:00:00Z");
}

struct TeamUiRuntimeMemory
{
    struct ChatRow : TeamChatLogEntry
    {
        TeamChatSource source{};
        uint32_t received = 0;
    };
    struct Point
    {
        TeamPosSample sample;
        PositionKind kind;
    };
    std::map<uint64_t, std::deque<ChatRow>> chat_logs{};
    std::map<uint64_t, std::deque<Point>> latest_positions{};
};

TeamUiRuntimeMemory& runtime_memory()
{
    static TeamUiRuntimeMemory memory{};
    return memory;
}

constexpr size_t kMaxChatEntriesPerTeam = 128;
constexpr size_t kMaxPosSamplesPerTeam = 96;

TeamUiSnapshotMemoryStore s_snapshot_memory_store{};
ITeamUiSnapshotStore* s_snapshot_store = &s_snapshot_memory_store;

class TeamUiRuntimeChatLogStore final : public ITeamUiChatLogStore
{
  public:
    uint32_t latestReceived(const TeamId& team_id) override
    {
        const auto it = runtime_memory().chat_logs.find(team_id_to_u64(team_id));
        if (it == runtime_memory().chat_logs.end()) return 0;
        for (auto row = it->second.rbegin(); row != it->second.rend(); ++row)
            if (row->received) return row->received;
        return 0;
    }

    TeamChatWrite recordIncoming(const TeamId& team_id, uint32_t peer, uint32_t ts,
                                 team::proto::TeamChatType type, const std::vector<uint8_t>& payload,
                                 const TeamChatSource& source, uint32_t accounted) override
    {
        auto& rows = runtime_memory().chat_logs[team_id_to_u64(team_id)];
        const auto latest = std::max(accounted, latestReceived(team_id));
        std::size_t inspected = 0;
        for (auto row = rows.rbegin(); row != rows.rend() && inspected < kTeamChatReplayWindow; ++row)
        {
            if (!row->received) continue;
            ++inspected;
            if (row->peer_id == peer && row->type == type && source.matches(row->source, ts, row->ts) && row->payload == payload)
                return {true, false, latest};
        }
        if (latest == UINT32_MAX || !appendStructured(team_id, peer, true, ts, type, payload)) return {};
        rows.back().source = source;
        rows.back().received = latest + 1;
        return {true, true, latest + 1};
    }

    bool appendText(const TeamId& team_id,
                    uint32_t peer_id,
                    bool incoming,
                    uint32_t ts,
                    const std::string& text) override
    {
        return appendStructured(team_id,
                                peer_id,
                                incoming,
                                ts,
                                team::proto::TeamChatType::Text,
                                std::vector<uint8_t>(text.begin(), text.end()));
    }

    bool appendStructured(const TeamId& team_id,
                          uint32_t peer_id,
                          bool incoming,
                          uint32_t ts,
                          team::proto::TeamChatType type,
                          const std::vector<uint8_t>& payload) override
    {
        if (!next_id_) return false;
        auto& chat_log = runtime_memory().chat_logs[team_id_to_u64(team_id)];
        TeamUiRuntimeMemory::ChatRow entry;
        entry.local_id = next_id_++;
        entry.incoming = incoming;
        entry.ts = ts;
        entry.peer_id = peer_id;
        entry.type = type;
        entry.payload = payload;
        chat_log.push_back(std::move(entry));
        while (chat_log.size() > kMaxChatEntriesPerTeam)
        {
            chat_log.pop_front();
        }
        return true;
    }

    bool loadRecent(const TeamId& team_id,
                    std::size_t max_count,
                    std::vector<TeamChatLogEntry>& out) override
    {
        std::size_t total = 0;
        return loadPage(team_id, 0, max_count, out, total);
    }

    bool loadPage(const TeamId& team_id, std::size_t offset, std::size_t max_count,
                  std::vector<TeamChatLogEntry>& out, std::size_t& total) override
    {
        out.clear();
        total = 0;
        const auto it = runtime_memory().chat_logs.find(team_id_to_u64(team_id));
        if (it == runtime_memory().chat_logs.end())
        {
            return false;
        }

        const auto& log = it->second;
        total = log.size();
        if (offset >= total) return false;
        const size_t available = total - offset;
        const size_t count = std::min(max_count, available);
        out.reserve(count);
        const auto end = log.begin() + available;
        out.assign(end - count, end);
        return !out.empty();
    }

    bool countIncomingAfter(const TeamId& team_id, uint64_t through, uint32_t& remaining) override
    {
        const auto it = runtime_memory().chat_logs.find(team_id_to_u64(team_id));
        if (!through || it == runtime_memory().chat_logs.end()) return false;
        uint32_t newer = 0;
        for (auto row = it->second.rbegin(); row != it->second.rend(); ++row)
        {
            if (!row->incoming) continue;
            if (row->local_id == through)
            {
                remaining = newer;
                return true;
            }
            ++newer;
        }
        return false;
    }

  private:
    uint64_t next_id_ = 1;
};

TeamUiRuntimeChatLogStore s_chat_log_store{};
ITeamUiChatLogStore* s_chat_log_override = nullptr;

} // namespace

bool TeamUiSnapshotMemoryStore::has_snapshot_ = false;
TeamUiSnapshot TeamUiSnapshotMemoryStore::snapshot_{};

bool TeamUiSnapshotMemoryStore::load(TeamUiSnapshot& out)
{
    if (!has_snapshot_)
    {
        return false;
    }

    out = snapshot_;
    if (this == s_snapshot_store) reconcileTeamChat(out, team_ui_chat_log_store());
    return true;
}

void TeamUiSnapshotMemoryStore::save(const TeamUiSnapshot& in)
{
    snapshot_ = in;
    has_snapshot_ = true;
}

void TeamUiSnapshotMemoryStore::clear()
{
    snapshot_ = TeamUiSnapshot{};
    has_snapshot_ = false;
    runtime_memory() = TeamUiRuntimeMemory{};
}

ITeamUiSnapshotStore& team_ui_snapshot_store()
{
    return *s_snapshot_store;
}

void team_ui_set_snapshot_store(ITeamUiSnapshotStore* store)
{
    s_snapshot_store = store ? store : &s_snapshot_memory_store;
}

ITeamUiStore& team_ui_get_store()
{
    return team_ui_snapshot_store();
}

void team_ui_set_store(ITeamUiStore* store)
{
    team_ui_set_snapshot_store(store);
}

ITeamUiChatLogStore& team_ui_chat_log_store()
{
    return s_chat_log_override ? *s_chat_log_override : s_chat_log_store;
}

void team_ui_set_chat_log_store(ITeamUiChatLogStore* store)
{
    s_chat_log_override = store;
}

bool team_ui_append_key_event(const TeamId& team_id,
                              TeamKeyEventType type,
                              uint32_t event_seq,
                              uint32_t ts,
                              const uint8_t* payload,
                              size_t len)
{
    (void)ts;
    (void)payload;
    (void)len;

    TeamUiSnapshot snapshot{};
    if (team_ui_snapshot_store().load(snapshot) && snapshot.has_team_id && snapshot.team_id != team_id)
    {
        if (type != TeamKeyEventType::TeamCreated) return false;
        snapshot = {};
    }
    if (!snapshot.has_team_id) snapshot.team_chat_received = team_ui_chat_log_store().latestReceived(team_id);
    snapshot.team_chat_unread = retainedTeamUnread(snapshot.has_team_id, snapshot.team_id, true, team_id, snapshot.team_chat_unread);
    snapshot.team_id = team_id;
    snapshot.has_team_id = true;
    snapshot.last_event_seq = event_seq;

    if (type == TeamKeyEventType::TeamCreated)
    {
        snapshot.in_team = true;
        snapshot.self_is_leader = true;
        snapshot.kicked_out = false;
    }

    return team_ui_snapshot_store().trySave(snapshot);
}

bool team_ui_posring_append(const TeamId& team_id,
                            uint32_t member_id,
                            int32_t lat_e7,
                            int32_t lon_e7,
                            int16_t alt_m,
                            uint16_t speed_dmps,
                            uint32_t ts,
                            PositionKind kind)
{
    auto& positions = runtime_memory().latest_positions[team_id_to_u64(team_id)];
    TeamPosSample sample;
    sample.member_id = member_id;
    sample.lat_e7 = lat_e7;
    sample.lon_e7 = lon_e7;
    sample.alt_m = alt_m;
    sample.speed_dmps = speed_dmps;
    sample.ts = ts;
    positions.push_back({sample, kind});
    while (positions.size() > kMaxPosSamplesPerTeam)
    {
        positions.pop_front();
    }
    return true;
}

bool team_ui_posring_load_latest(const TeamId& team_id, std::vector<TeamPosSample>& out, PositionKind kind)
{
    out.clear();
    const auto it = runtime_memory().latest_positions.find(team_id_to_u64(team_id));
    if (it == runtime_memory().latest_positions.end())
    {
        return false;
    }

    // Match the ESP position-ring contract: one newest sample per member.
    // The bounded ring is history; its oldest entry must not become the map's
    // selected current location after a newer RF update arrives.
    for (const auto& point : it->second)
    {
        if (point.kind != kind) continue;
        const auto& sample = point.sample;
        auto member = std::find_if(out.begin(), out.end(), [&](const TeamPosSample& value)
                                   { return value.member_id == sample.member_id; });
        if (member == out.end()) out.push_back(sample);
        else if (sample.ts > member->ts) *member = sample;
    }
    return !out.empty();
}

bool team_ui_chatlog_append(const TeamId& team_id,
                            uint32_t peer_id,
                            bool incoming,
                            uint32_t ts,
                            const std::string& text)
{
    return team_ui_chat_log_store().appendText(team_id,
                                               peer_id,
                                               incoming,
                                               ts,
                                               text);
}

bool team_ui_chatlog_append_structured(const TeamId& team_id,
                                       uint32_t peer_id,
                                       bool incoming,
                                       uint32_t ts,
                                       team::proto::TeamChatType type,
                                       const std::vector<uint8_t>& payload)
{
    return team_ui_chat_log_store().appendStructured(team_id,
                                                     peer_id,
                                                     incoming,
                                                     ts,
                                                     type,
                                                     payload);
}

bool team_ui_chatlog_load_recent(const TeamId& team_id,
                                 size_t max_count,
                                 std::vector<TeamChatLogEntry>& out)
{
    return team_ui_chat_log_store().loadRecent(team_id, max_count, out);
}

bool team_ui_save_keys_now(const TeamId& team_id,
                           uint32_t key_id,
                           const std::array<uint8_t, team::proto::kTeamChannelPskSize>& psk)
{
    TeamUiSnapshot snapshot{};
    if (team_ui_snapshot_store().load(snapshot) && snapshot.has_team_id && snapshot.team_id != team_id)
    {
        if (snapshot.in_team && !snapshot.pending_join) return false;
        snapshot = {};
    }
    if (!snapshot.has_team_id) snapshot.team_chat_received = team_ui_chat_log_store().latestReceived(team_id);
    snapshot.team_chat_unread = retainedTeamUnread(snapshot.has_team_id, snapshot.team_id, true, team_id, snapshot.team_chat_unread);
    snapshot.team_id = team_id;
    snapshot.has_team_id = true;
    snapshot.security_round = key_id;
    snapshot.team_psk = psk;
    snapshot.has_team_psk = true;
    return team_ui_snapshot_store().trySave(snapshot);
}

bool team_ui_append_member_track(const TeamId& team_id,
                                 uint32_t member_id,
                                 const team::proto::TeamTrackMessage& track)
{
    if (track.points.empty() || track.valid_mask == 0)
    {
        return false;
    }

    bool has_valid = false;
    for (size_t i = 0; i < track.points.size(); ++i)
    {
        if ((track.valid_mask & (1u << static_cast<uint32_t>(i))) != 0)
        {
            has_valid = true;
            break;
        }
    }
    if (!has_valid)
    {
        return false;
    }

    const std::filesystem::path path = member_track_path_for(team_id, member_id);
    if (path.empty())
    {
        return false;
    }

    std::error_code ec;
    const bool file_exists = std::filesystem::exists(path, ec) && !ec;
    std::ofstream stream(path, std::ios::binary | std::ios::app);
    if (!stream.is_open())
    {
        return false;
    }

    if (!file_exists || std::filesystem::file_size(path, ec) == 0 || ec)
    {
        stream << kGpxHeader;
    }

    for (size_t i = 0; i < track.points.size(); ++i)
    {
        if ((track.valid_mask & (1u << static_cast<uint32_t>(i))) == 0)
        {
            continue;
        }

        const auto& pt = track.points[i];
        const double lat = static_cast<double>(pt.lat_e7) / 1e7;
        const double lon = static_cast<double>(pt.lon_e7) / 1e7;
        const uint32_t ts = track.start_ts + static_cast<uint32_t>(track.interval_s) * static_cast<uint32_t>(i);

        const std::string time_str = ts >= kMinValidEpoch ? iso_time(static_cast<std::time_t>(ts)) : "";
        ::gps::gpx::OstreamSink output(stream);
        if (!::gps::gpx::writeTrackPoint(output, lat, lon, time_str, 0, 7)) return false;
    }
    stream.flush();
    return stream.good();
}

bool team_ui_get_member_track_path(const TeamId& team_id, uint32_t member_id, std::string& out_path)
{
    const std::filesystem::path path = member_track_path_for(team_id, member_id);
    if (path.empty())
    {
        out_path.clear();
        return false;
    }
    out_path = path.string();
    return true;
}

} // namespace team::ui
