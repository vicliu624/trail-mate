#include "platform/linux/team_chat_log_store.h"
#include <algorithm>
#include <cstring>
#include <sqlite3.h>
#include <utility>

namespace platform::linux_runtime
{
namespace
{
bool exec(sqlite3* db, const char* sql) { return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }
struct Statement
{
    sqlite3_stmt* value = nullptr;
    ~Statement() { sqlite3_finalize(value); }
    bool prepare(sqlite3* db, const char* sql) { return sqlite3_prepare_v2(db, sql, -1, &value, nullptr) == SQLITE_OK; }
};
struct Transaction
{
    sqlite3* database;
    bool active;
    explicit Transaction(sqlite3* db) : database(db), active(exec(db, "BEGIN IMMEDIATE")) {}
    ~Transaction()
    {
        if (active && !sqlite3_get_autocommit(database)) (void)exec(database, "ROLLBACK");
    }
    bool commit()
    {
        if (!active || !exec(database, "COMMIT")) return false;
        active = false;
        return true;
    }
};
bool valid(const team::TeamId& id)
{
    return std::any_of(id.begin(), id.end(), [](uint8_t value)
                       { return value != 0; });
}
bool bindTeam(sqlite3_stmt* statement, const team::TeamId& id)
{
    return sqlite3_bind_blob(statement, 1, id.data(), static_cast<int>(id.size()), SQLITE_STATIC) == SQLITE_OK;
}
} // namespace

TeamChatLogStore::TeamChatLogStore(std::filesystem::path path) : TeamChatLogStore(std::move(path), Limits{}) {}
TeamChatLogStore::TeamChatLogStore(std::filesystem::path path, Limits limits) : path_(std::move(path)), limits_(limits) {}
TeamChatLogStore::~TeamChatLogStore()
{
    if (database_) sqlite3_close_v2(database_);
}
bool TeamChatLogStore::fail()
{
    ready_ = false;
    return false;
}
bool TeamChatLogStore::open()
{
    if (ready_) return true;
    if (database_) sqlite3_close_v2(database_);
    database_ = nullptr;
    if (path_.empty() || !path_.is_absolute() || !limits_.entries_per_team || limits_.entries_per_team > 4096 ||
        !limits_.teams || limits_.teams > 256 || !limits_.payload_bytes || limits_.payload_bytes > 65535 ||
        limits_.database_pages < 16 || limits_.database_pages > 16384) return false;
    std::error_code error;
    std::filesystem::create_directories(path_.parent_path(), error);
    if (error) return false;
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
#if defined(SQLITE_OPEN_NOFOLLOW)
    flags |= SQLITE_OPEN_NOFOLLOW;
#endif
    const auto filename = path_.string();
    if (sqlite3_open_v2(filename.c_str(), &database_, flags, nullptr) != SQLITE_OK) return false;
    std::filesystem::permissions(path_, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, error);
    if (error) return false;
    sqlite3_busy_timeout(database_, 50);
    sqlite3_limit(database_, SQLITE_LIMIT_LENGTH, static_cast<int>(limits_.payload_bytes + 4096));
    sqlite3_db_config(database_, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr);
    if (!exec(database_, "PRAGMA page_size=4096; PRAGMA journal_mode=DELETE; PRAGMA synchronous=EXTRA; PRAGMA cache_size=-64;")) return false;
    {
        Statement page_size;
        if (!page_size.prepare(database_, "PRAGMA page_size") || sqlite3_step(page_size.value) != SQLITE_ROW ||
            sqlite3_column_int(page_size.value, 0) != 4096) return false;
        Statement schema;
        if (!schema.prepare(database_, "SELECT count(*),sum(name='team_chat_meta') FROM sqlite_schema WHERE name NOT LIKE 'sqlite_%'") ||
            sqlite3_step(schema.value) != SQLITE_ROW ||
            (sqlite3_column_int(schema.value, 0) != 0 && sqlite3_column_int(schema.value, 1) != 1)) return false;
    }
    {
        Statement budget;
        const auto sql = "PRAGMA max_page_count=" + std::to_string(limits_.database_pages);
        if (!budget.prepare(database_, sql.c_str()) || sqlite3_step(budget.value) != SQLITE_ROW ||
            sqlite3_column_int64(budget.value, 0) != limits_.database_pages) return false;
    }
    {
        Statement check;
        if (!check.prepare(database_, "PRAGMA quick_check(1)") || sqlite3_step(check.value) != SQLITE_ROW ||
            !sqlite3_column_text(check.value, 0) ||
            std::strcmp(reinterpret_cast<const char*>(sqlite3_column_text(check.value, 0)), "ok")) return false;
    }
    Transaction transaction(database_);
    if (!transaction.active ||
        !exec(database_, "CREATE TABLE IF NOT EXISTS team_chat_meta(version INTEGER NOT NULL);"
                         "CREATE TABLE IF NOT EXISTS team_chat_entries("
                         "sequence INTEGER PRIMARY KEY AUTOINCREMENT,team BLOB NOT NULL CHECK(length(team)=8),"
                         "peer INTEGER NOT NULL,incoming INTEGER NOT NULL,ts INTEGER NOT NULL,"
                         "type INTEGER NOT NULL,payload BLOB NOT NULL);"
                         "CREATE INDEX IF NOT EXISTS team_chat_team_sequence ON team_chat_entries(team,sequence);"
                         "INSERT INTO team_chat_meta SELECT 1 WHERE NOT EXISTS(SELECT 1 FROM team_chat_meta);")) return false;
    {
        Statement version;
        if (!version.prepare(database_, "SELECT version FROM team_chat_meta") || sqlite3_step(version.value) != SQLITE_ROW ||
            sqlite3_column_type(version.value, 0) != SQLITE_INTEGER || sqlite3_column_int64(version.value, 0) != 1 ||
            sqlite3_step(version.value) != SQLITE_DONE) return false;
    }
    // Old writers name their columns explicitly. Keep the original table
    // and sequence, with zero receipt fields for all legacy display rows.
    if (sqlite3_table_column_metadata(database_, nullptr, "team_chat_entries", "rx_seq",
                                      nullptr, nullptr, nullptr, nullptr, nullptr) != SQLITE_OK &&
        !exec(database_, "ALTER TABLE team_chat_entries ADD COLUMN rx_seq INTEGER NOT NULL DEFAULT 0;"
                         "ALTER TABLE team_chat_entries ADD COLUMN rx_round INTEGER NOT NULL DEFAULT 0;"
                         "ALTER TABLE team_chat_entries ADD COLUMN rx_wire INTEGER NOT NULL DEFAULT 0;"
                         "ALTER TABLE team_chat_entries ADD COLUMN rx_has_ts INTEGER NOT NULL DEFAULT 0;")) return false;
    if (!transaction.commit()) return false;
    ready_ = true;
    return true;
}
bool TeamChatLogStore::appendText(const team::TeamId& id, uint32_t peer, bool incoming, uint32_t ts, const std::string& text)
{
    if (text.size() > limits_.payload_bytes) return false;
    return appendStructured(id, peer, incoming, ts, team::proto::TeamChatType::Text,
                            std::vector<uint8_t>(text.begin(), text.end()));
}
bool TeamChatLogStore::appendStructured(const team::TeamId& id, uint32_t peer, bool incoming, uint32_t ts,
                                        team::proto::TeamChatType type, const std::vector<uint8_t>& payload)
{
    return persist(id, peer, incoming, ts, type, payload, {}, nullptr);
}

uint32_t TeamChatLogStore::latestReceived(const team::TeamId& id)
{
    std::error_code ec;
    if (!valid(id) || (!ready_ && !std::filesystem::exists(path_, ec)) || !open()) return 0;
    Statement last;
    if (!last.prepare(database_, "SELECT rx_seq FROM team_chat_entries WHERE team=?1 AND rx_seq>0 ORDER BY sequence DESC LIMIT 1") ||
        !bindTeam(last.value, id) || sqlite3_step(last.value) != SQLITE_ROW) return 0;
    const auto value = sqlite3_column_int64(last.value, 0);
    return value > 0 && value <= UINT32_MAX ? static_cast<uint32_t>(value) : 0U;
}

team::TeamChatWrite TeamChatLogStore::recordIncoming(const team::TeamId& id, uint32_t peer, uint32_t ts,
                                                     team::proto::TeamChatType type, const std::vector<uint8_t>& payload,
                                                     const team::TeamChatSource& source, uint32_t accounted)
{
    team::TeamChatWrite result{true, true, accounted};
    if (!persist(id, peer, true, ts, type, payload, source, &result)) return {};
    return result;
}

bool TeamChatLogStore::persist(const team::TeamId& id, uint32_t peer, bool incoming, uint32_t ts,
                               team::proto::TeamChatType type, const std::vector<uint8_t>& payload,
                               const team::TeamChatSource& source, team::TeamChatWrite* receipt)
{
    if (!valid(id) || payload.empty() || payload.size() > limits_.payload_bytes || !open()) return false;
    Transaction transaction(database_);
    if (!transaction.active) return fail();
    if (receipt)
    {
        Statement recent;
        if (!recent.prepare(database_, "SELECT rx_seq,peer,ts,type,rx_round,rx_wire,rx_has_ts,payload FROM team_chat_entries "
                                       "WHERE team=?1 AND rx_seq>0 ORDER BY sequence DESC LIMIT ?2") ||
            !bindTeam(recent.value, id) ||
            sqlite3_bind_int(recent.value, 2, team::kTeamChatReplayWindow) != SQLITE_OK) return fail();
        int step;
        while ((step = sqlite3_step(recent.value)) == SQLITE_ROW)
        {
            const auto seq = sqlite3_column_int64(recent.value, 0);
            if (seq <= 0 || seq > UINT32_MAX) return fail();
            receipt->received = std::max(receipt->received, static_cast<uint32_t>(seq));
            if (!source.wire_id) break;
            if (sqlite3_column_int64(recent.value, 1) != peer ||
                sqlite3_column_int(recent.value, 3) != static_cast<int>(type) ||
                sqlite3_column_int64(recent.value, 4) != source.round ||
                sqlite3_column_int64(recent.value, 5) != source.wire_id ||
                sqlite3_column_int(recent.value, 6) != static_cast<int>(source.sender_time) ||
                (source.sender_time && sqlite3_column_int64(recent.value, 2) != ts) ||
                sqlite3_column_bytes(recent.value, 7) != static_cast<int>(payload.size())) continue;
            const void* bytes = sqlite3_column_blob(recent.value, 7);
            if (bytes && !std::memcmp(bytes, payload.data(), payload.size()))
            {
                receipt->inserted = false;
                return true;
            }
        }
        if ((step != SQLITE_DONE && step != SQLITE_ROW) || receipt->received == UINT32_MAX) return fail();
        ++receipt->received;
    }
    {
        Statement teams;
        if (!teams.prepare(database_, "SELECT count(DISTINCT team),EXISTS(SELECT 1 FROM team_chat_entries WHERE team=?1) FROM team_chat_entries") ||
            !bindTeam(teams.value, id) || sqlite3_step(teams.value) != SQLITE_ROW) return fail();
        if (!sqlite3_column_int(teams.value, 1) && sqlite3_column_int64(teams.value, 0) >= limits_.teams) return false;
    }
    {
        Statement insert;
        if (!insert.prepare(database_, "INSERT INTO team_chat_entries(team,peer,incoming,ts,type,payload,rx_seq,rx_round,rx_wire,rx_has_ts) "
                                       "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)") ||
            !bindTeam(insert.value, id) || sqlite3_bind_int64(insert.value, 2, peer) != SQLITE_OK ||
            sqlite3_bind_int(insert.value, 3, incoming ? 1 : 0) != SQLITE_OK || sqlite3_bind_int64(insert.value, 4, ts) != SQLITE_OK ||
            sqlite3_bind_int(insert.value, 5, static_cast<uint8_t>(type)) != SQLITE_OK ||
            sqlite3_bind_blob(insert.value, 6, payload.data(), static_cast<int>(payload.size()), SQLITE_STATIC) != SQLITE_OK ||
            sqlite3_bind_int64(insert.value, 7, receipt ? receipt->received : 0) != SQLITE_OK ||
            sqlite3_bind_int64(insert.value, 8, source.round) != SQLITE_OK ||
            sqlite3_bind_int64(insert.value, 9, source.wire_id) != SQLITE_OK ||
            sqlite3_bind_int(insert.value, 10, source.sender_time ? 1 : 0) != SQLITE_OK ||
            sqlite3_step(insert.value) != SQLITE_DONE) return fail();
    }
    {
        Statement trim;
        if (!trim.prepare(database_, "DELETE FROM team_chat_entries WHERE team=?1 AND sequence NOT IN("
                                     "SELECT sequence FROM team_chat_entries WHERE team=?1 ORDER BY sequence DESC LIMIT ?2)") ||
            !bindTeam(trim.value, id) || sqlite3_bind_int(trim.value, 2, static_cast<int>(limits_.entries_per_team)) != SQLITE_OK ||
            sqlite3_step(trim.value) != SQLITE_DONE) return fail();
    }
    return transaction.commit() ? true : fail();
}
bool TeamChatLogStore::loadRecent(const team::TeamId& id, size_t count, std::vector<team::ui::TeamChatLogEntry>& out)
{
    size_t total = 0;
    return loadPage(id, 0, count, out, total);
}

bool TeamChatLogStore::loadPage(const team::TeamId& id, size_t offset, size_t count,
                                std::vector<team::ui::TeamChatLogEntry>& out, size_t& total)
{
    out.clear();
    total = 0;
    if (!valid(id) || !count || offset > INT64_MAX || !open()) return false;
    Statement size;
    if (!size.prepare(database_, "SELECT COUNT(*) FROM team_chat_entries WHERE team=?1") ||
        !bindTeam(size.value, id) || sqlite3_step(size.value) != SQLITE_ROW) return fail();
    total = static_cast<size_t>(sqlite3_column_int64(size.value, 0));
    if (offset >= total) return false;
    Statement query;
    if (!query.prepare(database_, "SELECT peer,incoming,ts,type,payload,sequence FROM team_chat_entries WHERE team=?1 ORDER BY sequence DESC LIMIT ?2 OFFSET ?3") ||
        !bindTeam(query.value, id) ||
        sqlite3_bind_int(query.value, 2, static_cast<int>(std::min<size_t>(count, limits_.entries_per_team))) != SQLITE_OK ||
        sqlite3_bind_int64(query.value, 3, static_cast<sqlite3_int64>(offset)) != SQLITE_OK) return fail();
    int status = SQLITE_DONE;
    while ((status = sqlite3_step(query.value)) == SQLITE_ROW)
    {
        const auto peer = sqlite3_column_int64(query.value, 0), ts = sqlite3_column_int64(query.value, 2);
        const auto incoming = sqlite3_column_int64(query.value, 1), type = sqlite3_column_int64(query.value, 3);
        const auto bytes = sqlite3_column_bytes(query.value, 4);
        const auto sequence = sqlite3_column_int64(query.value, 5);
        const auto* payload = static_cast<const uint8_t*>(sqlite3_column_blob(query.value, 4));
        if (sqlite3_column_type(query.value, 0) != SQLITE_INTEGER || sqlite3_column_type(query.value, 1) != SQLITE_INTEGER ||
            sqlite3_column_type(query.value, 2) != SQLITE_INTEGER || sqlite3_column_type(query.value, 3) != SQLITE_INTEGER ||
            sqlite3_column_type(query.value, 4) != SQLITE_BLOB || sequence <= 0 ||
            peer < 0 || peer > UINT32_MAX || ts < 0 || ts > UINT32_MAX || incoming < 0 || incoming > 1 ||
            type < 0 || type > UINT8_MAX || bytes <= 0 || static_cast<uint32_t>(bytes) > limits_.payload_bytes || !payload)
        {
            out.clear();
            return fail();
        }
        team::ui::TeamChatLogEntry entry;
        entry.local_id = static_cast<uint64_t>(sequence);
        entry.peer_id = static_cast<uint32_t>(peer);
        entry.incoming = incoming != 0;
        entry.ts = static_cast<uint32_t>(ts);
        entry.type = static_cast<team::proto::TeamChatType>(type);
        entry.payload.assign(payload, payload + bytes);
        out.push_back(std::move(entry));
    }
    if (status != SQLITE_DONE)
    {
        out.clear();
        return fail();
    }
    std::reverse(out.begin(), out.end());
    return !out.empty();
}

bool TeamChatLogStore::countIncomingAfter(const team::TeamId& id, uint64_t through, uint32_t& remaining)
{
    if (!valid(id) || !through || through > INT64_MAX || !open()) return false;
    // Validate the boundary and count newer inbound messages in one SQLite
    // snapshot, even if the displayed row has moved out of the latest page.
    Statement query;
    if (!query.prepare(database_, "SELECT MIN(sequence),COUNT(*) FROM team_chat_entries "
                                  "WHERE team=?1 AND sequence>=?2 AND incoming=1") ||
        !bindTeam(query.value, id) ||
        sqlite3_bind_int64(query.value, 2, static_cast<sqlite3_int64>(through)) != SQLITE_OK ||
        sqlite3_step(query.value) != SQLITE_ROW) return fail();
    if (sqlite3_column_int64(query.value, 0) != static_cast<sqlite3_int64>(through)) return false;
    const auto count = sqlite3_column_int64(query.value, 1);
    if (count <= 0 || count - 1 > UINT32_MAX) return false;
    remaining = static_cast<uint32_t>(count - 1);
    return true;
}
} // namespace platform::linux_runtime
