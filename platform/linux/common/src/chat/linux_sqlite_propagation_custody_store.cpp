#include "chat/linux_sqlite_propagation_custody_store.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <openssl/sha.h>
#include <sqlite3.h>

namespace trailmate::linux_app
{
namespace
{
using Result = chat::PropagationCustodyResult;
using Record = chat::PropagationCustodyRecord;
using Key = chat::PropagationCustodyKey;
struct Statement
{
    sqlite3_stmt* value = nullptr;
    ~Statement() { sqlite3_finalize(value); }
    bool prepare(sqlite3* db, const char* sql) { return sqlite3_prepare_v2(db, sql, -1, &value, nullptr) == SQLITE_OK; }
};
bool exec(sqlite3* db, const char* sql) { return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }
bool nonzero(const uint8_t* bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (bytes[i]) return true;
    return false;
}
bool validKey(const Key& key) { return nonzero(key.transient, 32) && nonzero(key.destination, 16); }
bool hashMatches(const void* bytes, size_t size, const uint8_t expected[32])
{
    uint8_t hash[32];
    return SHA256(static_cast<const uint8_t*>(bytes), size, hash) && !std::memcmp(hash, expected, 32);
}
bool keyParameters(sqlite3_stmt* value, const Key& key)
{
    return sqlite3_bind_blob(value, 1, key.transient, 32, SQLITE_STATIC) == SQLITE_OK &&
           sqlite3_bind_blob(value, 2, key.destination, 16, SQLITE_STATIC) == SQLITE_OK;
}
// Columns: slot, transient, destination, payload_hash, payload, received_s.
bool decode(sqlite3_stmt* row, const chat::PropagationCustodyLimits& limits, Record& record, bool verify)
{
    record = {};
    const auto size = sqlite3_column_bytes(row, 4);
    if (sqlite3_column_type(row, 0) != SQLITE_INTEGER || sqlite3_column_int64(row, 0) < 0 ||
        sqlite3_column_int64(row, 0) >= limits.entries || sqlite3_column_type(row, 1) != SQLITE_BLOB ||
        sqlite3_column_bytes(row, 1) != 32 || sqlite3_column_type(row, 2) != SQLITE_BLOB || sqlite3_column_bytes(row, 2) != 16 ||
        sqlite3_column_type(row, 3) != SQLITE_BLOB || sqlite3_column_bytes(row, 3) != 32 ||
        sqlite3_column_type(row, 4) != SQLITE_BLOB || size <= 0 || uint32_t(size) > limits.payload_bytes ||
        sqlite3_column_type(row, 5) != SQLITE_INTEGER || sqlite3_column_int64(row, 5) < 0 || sqlite3_column_int64(row, 5) > UINT32_MAX) return false;
    const auto* transient = sqlite3_column_blob(row, 1);
    const auto* destination = sqlite3_column_blob(row, 2);
    const auto* hash = sqlite3_column_blob(row, 3);
    const auto* payload = sqlite3_column_blob(row, 4);
    if (!transient || !destination || !hash || !payload) return false;
    std::memcpy(record.key.transient, transient, 32);
    std::memcpy(record.key.destination, destination, 16);
    std::memcpy(record.payload_hash, hash, 32);
    record.payload_size = uint32_t(size);
    record.received_s = uint32_t(sqlite3_column_int64(row, 5));
    return validKey(record.key) && (!verify || hashMatches(payload, record.payload_size, record.payload_hash));
}
Result failure(sqlite3* db) { return (sqlite3_errcode(db) & 0xff) == SQLITE_FULL ? Result::Full : Result::IoError; }
constexpr const char* kSelect = "SELECT slot,transient,destination,payload_hash,payload,received_s FROM custody_slots WHERE transient=?1 AND destination=?2";
} // namespace

LinuxSqlitePropagationCustodyStore::~LinuxSqlitePropagationCustodyStore()
{
    if (db_) sqlite3_close(db_);
}
Result LinuxSqlitePropagationCustodyStore::endTransaction(bool commit, Result success)
{
    if (!commit)
    {
        // FULL/IOERR can make SQLite roll back automatically. Do not mistake
        // that already-closed transaction for a new rollback failure.
        if (!sqlite3_get_autocommit(db_) && !exec(db_, "ROLLBACK")) ready_ = false;
        return success;
    }
    if (exec(db_, "COMMIT")) return success;
    // Do not compensate by deleting records. The caller must close/recover and
    // discover the actual committed state before an idempotent retry.
    ready_ = false;
    return Result::Indeterminate;
}
Result LinuxSqlitePropagationCustodyStore::recover()
{
    ready_ = false;
    if (db_)
    {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    if (!limits_.valid() || pageLimit() < 4 || pageLimit() > 4096 || !path_ || !*path_ || !std::strcmp(path_, ":memory:")) return Result::Invalid;
    if (sqlite3_open_v2(path_, &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) return Result::Unavailable;
    sqlite3_busy_timeout(db_, 100);
    sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, int(limits_.payload_bytes + 4096));
    sqlite3_limit(db_, SQLITE_LIMIT_SQL_LENGTH, 8192);
    sqlite3_db_config(db_, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr);
    if (!exec(db_, "PRAGMA page_size=4096; PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL; PRAGMA cache_size=-64;")) return Result::IoError;
    {
        Statement pages;
        char budget[64];
        std::snprintf(budget, sizeof(budget), "PRAGMA max_page_count=%u", pageLimit());
        if (!pages.prepare(db_, budget) || sqlite3_step(pages.value) != SQLITE_ROW || sqlite3_column_int64(pages.value, 0) != pageLimit()) return Result::Corrupt;
    }
    {
        Statement page_size;
        if (!page_size.prepare(db_, "PRAGMA page_size") || sqlite3_step(page_size.value) != SQLITE_ROW || sqlite3_column_int(page_size.value, 0) != 4096) return Result::Corrupt;
    }
    {
        Statement check;
        if (!check.prepare(db_, "PRAGMA quick_check(1)") || sqlite3_step(check.value) != SQLITE_ROW ||
            !sqlite3_column_text(check.value, 0) || std::strcmp(reinterpret_cast<const char*>(sqlite3_column_text(check.value, 0)), "ok")) return Result::Corrupt;
    }
    {
        Statement tables;
        if (!tables.prepare(db_, "SELECT count(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'") || sqlite3_step(tables.value) != SQLITE_ROW) return Result::Corrupt;
        if (sqlite3_column_int(tables.value, 0) == 0)
        {
            if (!exec(db_, "BEGIN IMMEDIATE; CREATE TABLE custody_config(version INTEGER NOT NULL, entries INTEGER NOT NULL, payload_bytes INTEGER NOT NULL, total_bytes INTEGER NOT NULL);"
                           "CREATE TABLE custody_slots(slot INTEGER PRIMARY KEY,transient BLOB NOT NULL CHECK(length(transient)=32),destination BLOB NOT NULL CHECK(length(destination)=16),"
                           "payload_hash BLOB NOT NULL CHECK(length(payload_hash)=32),payload BLOB NOT NULL,received_s INTEGER NOT NULL,UNIQUE(transient,destination));")) return endTransaction(false, Result::IoError);
            Statement config;
            if (!config.prepare(db_, "INSERT INTO custody_config VALUES(1,?1,?2,?3)") ||
                sqlite3_bind_int(config.value, 1, int(limits_.entries)) != SQLITE_OK ||
                sqlite3_bind_int(config.value, 2, int(limits_.payload_bytes)) != SQLITE_OK ||
                sqlite3_bind_int64(config.value, 3, sqlite3_int64(limits_.total_bytes)) != SQLITE_OK || sqlite3_step(config.value) != SQLITE_DONE) return endTransaction(false, Result::IoError);
            const auto result = endTransaction(true, Result::Ok);
            if (result != Result::Ok) return result;
        }
    }
    {
        Statement config;
        if (!config.prepare(db_, "SELECT version,entries,payload_bytes,total_bytes FROM custody_config") || sqlite3_step(config.value) != SQLITE_ROW ||
            sqlite3_column_int(config.value, 0) != 1 || sqlite3_column_int64(config.value, 1) != limits_.entries ||
            sqlite3_column_int64(config.value, 2) != limits_.payload_bytes || sqlite3_column_int64(config.value, 3) != sqlite3_int64(limits_.total_bytes) ||
            sqlite3_step(config.value) != SQLITE_DONE) return Result::Corrupt;
    }
    Statement rows;
    if (!rows.prepare(db_, "SELECT slot,transient,destination,payload_hash,payload,received_s FROM custody_slots ORDER BY slot")) return Result::Corrupt;
    uint64_t bytes = 0;
    uint32_t entries = 0;
    int status;
    Record record;
    while ((status = sqlite3_step(rows.value)) == SQLITE_ROW)
    {
        if (!decode(rows.value, limits_, record, true)) return Result::Corrupt;
        bytes += record.payload_size;
        if (++entries > limits_.entries || bytes > limits_.total_bytes) return Result::Corrupt;
    }
    if (status != SQLITE_DONE) return Result::Corrupt;
    ready_ = true;
    return Result::Ok;
}
Result LinuxSqlitePropagationCustodyStore::putCommitted(const Record& record, const uint8_t* payload)
{
    if (!ready_) return Result::Unavailable;
    if (!validKey(record.key) || !payload || !record.payload_size || record.payload_size > limits_.payload_bytes ||
        !hashMatches(payload, record.payload_size, record.payload_hash)) return Result::Invalid;
    if (!exec(db_, "BEGIN IMMEDIATE")) return failure(db_);
    {
        Statement existing;
        if (!existing.prepare(db_, kSelect) || !keyParameters(existing.value, record.key)) return endTransaction(false, failure(db_));
        const auto status = sqlite3_step(existing.value);
        if (status == SQLITE_ROW)
        {
            Record previous;
            if (!decode(existing.value, limits_, previous, true))
            {
                ready_ = false;
                return endTransaction(false, Result::Corrupt);
            }
            if (previous.payload_size != record.payload_size || std::memcmp(previous.payload_hash, record.payload_hash, 32) ||
                std::memcmp(sqlite3_column_blob(existing.value, 4), payload, record.payload_size)) return endTransaction(false, Result::Invalid);
            // Finish the read statement before the transaction is committed.
            sqlite3_reset(existing.value);
            return endTransaction(true, Result::Duplicate);
        }
        if (status != SQLITE_DONE) return endTransaction(false, failure(db_));
    }
    uint32_t slot = 0, entries = 0;
    uint64_t bytes = 0;
    {
        Statement usage;
        if (!usage.prepare(db_, "SELECT slot,length(payload) FROM custody_slots ORDER BY slot")) return endTransaction(false, failure(db_));
        int status;
        while ((status = sqlite3_step(usage.value)) == SQLITE_ROW)
        {
            const auto occupied = sqlite3_column_int64(usage.value, 0);
            const auto size = sqlite3_column_int64(usage.value, 1);
            if (occupied < 0 || occupied >= limits_.entries || size <= 0 || size > limits_.payload_bytes)
            {
                ready_ = false;
                return endTransaction(false, Result::Corrupt);
            }
            if (occupied == slot) ++slot;
            bytes += uint64_t(size);
            ++entries;
        }
        if (status != SQLITE_DONE) return endTransaction(false, failure(db_));
    }
    if (bytes > limits_.total_bytes || entries > limits_.entries)
    {
        ready_ = false;
        return endTransaction(false, Result::Corrupt);
    }
    if (entries == limits_.entries || record.payload_size > limits_.total_bytes - bytes) return endTransaction(false, Result::Full);
    Statement insert;
    if (!insert.prepare(db_, "INSERT INTO custody_slots(slot,transient,destination,payload_hash,payload,received_s) VALUES(?3,?1,?2,?4,?5,?6)") ||
        !keyParameters(insert.value, record.key) || sqlite3_bind_int(insert.value, 3, int(slot)) != SQLITE_OK ||
        sqlite3_bind_blob(insert.value, 4, record.payload_hash, 32, SQLITE_STATIC) != SQLITE_OK ||
        sqlite3_bind_blob(insert.value, 5, payload, int(record.payload_size), SQLITE_STATIC) != SQLITE_OK ||
        sqlite3_bind_int64(insert.value, 6, record.received_s) != SQLITE_OK || sqlite3_step(insert.value) != SQLITE_DONE) return endTransaction(false, failure(db_));
    return endTransaction(true, Result::Stored);
}
Result LinuxSqlitePropagationCustodyStore::list(const uint8_t destination[16], uint32_t& cursor, Record* output, size_t capacity, size_t& count)
{
    count = 0;
    if (!ready_) return Result::Unavailable;
    if (!destination || !nonzero(destination, 16) || !output || !capacity || cursor > limits_.entries) return Result::Invalid;
    Statement query;
    if (!query.prepare(db_, "SELECT slot,transient,destination,payload_hash,payload,received_s FROM custody_slots WHERE destination=?1 AND slot>=?2 ORDER BY slot LIMIT ?3") ||
        sqlite3_bind_blob(query.value, 1, destination, 16, SQLITE_STATIC) != SQLITE_OK || sqlite3_bind_int(query.value, 2, int(cursor)) != SQLITE_OK ||
        sqlite3_bind_int(query.value, 3, int(std::min<size_t>(capacity, limits_.entries))) != SQLITE_OK) return Result::IoError;
    auto next = cursor;
    int status = SQLITE_DONE;
    while (count < capacity && (status = sqlite3_step(query.value)) == SQLITE_ROW)
    {
        if (!decode(query.value, limits_, output[count], true))
        {
            count = 0;
            ready_ = false;
            return Result::Corrupt;
        }
        next = uint32_t(sqlite3_column_int(query.value, 0)) + 1;
        ++count;
    }
    if (status != SQLITE_ROW && status != SQLITE_DONE)
    {
        count = 0;
        ready_ = false;
        return Result::IoError;
    }
    cursor = count ? next : limits_.entries;
    return Result::Ok;
}
Result LinuxSqlitePropagationCustodyStore::read(const Key& key, uint32_t offset, uint8_t* output, size_t capacity, size_t& count, Record& record)
{
    count = 0;
    record = {};
    if (!ready_) return Result::Unavailable;
    if (!validKey(key) || (!output && capacity)) return Result::Invalid;
    Statement query;
    if (!query.prepare(db_, kSelect) || !keyParameters(query.value, key)) return Result::IoError;
    const auto status = sqlite3_step(query.value);
    if (status == SQLITE_DONE) return Result::NotFound;
    if (status != SQLITE_ROW)
    {
        ready_ = false;
        return Result::IoError;
    }
    Record found;
    if (!decode(query.value, limits_, found, true))
    {
        ready_ = false;
        return Result::Corrupt;
    }
    if (offset > found.payload_size) return Result::Invalid;
    const auto copied = std::min<size_t>(capacity, found.payload_size - offset);
    if (copied) std::memcpy(output, static_cast<const uint8_t*>(sqlite3_column_blob(query.value, 4)) + offset, copied);
    record = found;
    count = copied;
    return Result::Ok;
}
Result LinuxSqlitePropagationCustodyStore::eraseAuthorized(const Key& key)
{
    if (!ready_) return Result::Unavailable;
    if (!validKey(key)) return Result::Invalid;
    if (!exec(db_, "BEGIN IMMEDIATE")) return failure(db_);
    Statement remove;
    if (!remove.prepare(db_, "DELETE FROM custody_slots WHERE transient=?1 AND destination=?2") || !keyParameters(remove.value, key) ||
        sqlite3_step(remove.value) != SQLITE_DONE) return endTransaction(false, failure(db_));
    const auto result = sqlite3_changes(db_) ? Result::Ok : Result::NotFound;
    return endTransaction(true, result);
}
} // namespace trailmate::linux_app
