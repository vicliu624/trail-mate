#include "gps/gpx/track_writer.h"
#include "platform/esp/arduino_common/gps/sd_gpx_output.h"
#if (defined(ESP_PLATFORM) && !defined(ARDUINO)) || defined(TRAIL_MATE_USB_HOSTLINK_AUTOSTART)
#define TRAILMATE_TEAM_HISTORY_EXPORT 1
#include <atomic>
#endif
/**
 * @file team_ui_store.cpp
 * @brief ESP/SD-backed Team UI snapshot store (kept outside ui_shared)
 */

#include "platform/ui/team_ui_store_runtime.h"
#include "ui/team_persistence/team_ui_snapshot_codec.h"

#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "sys/clock.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace team
{
namespace ui
{

bool TeamUiSnapshotMemoryStore::has_snapshot_ = false;
TeamUiSnapshot TeamUiSnapshotMemoryStore::snapshot_{};

namespace
{
using ::platform::esp::arduino_common::storage::sd_card_ready;
using ::platform::esp::arduino_common::storage::sd_exists;
using ::platform::esp::arduino_common::storage::sd_media_session;
using ::platform::esp::arduino_common::storage::sd_mkdir;
using ::platform::esp::arduino_common::storage::sd_remove;
using ::platform::esp::arduino_common::storage::sd_rename;
using ::platform::esp::arduino_common::storage::SdRuntimeFile;

constexpr const char* kBaseDir = "/team";
constexpr size_t kFullTeamDirectoryLength = 15; // T_ and all 13 base32 digits.
constexpr const char* kCurrentPath = "/team/current.txt";
constexpr const char* kCurrentTmpPath = "/team/current.tmp";
constexpr const char* kSnapshotName = "snapshot.bin";
constexpr const char* kSnapshotTmpName = "snapshot.tmp";
constexpr const char* kEventsName = "events.log";
constexpr const char* kKeysName = "keys.bin";
constexpr const char* kKeysTmpName = "keys.tmp";
constexpr const char* kPosringName = "posring-v2.log";
constexpr const char* kChatlogName = "chatlog.log";
constexpr const char* kChatlogOldName = "chatlog.old";
constexpr const char* kTracksDirName = "tracks";
constexpr const char* kGpxHeader =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<gpx version=\"1.1\" creator=\"Trail-Mate\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
    "<trk>\n"
    "<trkseg>\n";

constexpr uint16_t kEventVersion = 1;
constexpr uint8_t kKeysVersion = 1;
constexpr uint8_t kPosringVersion = 2;
constexpr uint8_t kChatlogVersionV1 = 1;
constexpr uint8_t kChatlogVersionV2 = 2;
constexpr uint8_t kChatlogVersionV3 = 3;
constexpr size_t kReceiptHeaderBytes = 28;

bool chatRecordBoundary(const uint8_t* header, size_t available, size_t remaining,
                        size_t& bytes, size_t& payload)
{
    if (available < 4 || header[0] != 'C' || header[1] != 'H') return false;
    if (header[2] == kChatlogVersionV1) bytes = 16;
    else if (header[2] == kChatlogVersionV2) bytes = 20;
    else if (header[2] == kChatlogVersionV3) bytes = kReceiptHeaderBytes;
    else return false;
    if (available < bytes || remaining < bytes) return false;
    const auto at = header[2] == kChatlogVersionV1 ? 12 : 16;
    payload = header[at] | (static_cast<size_t>(header[at + 1]) << 8);
    return payload <= remaining - bytes;
}

uint32_t chatReceiptSerial(const uint8_t* header)
{
    return static_cast<uint32_t>(header[13]) | (static_cast<uint32_t>(header[14]) << 8) |
           (static_cast<uint32_t>(header[15]) << 16) | (static_cast<uint32_t>(header[18]) << 24);
}

constexpr uint8_t kRoleNone = 0;
constexpr uint8_t kRoleMember = 1;
constexpr uint8_t kRoleLeader = 2;

constexpr uint32_t kPosRecSize = 28;
constexpr uint32_t kPosRingCapacity = kPosRecSize * 512;
constexpr uint32_t kPosHeaderSize = 24;
constexpr uint32_t kPosMinIntervalSec = 15;
constexpr uint32_t kPosMaxIntervalSec = 30;
constexpr float kPosMinDistanceM = 20.0f;
constexpr size_t kChatlogMaxBytes = 256 * 1024;
constexpr uint32_t kMinValidEpoch = 1577836800U; // 2020-01-01

uint32_t now_secs()
{
    return sys::uptime_seconds_now();
}

uint32_t member_presence_fingerprint(const TeamUiSnapshot& in)
{
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t value)
    {
        h ^= value;
        h *= 16777619u;
    };
    mix(static_cast<uint32_t>(in.members.size()));
    for (const auto& member : in.members)
    {
        mix(member.node_id);
        mix(member.leader ? 1U : 0U);
        mix(member.last_seen_s);
    }
    return h;
}

uint64_t team_id_to_u64(const TeamId& id)
{
    uint64_t value = 0;
    for (size_t i = 0; i < id.size(); ++i)
    {
        value |= (static_cast<uint64_t>(id[i]) << (8 * i));
    }
    return value;
}

TeamId team_id_from_u64(uint64_t value)
{
    TeamId id{};
    for (size_t i = 0; i < id.size(); ++i)
    {
        id[i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
    }
    return id;
}

std::string base32_from_u64(uint64_t value)
{
    static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    char buf[13];
    for (int i = 12; i >= 0; --i)
    {
        buf[i] = kAlphabet[value & 0x1F];
        value >>= 5;
    }
    return std::string(buf, 13);
}

std::string legacy_team_dir(const TeamId& id)
{
    std::string full = base32_from_u64(team_id_to_u64(id));
    size_t first = full.find_first_not_of('A');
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

bool load_snapshot_from_path(const std::string& snapshot_path, TeamUiSnapshot& out);
bool load_keys_from_path(const std::string& keys_path, TeamUiSnapshot& out);

bool legacy_team_matches(const std::string& legacy, const TeamId& id)
{
    const auto dir = std::string(kBaseDir) + "/" + legacy;
    if (!sd_exists(dir.c_str())) return false;
    TeamUiSnapshot owner;
    auto snapshot = dir + "/" + kSnapshotName;
    if (!sd_exists(snapshot.c_str())) snapshot += ".bak";
    if (sd_exists(snapshot.c_str()) &&
        (!load_snapshot_from_path(snapshot, owner) || !owner.has_team_id || owner.team_id != id)) return false;
    const auto keys = dir + "/" + kKeysName;
    if (sd_exists(keys.c_str()) &&
        (!load_keys_from_path(keys, owner) || !owner.has_team_id || owner.team_id != id)) return false;
    return owner.has_team_id;
}

std::string team_dir_from_id(const TeamId& id)
{
    // Older directories kept only the low 50 bits. Never use that suffix
    // alone as proof of ownership, nor merge two histories during recovery.
    const auto full = "T_" + base32_from_u64(team_id_to_u64(id));
    if (sd_exists((std::string(kBaseDir) + "/" + full).c_str())) return full;
    const auto legacy = legacy_team_dir(id);
    return legacy_team_matches(legacy, id) ? legacy : full;
}

bool ensure_dir(const char* path)
{
    if (sd_exists(path))
    {
        return true;
    }
    return sd_mkdir(path);
}

std::string iso_time(time_t t)
{
    if (t <= 0)
    {
        t = time(nullptr);
    }
    struct tm tm_utc
    {
    };
    char buf[32] = {0};
    if (t > 0 && gmtime_r(&t, &tm_utc))
    {
        strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        return std::string(buf);
    }
    return std::string("1970-01-01T00:00:00Z");
}

std::string trim_copy(const std::string& value)
{
    std::size_t start = 0;
    while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start])) != 0)
    {
        ++start;
    }

    std::size_t end = value.size();
    while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)
    {
        --end;
    }

    return value.substr(start, end - start);
}

std::string read_line(SdRuntimeFile& file)
{
    std::string line;
    while (file.available())
    {
        const int raw = file.read_byte();
        if (raw < 0 || raw == '\n')
        {
            break;
        }
        if (raw != '\r')
        {
            line.push_back(static_cast<char>(raw));
        }
    }
    return trim_copy(line);
}

bool read_current_dir(std::string& out_dir)
{
    if (!sd_card_ready() || !sd_exists(kCurrentPath))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(kCurrentPath, "r"))
    {
        return false;
    }
    const std::string line = read_line(f);
    f.close();
    if (line.empty())
    {
        return false;
    }
    out_dir = line;
    return true;
}

bool write_current_dir(const std::string& dir)
{
    if (!sd_card_ready())
    {
        return false;
    }
    if (!ensure_dir(kBaseDir))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(kCurrentTmpPath, "w"))
    {
        return false;
    }
    f.print(dir.c_str());
    f.print("\n");
    f.flush();
    f.close();
    if (sd_exists(kCurrentPath))
    {
        sd_remove(kCurrentPath);
    }
    return sd_rename(kCurrentTmpPath, kCurrentPath);
}

bool clear_current_dir()
{
    if (!sd_card_ready())
    {
        return false;
    }
    if (sd_exists(kCurrentPath))
    {
        sd_remove(kCurrentPath);
    }
    if (sd_exists(kCurrentTmpPath))
    {
        sd_remove(kCurrentTmpPath);
    }
    return true;
}

bool ensure_team_dir_for_id_internal(const TeamId& id, std::string& out_dir_path, bool update_current)
{
    if (!sd_card_ready())
    {
        return false;
    }
    if (!ensure_dir(kBaseDir))
    {
        return false;
    }
    std::string dir = team_dir_from_id(id);
    out_dir_path = std::string(kBaseDir) + "/" + dir;
    if (!ensure_dir(out_dir_path.c_str()))
    {
        return false;
    }
    if (update_current)
    {
        write_current_dir(dir);
    }
    return true;
}

bool ensure_team_dir_for_id(const TeamId& id, std::string& out_dir_path)
{
    return ensure_team_dir_for_id_internal(id, out_dir_path, true);
}

void write_u8(SdRuntimeFile& f, uint8_t v)
{
    f.write(&v, 1);
}

void write_u16(SdRuntimeFile& f, uint16_t v)
{
    uint8_t b[2] = {
        static_cast<uint8_t>(v & 0xFF),
        static_cast<uint8_t>((v >> 8) & 0xFF)};
    f.write(b, 2);
}

void write_u32(SdRuntimeFile& f, uint32_t v)
{
    uint8_t b[4];
    for (int i = 0; i < 4; ++i)
    {
        b[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
    }
    f.write(b, 4);
}

void write_u64(SdRuntimeFile& f, uint64_t v)
{
    uint8_t b[8];
    for (int i = 0; i < 8; ++i)
    {
        b[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
    }
    f.write(b, 8);
}

bool read_u8(const std::vector<uint8_t>& buf, size_t& off, uint8_t& out)
{
    if (off + 1 > buf.size())
    {
        return false;
    }
    out = buf[off];
    off += 1;
    return true;
}

bool read_u16(const std::vector<uint8_t>& buf, size_t& off, uint16_t& out)
{
    if (off + 2 > buf.size())
    {
        return false;
    }
    out = static_cast<uint16_t>(buf[off]) |
          (static_cast<uint16_t>(buf[off + 1]) << 8);
    off += 2;
    return true;
}

bool read_u32(const std::vector<uint8_t>& buf, size_t& off, uint32_t& out)
{
    if (off + 4 > buf.size())
    {
        return false;
    }
    out = static_cast<uint32_t>(buf[off]) |
          (static_cast<uint32_t>(buf[off + 1]) << 8) |
          (static_cast<uint32_t>(buf[off + 2]) << 16) |
          (static_cast<uint32_t>(buf[off + 3]) << 24);
    off += 4;
    return true;
}

bool read_u64(const std::vector<uint8_t>& buf, size_t& off, uint64_t& out)
{
    if (off + 8 > buf.size())
    {
        return false;
    }
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
    {
        v |= (static_cast<uint64_t>(buf[off + i]) << (8 * i));
    }
    out = v;
    off += 8;
    return true;
}

int find_member_index(const TeamUiSnapshot& snap, uint32_t node_id)
{
    for (size_t i = 0; i < snap.members.size(); ++i)
    {
        if (snap.members[i].node_id == node_id)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void apply_key_event(TeamUiSnapshot& snap, TeamKeyEventType type, const std::vector<uint8_t>& payload)
{
    size_t off = 0;
    if (type == TeamKeyEventType::TeamCreated)
    {
        uint64_t team_id = 0;
        uint32_t leader_id = 0;
        uint32_t epoch = 0;
        if (!read_u64(payload, off, team_id) ||
            !read_u32(payload, off, leader_id) ||
            !read_u32(payload, off, epoch))
        {
            return;
        }
        snap.team_id = team_id_from_u64(team_id);
        snap.has_team_id = true;
        snap.in_team = true;
        snap.security_round = epoch;
        snap.self_is_leader = (leader_id == 0);
        if (find_member_index(snap, leader_id) < 0)
        {
            TeamMemberUi leader;
            leader.node_id = leader_id;
            leader.leader = true;
            snap.members.push_back(leader);
        }
    }
    else if (type == TeamKeyEventType::MemberAccepted)
    {
        uint32_t member_id = 0;
        uint8_t role = kRoleMember;
        if (!read_u32(payload, off, member_id))
        {
            return;
        }
        if (off < payload.size())
        {
            uint8_t role_in = 0;
            if (read_u8(payload, off, role_in))
            {
                role = role_in;
            }
        }
        int idx = find_member_index(snap, member_id);
        if (idx < 0)
        {
            TeamMemberUi m;
            m.node_id = member_id;
            snap.members.push_back(m);
            idx = static_cast<int>(snap.members.size() - 1);
        }
        snap.members[idx].leader = (role == kRoleLeader);
        if (member_id == 0)
        {
            snap.self_is_leader = (role == kRoleLeader);
            snap.in_team = true;
        }
    }
    else if (type == TeamKeyEventType::MemberKicked)
    {
        uint32_t member_id = 0;
        if (!read_u32(payload, off, member_id))
        {
            return;
        }
        int idx = find_member_index(snap, member_id);
        if (idx >= 0)
        {
            snap.members.erase(snap.members.begin() + idx);
        }
        if (member_id == 0)
        {
            snap.in_team = false;
            snap.self_is_leader = false;
        }
    }
    else if (type == TeamKeyEventType::LeaderTransferred)
    {
        uint32_t leader_id = 0;
        if (!read_u32(payload, off, leader_id))
        {
            return;
        }
        for (auto& m : snap.members)
        {
            m.leader = false;
        }
        int idx = find_member_index(snap, leader_id);
        if (idx < 0)
        {
            TeamMemberUi leader;
            leader.node_id = leader_id;
            leader.leader = true;
            snap.members.push_back(leader);
        }
        else
        {
            snap.members[idx].leader = true;
        }
        snap.self_is_leader = (leader_id == 0);
    }
    else if (type == TeamKeyEventType::EpochRotated)
    {
        uint32_t epoch = 0;
        if (!read_u32(payload, off, epoch))
        {
            return;
        }
        snap.security_round = epoch;
    }
}

bool load_snapshot_from_path(const std::string& snapshot_path, TeamUiSnapshot& out)
{
    if (!sd_exists(snapshot_path.c_str()))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(snapshot_path.c_str(), "r"))
    {
        return false;
    }
    size_t file_size = f.size();
    if (file_size < 32 || file_size > 65536) return false;
    std::vector<uint8_t> buf(file_size);
    bool ok = (f.read(buf.data(), buf.size()) == buf.size());
    f.close();
    if (!ok || buf.size() < 32)
    {
        return false;
    }

    return ::ui::team_persistence::decodeTeamUiSnapshot(buf.data(),
                                                        buf.size(),
                                                        out);
}

bool save_snapshot_to_path(const std::string& dir_path, const TeamUiSnapshot& in)
{
    if (!sd_card_ready())
    {
        return false;
    }
    if (!ensure_dir(kBaseDir))
    {
        return false;
    }
    if (!ensure_dir(dir_path.c_str()))
    {
        return false;
    }

    std::string tmp_path = dir_path + "/" + kSnapshotTmpName;
    std::string out_path = dir_path + "/" + kSnapshotName;

    std::vector<uint8_t> encoded;
    if (!::ui::team_persistence::encodeTeamUiSnapshot(in, now_secs(), encoded))
    {
        return false;
    }

    SdRuntimeFile f;
    if (!f.open(tmp_path.c_str(), "w"))
    {
        return false;
    }

    const bool written = f.write(encoded.data(), encoded.size()) == encoded.size() && f.flush();
    f.close();
    if (!written) return false;
    // SdFat will not replace a file. Keep the committed unread value
    // recoverable until the new file has actually been published.
    const auto backup = out_path + ".bak";
    const bool previous = sd_exists(out_path.c_str());
    if (previous)
    {
        if (sd_exists(backup.c_str()) && !sd_remove(backup.c_str())) return false;
        if (!sd_rename(out_path.c_str(), backup.c_str())) return false;
    }
    if (!sd_rename(tmp_path.c_str(), out_path.c_str()))
    {
        if (previous) (void)sd_rename(backup.c_str(), out_path.c_str());
        return false;
    }
    if (previous || sd_exists(backup.c_str())) (void)sd_remove(backup.c_str());
    return true;
}

bool load_keys_from_path(const std::string& keys_path, TeamUiSnapshot& out)
{
    if (!sd_exists(keys_path.c_str()))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(keys_path.c_str(), "r"))
    {
        return false;
    }
    size_t file_size = f.size();
    if (file_size != 20 + out.team_psk.size()) return false;
    std::vector<uint8_t> buf(file_size);
    bool ok = (f.read(buf.data(), buf.size()) == buf.size());
    f.close();
    if (!ok || buf.size() < 22)
    {
        return false;
    }
    if (std::memcmp(buf.data(), "TMK1", 4) != 0)
    {
        return false;
    }
    size_t off = 4;
    uint8_t version = 0;
    uint8_t psk_len = 0;
    uint16_t reserved = 0;
    uint64_t team_id = 0;
    uint32_t key_id = 0;
    if (!read_u8(buf, off, version) ||
        !read_u8(buf, off, psk_len) ||
        !read_u16(buf, off, reserved) ||
        !read_u64(buf, off, team_id) ||
        !read_u32(buf, off, key_id))
    {
        return false;
    }
    if (version != kKeysVersion || psk_len != out.team_psk.size() ||
        off + psk_len != buf.size() ||
        (out.has_team_id && out.team_id != team_id_from_u64(team_id)))
    {
        return false;
    }
    out.team_id = team_id_from_u64(team_id);
    out.has_team_id = (team_id != 0);
    out.security_round = key_id;
    std::fill(out.team_psk.begin(), out.team_psk.end(), 0);
    std::memcpy(out.team_psk.data(), buf.data() + off, psk_len);
    out.has_team_psk = true;
    return true;
}

bool save_keys_to_path(const std::string& dir_path, const TeamUiSnapshot& in)
{
    if (!in.has_team_id || !in.has_team_psk)
    {
        return false;
    }
    std::string tmp_path = dir_path + "/" + kKeysTmpName;
    std::string out_path = dir_path + "/" + kKeysName;
    SdRuntimeFile f;
    if (!f.open(tmp_path.c_str(), "w"))
    {
        return false;
    }
    f.write(reinterpret_cast<const uint8_t*>("TMK1"), 4);
    write_u8(f, kKeysVersion);
    write_u8(f, static_cast<uint8_t>(in.team_psk.size()));
    write_u16(f, 0);
    write_u64(f, team_id_to_u64(in.team_id));
    write_u32(f, in.security_round);
    f.write(in.team_psk.data(), in.team_psk.size());
    f.flush();
    f.close();
    if (sd_exists(out_path.c_str()))
    {
        sd_remove(out_path.c_str());
    }
    return sd_rename(tmp_path.c_str(), out_path.c_str());
}

bool load_events_apply(const std::string& events_path, TeamUiSnapshot& out)
{
    if (!sd_exists(events_path.c_str()))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(events_path.c_str(), "r"))
    {
        return false;
    }
    size_t file_size = f.size();
    std::vector<uint8_t> buf(file_size);
    bool ok = (f.read(buf.data(), buf.size()) == buf.size());
    f.close();
    if (!ok)
    {
        return false;
    }

    size_t off = 0;
    uint32_t last_seq = out.last_event_seq;
    bool applied = false;

    while (off + 12 <= buf.size())
    {
        if (buf[off] != 'E' || buf[off + 1] != 'V')
        {
            break;
        }
        off += 2;
        uint8_t version = 0;
        uint8_t type = 0;
        uint32_t seq = 0;
        uint32_t ts = 0;
        uint16_t payload_len = 0;
        uint16_t reserved = 0;
        if (!read_u8(buf, off, version) ||
            !read_u8(buf, off, type) ||
            !read_u32(buf, off, seq) ||
            !read_u32(buf, off, ts) ||
            !read_u16(buf, off, payload_len) ||
            !read_u16(buf, off, reserved))
        {
            break;
        }
        if (version != kEventVersion)
        {
            break;
        }
        if (off + payload_len > buf.size())
        {
            break;
        }
        if (seq > last_seq)
        {
            std::vector<uint8_t> payload;
            if (payload_len > 0)
            {
                payload.assign(buf.begin() + off, buf.begin() + off + payload_len);
            }
            apply_key_event(out, static_cast<TeamKeyEventType>(type), payload);
            out.last_event_seq = seq;
            applied = true;
        }
        off += payload_len;
        (void)ts;
        (void)reserved;
    }
    return applied;
}

bool append_event(const TeamId& team_id, TeamKeyEventType type,
                  uint32_t event_seq, uint32_t ts,
                  const uint8_t* payload, size_t len)
{
    if (!sd_card_ready())
    {
        return false;
    }
    std::string dir_path;
    if (!ensure_team_dir_for_id(team_id, dir_path))
    {
        return false;
    }

    std::string events_path = dir_path + "/" + kEventsName;
    SdRuntimeFile f;
    if (!f.open(events_path.c_str(), "a"))
    {
        return false;
    }
    f.write(reinterpret_cast<const uint8_t*>("EV"), 2);
    write_u8(f, kEventVersion);
    write_u8(f, static_cast<uint8_t>(type));
    write_u32(f, event_seq);
    write_u32(f, ts);
    write_u16(f, static_cast<uint16_t>(len));
    write_u16(f, 0);
    if (payload && len > 0)
    {
        f.write(payload, len);
    }
    f.flush();
    f.close();
    return true;
}

struct PosThrottleState
{
    uint32_t member_id = 0;
    uint32_t ts = 0;
    int32_t lat_e7 = 0;
    int32_t lon_e7 = 0;
};

std::vector<PosThrottleState> s_pos_throttle;

bool should_write_pos(const TeamId& team, uint32_t member_id, int32_t lat_e7, int32_t lon_e7, uint32_t ts)
{
    static TeamId active_team{};
    if (active_team != team)
    {
        active_team = team;
        s_pos_throttle.clear();
    }
    for (auto& item : s_pos_throttle)
    {
        if (item.member_id != member_id)
        {
            continue;
        }
        uint32_t dt = (ts > item.ts) ? (ts - item.ts) : 0;
        if (dt >= kPosMaxIntervalSec)
        {
            item.ts = ts;
            item.lat_e7 = lat_e7;
            item.lon_e7 = lon_e7;
            return true;
        }
        if (dt < kPosMinIntervalSec)
        {
            return false;
        }
        float dlat = (lat_e7 - item.lat_e7) / 1e7f;
        float dlon = (lon_e7 - item.lon_e7) / 1e7f;
        float meters_per_deg = 111320.0f;
        float lat_m = dlat * meters_per_deg;
        float lon_m = dlon * meters_per_deg;
        float dist = std::sqrt(lat_m * lat_m + lon_m * lon_m);
        if (dist < kPosMinDistanceM)
        {
            return false;
        }
        item.ts = ts;
        item.lat_e7 = lat_e7;
        item.lon_e7 = lon_e7;
        return true;
    }
    PosThrottleState state;
    state.member_id = member_id;
    state.ts = ts;
    state.lat_e7 = lat_e7;
    state.lon_e7 = lon_e7;
    s_pos_throttle.push_back(state);
    return true;
}

bool init_posring(SdRuntimeFile& f)
{
    uint8_t header[kPosHeaderSize] = {'P', 'S', 'R', '2', kPosringVersion};
    for (unsigned i = 0; i < 4; ++i)
    {
        header[8 + i] = static_cast<uint8_t>(kPosRingCapacity >> (8 * i));
        header[16 + i] = static_cast<uint8_t>(kPosRecSize >> (8 * i));
    }
    return f.seek(0) && f.write(header, sizeof(header)) == sizeof(header) && f.flush();
}

bool read_posring_header(SdRuntimeFile& f, uint32_t& write_offset)
{
    if (!f.seek(0)) return false;
    uint8_t header[kPosHeaderSize];
    if (f.read(header, sizeof(header)) != sizeof(header))
    {
        return false;
    }
    if (std::memcmp(header, "PSR2", 4) != 0 || header[4] != kPosringVersion)
    {
        return false;
    }
    uint32_t data_capacity = static_cast<uint32_t>(header[8]) |
                             (static_cast<uint32_t>(header[9]) << 8) |
                             (static_cast<uint32_t>(header[10]) << 16) |
                             (static_cast<uint32_t>(header[11]) << 24);
    uint32_t offset = static_cast<uint32_t>(header[12]) |
                      (static_cast<uint32_t>(header[13]) << 8) |
                      (static_cast<uint32_t>(header[14]) << 16) |
                      (static_cast<uint32_t>(header[15]) << 24);
    uint32_t rec_size = static_cast<uint32_t>(header[16]) |
                        (static_cast<uint32_t>(header[17]) << 8) |
                        (static_cast<uint32_t>(header[18]) << 16) |
                        (static_cast<uint32_t>(header[19]) << 24);
    if (data_capacity != kPosRingCapacity || rec_size != kPosRecSize)
    {
        return false;
    }
    if (offset >= data_capacity || offset % kPosRecSize != 0)
    {
        return false;
    }
    write_offset = offset;
    return true;
}

bool write_posring_header(SdRuntimeFile& f, uint32_t write_offset)
{
    uint8_t header[kPosHeaderSize] = {'P', 'S', 'R', '2', kPosringVersion};
    for (unsigned i = 0; i < 4; ++i)
    {
        header[8 + i] = static_cast<uint8_t>(kPosRingCapacity >> (8 * i));
        header[12 + i] = static_cast<uint8_t>(write_offset >> (8 * i));
        header[16 + i] = static_cast<uint8_t>(kPosRecSize >> (8 * i));
    }
    return f.seek(0) && f.write(header, sizeof(header)) == sizeof(header) && f.flush();
}

TeamUiSnapshot s_cached_snapshot{};
bool s_has_cached_snapshot = false;

#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
// The Team owner publishes scalar facts after an ordinary restore or edit.
// A management worker never materializes a snapshot or reads the key file.
// An odd revision denotes an in-progress change. Readers never wait for it.
struct HistoryChange
{
    std::atomic<uint32_t>& revision;
    explicit HistoryChange(std::atomic<uint32_t>& value) : revision(value) { ++revision; }
    ~HistoryChange() { ++revision; }
};

class ActiveChatAccess
{
  public:
    void publish(const TeamUiSnapshot* snapshot, uint32_t session)
    {
        TeamChatAccess scope;
        if (snapshot) (void)projectTeamChatAccess(*snapshot, scope);
        const auto id = team_id_to_u64(scope.team_id);
        const auto low = static_cast<uint32_t>(id);
        const auto high = static_cast<uint32_t>(id >> 32);
        if (low_ == low && high_ == high && round_ == scope.security_round && media_ == session) return;
        HistoryChange change(revision_);
        low_ = low;
        high_ = high;
        round_ = scope.security_round;
        media_ = session;
    }

    bool read(TeamChatAccess& out) const
    {
        out = {};
        const auto before = revision();
        if (before & 1U) return false;
        const auto id = (static_cast<uint64_t>(high_.load()) << 32) | low_.load();
        const uint32_t round = round_.load();
        if (!id || !round || media_ != sd_media_session() || before != revision()) return false;
        out = {team_id_from_u64(id), round};
        return true;
    }

    uint32_t revision() const { return revision_.load(); }

  private:
    std::atomic<uint32_t> revision_{0}, low_{0}, high_{0}, round_{0}, media_{0};
};
ActiveChatAccess active_chat;
#endif

class TeamUiSnapshotStorePersisted : public ITeamUiSnapshotStore
{
  public:
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
    bool chatAccess(TeamChatAccess& out) const override
    {
        return active_chat.read(out);
    }
#endif
    bool load(TeamUiSnapshot& out) override
    {
        const auto session = sd_media_session();
        if (s_has_cached_snapshot && session == cached_session_)
        {
            out = s_cached_snapshot;
            reconcileTeamChat(out, team_ui_chat_log_store());
            return true;
        }
        if (!sd_card_ready())
        {
            return false;
        }

        TeamUiSnapshot snap;
        std::string dir;
        if (!read_current_dir(dir) || dir.size() < 6 || dir.size() > kFullTeamDirectoryLength ||
            dir.compare(0, 2, "T_") != 0 || dir.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ234567", 2) != std::string::npos)
            return false;
        auto restore = [&](const std::string& folder)
        {
            bool loaded = false;
            std::string dir_path = std::string(kBaseDir) + "/" + folder;
            std::string snapshot_path = dir_path + "/" + kSnapshotName;
            if (load_snapshot_from_path(snapshot_path, snap) ||
                (!sd_exists(snapshot_path.c_str()) && load_snapshot_from_path(snapshot_path + ".bak", snap)))
            {
                loaded = true;
            }
            std::string keys_path = dir_path + "/" + kKeysName;
            if (load_keys_from_path(keys_path, snap))
            {
                loaded = true;
            }
            std::string events_path = dir_path + "/" + kEventsName;
            if (load_events_apply(events_path, snap))
            {
                loaded = true;
            }
            return loaded && snap.has_team_id;
        };
        if (!restore(dir)) return false;
        const auto selected = team_dir_from_id(snap.team_id);
        if (dir != selected)
        {
            // A stale pointer can still name the abbreviated directory.
            // Once a full directory exists only that history may be used.
            const auto expected = snap.team_id;
            if (dir != legacy_team_dir(expected)) return false;
            snap = {};
            if (!restore(selected) || snap.team_id != expected) return false;
        }
        if (session != sd_media_session()) return false;

        snap.pending_join = false;
        snap.pending_join_started_s = 0;
        snap.kicked_out = false;
        if (!snap.has_team_psk)
        {
            std::fill(snap.team_psk.begin(), snap.team_psk.end(), 0);
        }

        s_cached_snapshot = snap;
        cached_session_ = session;
        s_has_cached_snapshot = true;
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
        active_chat.publish(&snap, cached_session_);
#endif
        out = snap;
        reconcileTeamChat(out, team_ui_chat_log_store());
        return true;
    }

    void save(const TeamUiSnapshot& in) override
    {
        s_cached_snapshot = in;
        cached_session_ = sd_media_session();
        s_has_cached_snapshot = true;
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
        active_chat.publish(&in, cached_session_);
#endif
        (void)persistSnapshot(in, false);
    }

    bool trySave(const TeamUiSnapshot& in) override
    {
        if (!in.has_team_id || !in.in_team || !persistSnapshot(in, true)) return false;
        s_cached_snapshot = in;
        cached_session_ = sd_media_session();
        s_has_cached_snapshot = true;
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
        active_chat.publish(&in, cached_session_);
#endif
        return true;
    }

    bool persistSnapshot(const TeamUiSnapshot& in, bool require_commit)
    {
        if (!sd_card_ready())
        {
            return false;
        }
        if (!in.has_team_id || !in.in_team)
        {
            clear_current_dir();
            return false;
        }

        uint32_t now = now_secs();
        bool force_write = in.team_id != last_snapshot_team_ ||
                           (in.in_team != last_snapshot_in_team_) ||
                           (in.self_is_leader != last_snapshot_self_is_leader_) ||
                           (in.security_round != last_snapshot_epoch_) ||
                           (in.has_team_psk != last_snapshot_has_psk_) ||
                           (in.team_chat_unread != last_snapshot_unread_) ||
                           (member_presence_fingerprint(in) != last_member_presence_fingerprint_);
        bool seq_trigger = (in.last_event_seq >= last_snapshot_seq_ + 10);
        bool time_trigger = (now - last_snapshot_ts_ >= 60);

        if (!require_commit && !force_write && !seq_trigger && !time_trigger)
        {
            return true;
        }

        std::string dir = team_dir_from_id(in.team_id);
        std::string dir_path = std::string(kBaseDir) + "/" + dir;
        std::string current;
        if (!read_current_dir(current) || current != dir)
        {
            if (require_commit && !current.empty() &&
                (current != legacy_team_dir(in.team_id) || !legacy_team_matches(current, in.team_id))) return false;
            if (!write_current_dir(dir) && require_commit) return false;
        }
        if (save_snapshot_to_path(dir_path, in))
        {
            if (in.has_team_psk && (!require_commit || !s_has_cached_snapshot ||
                                    s_cached_snapshot.team_id != in.team_id ||
                                    !s_cached_snapshot.has_team_psk || s_cached_snapshot.team_psk != in.team_psk ||
                                    s_cached_snapshot.security_round != in.security_round))
            {
                save_keys_to_path(dir_path, in);
            }
            last_snapshot_ts_ = now;
            last_snapshot_team_ = in.team_id;
            last_snapshot_seq_ = in.last_event_seq;
            last_snapshot_in_team_ = in.in_team;
            last_snapshot_self_is_leader_ = in.self_is_leader;
            last_snapshot_epoch_ = in.security_round;
            last_snapshot_has_psk_ = in.has_team_psk;
            last_snapshot_unread_ = in.team_chat_unread;
            last_member_presence_fingerprint_ = member_presence_fingerprint(in);
            return true;
        }
        return false;
    }

    void clear() override
    {
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
        active_chat.publish(nullptr, 0);
#endif
        s_has_cached_snapshot = false;
        clear_current_dir();
    }

  private:
    TeamId last_snapshot_team_{};
    uint32_t cached_session_ = 0;
    uint32_t last_snapshot_ts_ = 0;
    uint32_t last_snapshot_seq_ = 0;
    bool last_snapshot_in_team_ = false;
    bool last_snapshot_self_is_leader_ = false;
    uint32_t last_snapshot_epoch_ = 0;
    bool last_snapshot_has_psk_ = false;
    uint32_t last_snapshot_unread_ = 0;
    uint32_t last_member_presence_fingerprint_ = 0;
};

TeamUiSnapshotStorePersisted s_persisted_snapshot_store;
} // namespace

bool TeamUiSnapshotMemoryStore::load(TeamUiSnapshot& out)
{
    if (!has_snapshot_)
    {
        return false;
    }
    out = snapshot_;
    reconcileTeamChat(out, team_ui_chat_log_store());
    return true;
}

void TeamUiSnapshotMemoryStore::save(const TeamUiSnapshot& in)
{
    snapshot_ = in;
    has_snapshot_ = true;
}

void TeamUiSnapshotMemoryStore::clear()
{
    has_snapshot_ = false;
}

namespace
{
TeamUiSnapshotMemoryStore s_snapshot_memory_store;
ITeamUiSnapshotStore* s_snapshot_store = &s_persisted_snapshot_store;

class TeamUiSdChatLogStore final : public ITeamUiChatLogStore
{
  public:
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
    bool supportsHistoryChunks() const override
    {
        return s_snapshot_store == &s_persisted_snapshot_store;
    }
    TeamHistoryStatus readHistoryChunk(const TeamId& id, uint32_t round, uint32_t offset,
                                       uint32_t& total, uint32_t& media, uint8_t* buffer,
                                       size_t capacity, size_t& count) const override;
#endif
    TeamChatWrite recordIncoming(const TeamId& id, uint32_t peer, uint32_t ts, team::proto::TeamChatType type,
                                 const std::vector<uint8_t>& payload, const TeamChatSource& source, uint32_t accounted) override
    {
        TeamChatWrite write{true, true, accounted};
        if (!appendRecord(id, peer, true, ts, type, payload, source, &write)) return {};
        return write;
    }

    uint32_t latestReceived(const TeamId& id) override
    {
        const auto session = sd_media_session();
        if (id == team_ && session == session_ && complete_) return received_;
        if (!sd_card_ready()) return 0;
        const auto dir = team_dir_from_id(id);
        const auto path = std::string(kBaseDir) + "/" + dir + "/" + kChatlogName;
        if (!sd_exists(path.c_str()))
        {
            (void)observe(id, session, 0, dir.size() < kFullTeamDirectoryLength);
            return 0;
        }
        uint32_t unused = 0;
        return scan(id, 0, 0, nullptr, 0, unused) ? received_ : 0;
    }

    bool appendText(const TeamId& team_id,
                    uint32_t peer_id,
                    bool incoming,
                    uint32_t ts,
                    const std::string& text) override
    {
        std::vector<uint8_t> payload;
        payload.assign(text.begin(), text.end());
        return appendStructured(team_id,
                                peer_id,
                                incoming,
                                ts,
                                team::proto::TeamChatType::Text,
                                payload);
    }

    bool appendStructured(const TeamId& team_id,
                          uint32_t peer_id,
                          bool incoming,
                          uint32_t ts,
                          team::proto::TeamChatType type,
                          const std::vector<uint8_t>& payload) override;

    bool loadRecent(const TeamId& team_id,
                    std::size_t max_count,
                    std::vector<TeamChatLogEntry>& out) override;
    bool loadPage(const TeamId& id, std::size_t offset, std::size_t limit,
                  std::vector<TeamChatLogEntry>& out, std::size_t& total) override;
    bool countIncomingAfter(const TeamId& team_id, uint64_t through, uint32_t& remaining) override;

  private:
    // UI-owned read tokens never outlive this provider. Keep the existing
    // v1/v2 bytes and qualify each offset by the observed log incarnation.
    bool observe(const TeamId& id, uint32_t session, uint32_t bytes, bool abbreviated)
    {
        if (bytes == size_ && id == team_ && session == session_ && abbreviated_ == abbreviated) return true;
        if (generation_ == UINT32_MAX) return false;
        ++generation_;
        team_ = id;
        session_ = session;
        size_ = bytes;
        abbreviated_ = abbreviated;
        complete_ = bytes == 0;
        received_ = 0;
        recent_count_ = 0;
        return true;
    }
    bool appendRecord(const TeamId&, uint32_t peer, bool incoming, uint32_t ts, team::proto::TeamChatType type,
                      const std::vector<uint8_t>& payload, const TeamChatSource& source, TeamChatWrite* receipt);
    void remember(uint32_t offset)
    {
        if (recent_count_ < kTeamChatReplayWindow) ++recent_count_;
        for (unsigned i = recent_count_ - 1; i > 0; --i) recent_[i] = recent_[i - 1];
        recent_[0] = offset;
    }
    bool replay(const std::string& path, const uint8_t* header, const std::vector<uint8_t>& payload, bool& duplicate);
    bool scan(const TeamId& id, std::size_t skip, std::size_t limit, std::vector<TeamChatLogEntry>* out,
              uint64_t through, uint32_t& count);
    TeamId team_{};
    uint32_t generation_ = 0;
    uint32_t session_ = 0;
    uint32_t size_ = UINT32_MAX;
    uint32_t received_ = 0;
    uint32_t recent_[kTeamChatReplayWindow]{};
    uint8_t recent_count_ = 0;
    bool abbreviated_ = false;
    bool complete_ = false;
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
    struct HistoryCursor
    {
        uint32_t token = 0, session = 0, membership = 0, revision = 0;
        uint32_t length = 0, offset = 0, next = 0, next_header = 0, serial = 0;
        bool legacy = false;
    };
    mutable HistoryCursor history_{};
    mutable std::atomic_flag history_busy_ = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> history_revision_{0};
#endif
};

TeamUiSdChatLogStore s_chat_log_store;

#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
using ::platform::esp::arduino_common::storage::sd_external_block_owner_active;
using ::platform::esp::arduino_common::storage::sd_read_file;
using ::platform::esp::arduino_common::storage::SdFileReadStatus;

TeamHistoryStatus historyIoFailure(const SdRuntimeFile& file, uint32_t session)
{
    if (session != sd_media_session()) return TeamHistoryStatus::Conflict;
    return file.read_busy() || sd_external_block_owner_active() ? TeamHistoryStatus::Busy
                                                                : TeamHistoryStatus::StorageUnavailable;
}

TeamHistoryStatus historyPath(const TeamId& id, uint32_t round, uint32_t session,
                              std::string& path, bool& legacy)
{
    // Do not use the normal restore path on the management worker. It may
    // open key material, replay membership events or rebuild the UI index.
    uint8_t header[44]; // Fixed TMS1 prefix, independent of member count.
    SdRuntimeFile file;
    if (!file.open(kCurrentPath, "r", session)) return historyIoFailure(file, session);
    const auto length = file.size();
    if (file.read_busy()) return TeamHistoryStatus::Busy;
    if (!length || length > kFullTeamDirectoryLength + 2) return TeamHistoryStatus::StaleIdentity;
    if (file.read(header, length) != static_cast<int>(length)) return historyIoFailure(file, session);
    file.close();
    auto end = static_cast<size_t>(length);
    while (end && (header[end - 1] == '\n' || header[end - 1] == '\r')) --end;
    const auto full = "T_" + base32_from_u64(team_id_to_u64(id));
    const std::string selected(reinterpret_cast<const char*>(header), end);
    legacy = selected != full;
    if (legacy && selected != legacy_team_dir(id)) return TeamHistoryStatus::StaleIdentity;
    const auto base = std::string(kBaseDir) + "/";
    const auto verify = [&](const std::string& folder, bool check_round)
    {
        const auto snapshot = base + folder + "/" + kSnapshotName;
        if (!file.open(snapshot.c_str(), "r", session))
        {
            if (file.read_busy() || sd_exists(snapshot.c_str()) ||
                !file.open((snapshot + ".bak").c_str(), "r", session)) return historyIoFailure(file, session);
        }
        const auto bytes = file.size();
        if (file.read_busy()) return TeamHistoryStatus::Busy;
        if (bytes < sizeof(header) || bytes > 65536) return TeamHistoryStatus::StorageUnavailable;
        if (file.read(header, sizeof(header)) != static_cast<int>(sizeof(header))) return historyIoFailure(file, session);
        file.close();
        using namespace ::ui::team_persistence;
        if (std::memcmp(header, "TMS1", 4) ||
            (header[4] != kTeamUiSnapshotVersionV1 && header[4] != kTeamUiSnapshotVersionV2) ||
            !(header[5] & 1U) || std::memcmp(header + 12, id.data(), id.size())) return TeamHistoryStatus::StaleIdentity;
        if (check_round)
            for (unsigned i = 0; i < 4; ++i)
                if (header[20 + i] != static_cast<uint8_t>(round >> (8 * i))) return TeamHistoryStatus::StaleIdentity;
        const auto members = static_cast<uint32_t>(header[40]) | (static_cast<uint32_t>(header[41]) << 8);
        if (sizeof(header) + members * (header[4] == kTeamUiSnapshotVersionV1 ? 8U : 12U) > bytes)
            return TeamHistoryStatus::StorageUnavailable;
        return TeamHistoryStatus::Ok;
    };
    if (legacy && sd_exists((base + full).c_str()))
    {
        // A short pointer can also belong to a different Team with the
        // same low 50 bits. Match its full owner before preferring the
        // canonical directory, exactly as in the regular restore path.
        const auto proof = verify(selected, false);
        if (proof != TeamHistoryStatus::Ok) return proof;
        legacy = false;
    }
    const auto& folder = legacy ? selected : full;
    path = base + folder + "/" + kChatlogName;
    return verify(folder, true);
}

TeamHistoryStatus TeamUiSdChatLogStore::readHistoryChunk(const TeamId& id, uint32_t round, uint32_t offset,
                                                         uint32_t& total, uint32_t& media, uint8_t* buffer,
                                                         size_t capacity, size_t& count) const
{
    using Result = TeamHistoryStatus;
    count = 0;
    if (!supportsHistoryChunks()) return Result::Unsupported;
    if (!buffer || !capacity || (!offset && (total || media)) || offset > total) return Result::InvalidField;
    if (total > kChatlogMaxBytes) return Result::LimitExceeded;
    if (sd_external_block_owner_active()) return Result::Busy;
    if (!sd_card_ready()) return Result::StorageUnavailable;
    if (history_busy_.test_and_set()) return Result::Busy;
    struct Release
    {
        std::atomic_flag& flag;
        ~Release() { flag.clear(); }
    } release{history_busy_};

    HistoryCursor page{};
    page.membership = active_chat.revision();
    page.revision = history_revision_.load();
    page.session = sd_media_session();
    if ((page.membership | page.revision) & 1U) return Result::Busy;
    TeamChatAccess access;
    if (!active_chat.read(access)) return Result::Unauthorized;
    if (access.team_id != id || access.security_round != round) return Result::StaleIdentity;
    if (offset)
    {
        if (!media || media != history_.token || page.session != history_.session ||
            page.membership != history_.membership || page.revision != history_.revision ||
            total != history_.length || offset >= total ||
            (offset != history_.next && offset != history_.offset)) return Result::Conflict;
        page = history_;
    }
    else
    {
        page.token = history_.token + 1U;
        if (!page.token) ++page.token;
    }

    std::string path;
    bool legacy = false;
    const auto owner = historyPath(id, round, page.session, path, legacy);
    if (owner != Result::Ok) return owner;
    if (offset && page.legacy != legacy) return Result::Conflict;
    page.legacy = legacy;
    SdRuntimeFile file;
    if (!file.open(path.c_str(), "r", page.session))
    {
        if (file.read_busy() || sd_media_session() != page.session) return historyIoFailure(file, page.session);
        if (offset) return Result::Conflict;
        // A missing log is empty. A failed or contended open is not.
        uint8_t probe{};
        const auto status = sd_read_file(path.c_str(), &probe, 1).status;
        if (status == SdFileReadStatus::Busy) return Result::Busy;
        if (status != SdFileReadStatus::Missing) return Result::StorageUnavailable;
    }
    const auto length = file.is_open() ? file.size() : 0U;
    if (file.read_busy()) return Result::Busy;
    if (length > kChatlogMaxBytes) return Result::LimitExceeded;
    if (offset && length != page.length) return Result::Conflict;
    page.length = static_cast<uint32_t>(length);
    const auto n = std::min<size_t>(std::min<size_t>(capacity, 300), page.length - offset);
    if (offset && offset == page.offset && offset + n != page.next) return Result::Conflict;
    if (n && (!file.seek(offset) || file.read(buffer, n) != static_cast<int>(n)))
        return historyIoFailure(file, page.session);
    page.offset = offset;
    page.next = offset + n;

    // Carry the next boundary across pages. Even a one-byte page may
    // split a header or payload. At most one short lookahead is needed.
    while (page.next_header < page.next)
    {
        const auto at = page.next_header;
        if (at < offset) return Result::Conflict;
        const auto remaining = page.length - at;
        const auto need = std::min<size_t>(remaining, kReceiptHeaderBytes);
        const uint8_t* header = buffer + (at - offset);
        uint8_t extra[kReceiptHeaderBytes];
        if (need > page.next - at)
        {
            if (!file.seek(at) || file.read(extra, need) != static_cast<int>(need))
                return historyIoFailure(file, page.session);
            header = extra;
        }
        size_t bytes = 0, payload = 0;
        if (!chatRecordBoundary(header, need, remaining, bytes, payload)) return Result::Conflict;
        if (header[2] == kChatlogVersionV3)
        {
            const auto serial = chatReceiptSerial(header);
            if (serial <= page.serial) return Result::Conflict;
            page.serial = serial;
        }
        page.next_header += static_cast<uint32_t>(bytes + payload);
    }
    if (sd_external_block_owner_active()) return Result::Busy;
    const auto final_length = file.is_open() ? file.size() : 0U;
    if (file.read_busy()) return Result::Busy;
    if (sd_media_session() != page.session || history_revision_.load() != page.revision ||
        final_length != length) return Result::Conflict;
    if (active_chat.revision() != page.membership || !supportsHistoryChunks()) return Result::StaleIdentity;
    history_ = page;
    media = page.token;
    total = page.length;
    count = n;
    return Result::Ok;
}
#endif
} // namespace

ITeamUiSnapshotStore& team_ui_snapshot_store()
{
    return *s_snapshot_store;
}

void team_ui_set_snapshot_store(ITeamUiSnapshotStore* store)
{
    if (store)
    {
        s_snapshot_store = store;
    }
    else
    {
        s_snapshot_store = &s_snapshot_memory_store;
    }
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
    return s_chat_log_store;
}

bool team_ui_append_key_event(const TeamId& team_id,
                              TeamKeyEventType type,
                              uint32_t event_seq,
                              uint32_t ts,
                              const uint8_t* payload,
                              size_t len)
{
    return append_event(team_id, type, event_seq, ts, payload, len);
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
    // A track replay or a chat marker must not advance the member-report
    // throttle and suppress the next genuine observation.
    if (kind == PositionKind::Member && !should_write_pos(team_id, member_id, lat_e7, lon_e7, ts))
    {
        return false;
    }

    std::string dir_path;
    if (!ensure_team_dir_for_id(team_id, dir_path))
    {
        return false;
    }

    std::string path = dir_path + "/" + kPosringName;
    SdRuntimeFile rw;
    if (!rw.open(path.c_str(), "r+"))
    {
        // A failed open may mean contention, not absence. Exclusive creation
        // cannot truncate an existing history file in either case.
        if (rw.read_busy() || !rw.open(path.c_str(), "wx+") || !init_posring(rw)) return false;
    }

    uint32_t write_offset = 0;
    if (!read_posring_header(rw, write_offset))
    {
        // Do not rewrite an existing file after a short/busy read or when its
        // header belongs to an unsupported format. Team credentials are separate.
        return false;
    }

    const uint64_t file_size = rw.size();
    if (rw.read_busy() || file_size < kPosHeaderSize ||
        file_size > kPosHeaderSize + kPosRingCapacity) return false;
    const uint32_t data_offset = kPosHeaderSize + write_offset;
    if (data_offset > file_size || !rw.seek(data_offset)) return false;
    uint8_t record[kPosRecSize] = {0x53, 0x50, kPosringVersion, static_cast<uint8_t>(kind)};
    for (unsigned i = 0; i < 4; ++i)
    {
        record[4 + i] = static_cast<uint8_t>(ts >> (8 * i));
        record[8 + i] = static_cast<uint8_t>(member_id >> (8 * i));
        record[12 + i] = static_cast<uint8_t>(static_cast<uint32_t>(lat_e7) >> (8 * i));
        record[16 + i] = static_cast<uint8_t>(static_cast<uint32_t>(lon_e7) >> (8 * i));
    }
    record[20] = static_cast<uint8_t>(alt_m);
    record[21] = static_cast<uint8_t>(static_cast<uint16_t>(alt_m) >> 8);
    record[22] = static_cast<uint8_t>(speed_dmps);
    record[23] = static_cast<uint8_t>(speed_dmps >> 8);
    if (rw.write(record, sizeof(record)) != sizeof(record)) return false;

    write_offset += kPosRecSize;
    if (write_offset >= kPosRingCapacity)
    {
        write_offset = 0;
    }
    const bool committed = write_posring_header(rw, write_offset);
    rw.close();
    return committed;
}

bool team_ui_posring_load_latest(const TeamId& team_id,
                                 std::vector<TeamPosSample>& out,
                                 PositionKind kind)
{
    out.clear();
    if (!sd_card_ready())
    {
        return false;
    }
    std::string dir = team_dir_from_id(team_id);
    std::string dir_path = std::string(kBaseDir) + "/" + dir;
    std::string path = dir_path + "/" + kPosringName;
    if (!sd_exists(path.c_str()))
    {
        return false;
    }
    SdRuntimeFile f;
    if (!f.open(path.c_str(), "r"))
    {
        return false;
    }
    uint32_t write_offset = 0;
    if (!read_posring_header(f, write_offset))
    {
        f.close();
        return false;
    }
    const uint64_t file_size = f.size();
    if (f.read_busy() || file_size < kPosHeaderSize + kPosRecSize ||
        file_size > kPosHeaderSize + kPosRingCapacity)
    {
        f.close();
        return false;
    }
    const auto data_size = static_cast<size_t>(file_size - kPosHeaderSize);
    if (!f.seek(kPosHeaderSize)) return false;
    // Keep one complete V2 slot in scratch storage, not the 14 KiB history.
    uint8_t record[kPosRecSize];
    for (size_t base = 0; base + kPosRecSize <= data_size; base += kPosRecSize)
    {
        if (f.read(record, sizeof(record)) != static_cast<int>(sizeof(record)))
        {
            out.clear();
            return false;
        }
        const auto u32 = [&](size_t offset)
        {
            return static_cast<uint32_t>(record[offset]) |
                   (static_cast<uint32_t>(record[offset + 1]) << 8) |
                   (static_cast<uint32_t>(record[offset + 2]) << 16) |
                   (static_cast<uint32_t>(record[offset + 3]) << 24);
        };
        if (record[0] != 0x53 || record[1] != 0x50 || record[2] != kPosringVersion ||
            record[3] != static_cast<uint8_t>(kind) || u32(4) == 0)
        {
            continue;
        }
        TeamPosSample sample;
        sample.member_id = u32(8);
        sample.lat_e7 = static_cast<int32_t>(u32(12));
        sample.lon_e7 = static_cast<int32_t>(u32(16));
        sample.alt_m = static_cast<int16_t>(record[20] | (static_cast<uint16_t>(record[21]) << 8));
        sample.speed_dmps = record[22] | (static_cast<uint16_t>(record[23]) << 8);
        sample.ts = u32(4);

        auto it = std::find_if(out.begin(), out.end(),
                               [&](const TeamPosSample& s)
                               { return s.member_id == sample.member_id; });
        if (it == out.end())
        {
            out.push_back(sample);
        }
        else if (sample.ts > it->ts)
        {
            *it = sample;
        }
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

bool TeamUiSdChatLogStore::appendStructured(const TeamId& team_id,
                                            uint32_t peer_id,
                                            bool incoming,
                                            uint32_t ts,
                                            team::proto::TeamChatType type,
                                            const std::vector<uint8_t>& payload)
{
    return appendRecord(team_id, peer_id, incoming, ts, type, payload, {}, nullptr);
}

bool TeamUiSdChatLogStore::replay(const std::string& path, const uint8_t* header,
                                  const std::vector<uint8_t>& payload, bool& duplicate)
{
    duplicate = false;
    if (!recent_count_) return true;
    SdRuntimeFile input;
    if (!input.open(path.c_str(), "r")) return false;
    uint8_t bytes[kReceiptHeaderBytes];
    for (unsigned i = 0; i < recent_count_; ++i)
    {
        if (!input.seek(recent_[i]) || input.read(bytes, sizeof(bytes)) != static_cast<int>(sizeof(bytes))) return false;
        // Compare sender, kind, payload length, clock presence, round and
        // nonzero wire ID. Compare the timestamp only if sent by the peer.
        if (std::memcmp(bytes, header, 4) || std::memcmp(bytes + 8, header + 8, 5) ||
            std::memcmp(bytes + 16, header + 16, 2) || std::memcmp(bytes + 19, header + 19, 9) ||
            (header[19] && std::memcmp(bytes + 4, header + 4, 4))) continue;
        std::size_t off = 0;
        while (off < payload.size())
        {
            const auto n = std::min(sizeof(bytes), payload.size() - off);
            if (input.read(bytes, n) != static_cast<int>(n)) return false;
            if (std::memcmp(bytes, payload.data() + off, n)) break;
            off += n;
        }
        if (off == payload.size())
        {
            duplicate = true;
            break;
        }
    }
    return true;
}

bool TeamUiSdChatLogStore::appendRecord(const TeamId& team_id, uint32_t peer_id, bool incoming,
                                        uint32_t ts, team::proto::TeamChatType type, const std::vector<uint8_t>& payload,
                                        const TeamChatSource& source, TeamChatWrite* receipt)
{
    const auto session = sd_media_session();
    std::string dir_path;
    if (payload.size() > UINT16_MAX || !ensure_team_dir_for_id_internal(team_id, dir_path, false)) return false;
    const auto path = dir_path + "/" + kChatlogName;
    uint32_t bytes = 0;
    if (sd_exists(path.c_str()))
    {
        SdRuntimeFile file;
        if (!file.open(path.c_str(), "r")) return false;
        const auto size = file.size();
        if (file.read_busy() || size > kChatlogMaxBytes) return false;
        bytes = static_cast<uint32_t>(size);
    }

    const bool abbreviated = dir_path.size() < std::strlen(kBaseDir) + 1 + kFullTeamDirectoryLength;
    if (!observe(team_id, session, bytes, abbreviated)) return false;
    uint32_t ignored = 0;
    if (!complete_ && !scan(team_id, 0, 0, nullptr, 0, ignored)) return false;

    // V3 uses the V2 reserved bytes for the inbound ordinal and the
    // sender-time flag, then adds the round and wire ID before the payload.
    const bool rotate = bytes + (receipt ? kReceiptHeaderBytes : 20) + payload.size() > kChatlogMaxBytes;
    const bool checkpoint = receipt || (rotate && received_);
    const std::size_t header_size = checkpoint ? kReceiptHeaderBytes : 20;
    uint8_t header[kReceiptHeaderBytes] = {'C', 'H', checkpoint ? kChatlogVersionV3 : kChatlogVersionV2, static_cast<uint8_t>(incoming)};
    for (unsigned i = 0; i < 4; ++i)
    {
        header[4 + i] = static_cast<uint8_t>(ts >> (8 * i));
        header[8 + i] = static_cast<uint8_t>(peer_id >> (8 * i));
        header[20 + i] = static_cast<uint8_t>(source.round >> (8 * i));
        header[24 + i] = static_cast<uint8_t>(source.wire_id >> (8 * i));
    }
    header[12] = static_cast<uint8_t>(type);
    header[16] = static_cast<uint8_t>(payload.size());
    header[17] = static_cast<uint8_t>(payload.size() >> 8);
    header[19] = source.sender_time ? 1 : 0;
    uint32_t serial = received_;
    if (receipt)
    {
        serial = std::max(receipt->received, received_);
        bool duplicate = false;
        if (source.wire_id && !replay(path, header, payload, duplicate)) return false;
        if (duplicate)
        {
            *receipt = {true, false, serial};
            return true;
        }
        if (serial == UINT32_MAX) return false;
        receipt->received = ++serial;
    }
    if (checkpoint)
    {
        header[13] = static_cast<uint8_t>(serial);
        header[14] = static_cast<uint8_t>(serial >> 8);
        header[15] = static_cast<uint8_t>(serial >> 16);
        header[18] = static_cast<uint8_t>(serial >> 24);
    }
#if defined(TRAILMATE_TEAM_HISTORY_EXPORT)
    HistoryChange change(history_revision_);
#endif
    if (rotate)
    {
        const auto old = dir_path + "/" + kChatlogOldName;
        if ((sd_exists(old.c_str()) && !sd_remove(old.c_str())) ||
            !sd_rename(path.c_str(), old.c_str())) return false;
        bytes = 0;
        if (!observe(team_id, session, 0, abbreviated)) return false;
    }
    SdRuntimeFile out;
    if (session != sd_media_session() || !out.open(path.c_str(), "a")) return false;
    const bool ok = out.write(header, header_size) == header_size &&
                    (payload.empty() || out.write(payload.data(), payload.size()) == payload.size()) &&
                    out.flush();
    out.close();
    if (!ok || session != sd_media_session())
    {
        size_ = UINT32_MAX;
        complete_ = false;
        return false;
    }
    if (receipt) remember(bytes);
    received_ = serial;
    size_ += static_cast<uint32_t>(header_size + payload.size());
    return true;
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

bool TeamUiSdChatLogStore::loadRecent(const TeamId& team_id,
                                      std::size_t max_count,
                                      std::vector<TeamChatLogEntry>& out)
{
    std::size_t total;
    return loadPage(team_id, 0, max_count, out, total);
}

bool TeamUiSdChatLogStore::loadPage(const TeamId& id, std::size_t offset, std::size_t limit,
                                    std::vector<TeamChatLogEntry>& out, std::size_t& total)
{
    out.clear();
    if (!limit)
    {
        total = 0;
        return false;
    }
    uint32_t count = 0;
    const bool ok = scan(id, offset, limit, &out, 0, count);
    total = count;
    if (ok) return !out.empty();
    out.clear();
    return false;
}

bool TeamUiSdChatLogStore::countIncomingAfter(const TeamId& id, uint64_t through, uint32_t& remaining)
{
    if (!through || (through >> 32) != generation_ || team_ != id) return false;
    return scan(id, 0, 0, nullptr, through, remaining);
}

bool TeamUiSdChatLogStore::scan(const TeamId& id, std::size_t skip, std::size_t limit,
                                std::vector<TeamChatLogEntry>* out, uint64_t through, uint32_t& count)
{
    const auto session = sd_media_session();
    const auto dir = team_dir_from_id(id);
    const auto path = std::string(kBaseDir) + "/" + dir + "/" + kChatlogName;
    SdRuntimeFile file;
    if (!sd_card_ready() || !file.open(path.c_str(), "r"))
    {
        size_ = UINT32_MAX;
        return false;
    }
    const auto size = file.size();
    if (!size || size > kChatlogMaxBytes || !observe(id, session, static_cast<uint32_t>(size), dir.size() < kFullTeamDirectoryLength) ||
        (through && (through >> 32) != generation_)) return false;

    // Scan bounded windows, keeping offsets only for the requested tail.
    // A read receipt never materializes the log or any payload.
    std::vector<uint8_t> block(std::min<std::size_t>(size_, 512));
    std::size_t start = 0, end = 0;
    auto headerAt = [&](std::size_t offset, std::size_t& bytes, std::size_t& payload) -> const uint8_t*
    {
        if (offset > size_ || size_ - offset < 16) return nullptr;
        if (offset < start || offset + kReceiptHeaderBytes > end)
        {
            const auto n = std::min<std::size_t>(block.size(), size_ - offset);
            if (!file.seek(offset) || file.read(block.data(), n) != static_cast<int>(n)) return nullptr;
            start = offset;
            end = offset + n;
        }
        const auto* h = block.data() + (offset - start);
        return chatRecordBoundary(h, end - offset, size_ - offset, bytes, payload) ? h : nullptr;
    };
    auto localId = [this](std::size_t offset)
    { return (static_cast<uint64_t>(generation_) << 32) | (offset + 1); };

    // Rebuild only the bounded replay window during a cold header pass.
    const bool rebuild = !complete_;
    if (rebuild)
    {
        recent_count_ = 0;
        received_ = 0;
    }
    auto index = [&](const uint8_t* h, std::size_t offset)
    {
        if (h[2] == kChatlogVersionV3)
        {
            const auto serial = chatReceiptSerial(h);
            if (!serial || serial <= received_) return false;
            received_ = serial;
            if (h[3] & 1) remember(static_cast<uint32_t>(offset));
        }
        return true;
    };

    // Older pages need the row count before selecting offsets. Do an
    // extra header pass instead of buffering every skipped row.
    uint32_t total = 0;
    if (skip)
    {
        for (std::size_t offset = 0; offset < size_;)
        {
            std::size_t bytes, length;
            const auto* h = headerAt(offset, bytes, length);
            if (!h || (rebuild && !index(h, offset))) return false;
            ++total;
            offset += bytes + length;
        }
        count = total;
        if (skip >= total) return false;
    }
    std::vector<uint32_t> tail;
    std::size_t cursor = 0;
    std::size_t seen = 0;
    bool found = false;
    bool complete = true;
    uint32_t newer = 0;
    for (std::size_t offset = 0; offset < size_;)
    {
        std::size_t bytes, length;
        const auto* h = headerAt(offset, bytes, length);
        if (!h)
        {
            complete_ = false;
            if (!out || !seen || skip) return false;
            // The complete prefix remains readable after a torn final write.
            // A receipt still needs a successful scan of the entire suffix.
            complete = false;
            break;
        }
        if (rebuild && !skip && !index(h, offset)) return false;
        if (out)
        {
            if (skip && seen >= total - skip) break;
            ++seen;
            if (tail.size() < limit) tail.push_back(static_cast<uint32_t>(offset));
            else
            {
                tail[cursor] = static_cast<uint32_t>(offset);
                cursor = (cursor + 1) % limit;
            }
        }
        else if (h[3] & 1)
        {
            if (found) ++newer;
            else if (localId(offset) == through) found = true;
        }
        offset += bytes + length;
    }
    if (session != sd_media_session()) return false;
    complete_ = complete;
    if (!out && !through) return true;
    if (through)
    {
        if (!found) return false;
        count = newer;
        return true;
    }

    count = skip ? total : static_cast<uint32_t>(seen);
    for (std::size_t i = 0; i < tail.size(); ++i)
    {
        const auto offset = tail[(cursor + i) % tail.size()];
        std::size_t bytes, length;
        const auto* h = headerAt(offset, bytes, length);
        if (!h) return false;
        TeamChatLogEntry entry;
        entry.local_id = localId(offset);
        entry.incoming = (h[3] & 1) != 0;
        for (unsigned j = 0; j < 4; ++j)
        {
            entry.ts |= static_cast<uint32_t>(h[4 + j]) << (8 * j);
            entry.peer_id |= static_cast<uint32_t>(h[8 + j]) << (8 * j);
        }
        if (h[2] != kChatlogVersionV1) entry.type = static_cast<team::proto::TeamChatType>(h[12]);
        if (length)
        {
            entry.payload.resize(length);
            if (!file.seek(offset + bytes) || file.read(entry.payload.data(), length) != static_cast<int>(length))
                return false;
        }
        out->push_back(std::move(entry));
    }
    return session == sd_media_session();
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
    if (!sd_card_ready())
    {
        return false;
    }
    if (key_id == 0)
    {
        return false;
    }
    std::string dir_path;
    if (!ensure_team_dir_for_id(team_id, dir_path))
    {
        return false;
    }
    TeamUiSnapshot snap;
    snap.team_id = team_id;
    snap.has_team_id = true;
    snap.security_round = key_id;
    snap.team_psk = psk;
    snap.has_team_psk = true;
    return save_keys_to_path(dir_path, snap);
}

bool team_ui_get_member_track_path(const TeamId& team_id,
                                   uint32_t member_id,
                                   std::string& out_path)
{
    if (!sd_card_ready())
    {
        return false;
    }
    std::string dir_path;
    if (!ensure_team_dir_for_id_internal(team_id, dir_path, false))
    {
        return false;
    }
    std::string tracks_dir = dir_path + "/" + kTracksDirName;
    if (!ensure_dir(tracks_dir.c_str()))
    {
        return false;
    }
    char name[24] = {0};
    snprintf(name, sizeof(name), "%08lX.gpx", static_cast<unsigned long>(member_id));
    out_path = tracks_dir + "/" + name;
    return true;
}

bool team_ui_append_member_track(const TeamId& team_id,
                                 uint32_t member_id,
                                 const team::proto::TeamTrackMessage& track)
{
    if (!sd_card_ready())
    {
        return false;
    }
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

    std::string dir_path;
    if (!ensure_team_dir_for_id_internal(team_id, dir_path, true))
    {
        return false;
    }
    std::string tracks_dir = dir_path + "/" + kTracksDirName;
    if (!ensure_dir(tracks_dir.c_str()))
    {
        return false;
    }
    char name[24] = {0};
    snprintf(name, sizeof(name), "%08lX.gpx", static_cast<unsigned long>(member_id));
    std::string path = tracks_dir + "/" + name;

    SdRuntimeFile f;
    if (!f.open(path.c_str(), "a+"))
    {
        return false;
    }
    if (f.size() == 0)
    {
        f.print(kGpxHeader);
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
        const std::string time_str = ts >= kMinValidEpoch ? iso_time(static_cast<time_t>(ts)) : "";
        ::platform::esp::arduino_common::gps::SdGpxOutput output(f);
        if (!::gps::gpx::writeTrackPoint(output, lat, lon, time_str, 0, 7)) return false;
    }
    f.flush();
    f.close();
    return true;
}

} // namespace ui
} // namespace team
