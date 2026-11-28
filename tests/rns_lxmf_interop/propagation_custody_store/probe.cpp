#include "chat/linux_sqlite_propagation_custody_store.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/esp/arduino_common/storage/sd_record_file_io.h"
#include "platform/esp/common/storage/propagation_custody_file_store.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <openssl/sha.h>
#include <sqlite3.h>
#include <string>
#include <unistd.h>

namespace custody_test
{
extern int fail_sync;
extern bool lose_confirmation;
extern unsigned sync_calls;
void install_vfs();
} // namespace custody_test
namespace fs = std::filesystem;
namespace sd = platform::esp::arduino_common::storage;
namespace storage = platform::esp::storage;
using Result = chat::PropagationCustodyResult;
using Record = chat::PropagationCustodyRecord;
using Store = chat::IPropagationCustodyStore;
using LinuxStore = trailmate::linux_app::LinuxSqlitePropagationCustodyStore;
static unsigned checks = 0;
static void checked(bool value, int line)
{
    if (!value) std::fprintf(stderr, "check failed at line %d, check %u\n", line, checks + 1);
    assert(value);
    ++checks;
}
#define check(value) checked((value), __LINE__)
struct Hash final : storage::SnapshotStreamHash
{
    SHA256_CTX state{};
    bool start() override { return SHA256_Init(&state) == 1; }
    bool update(const uint8_t* p, size_t n) override { return SHA256_Update(&state, p, n) == 1; }
    bool finish(uint8_t* p) override { return SHA256_Final(p, &state) == 1; }
    void reset() override {}
};
struct FaultIo final : storage::RecordFileIo
{
    sd::SdRecordFileIo actual;
    unsigned calls = 0, fail_at = 0;
    bool short_write = false, confirm_lost = false, fail_close = false, lose_commit_once = false, commit_pending = false, fail_all_sync = false;
    FaultIo() { actual.bindSession(sd::test_session); }
    bool fail() { return ++calls == fail_at; }
    OpenResult open(const char* p, Mode m) override { return fail() ? OpenResult{} : actual.open(p, m); }
    bool close(Handle f) override
    {
        const bool bad = fail() || fail_close;
        const bool result = actual.close(f);
        return result && !bad;
    }
    bool size(Handle f, uint64_t& n) override { return !fail() && actual.size(f, n); }
    bool seek(Handle f, uint64_t n) override { return !fail() && actual.seek(f, n); }
    size_t read(Handle f, void* p, size_t n) override { return fail() ? 0 : actual.read(f, p, n); }
    size_t write(Handle f, const void* p, size_t n) override
    {
        commit_pending = n == 1 && *static_cast<const uint8_t*>(p) == 1;
        if (!fail()) return actual.write(f, p, n);
        return short_write && n > 1 ? actual.write(f, p, n / 2) : 0;
    }
    bool sync(Handle f) override
    {
        bool bad = fail() || fail_all_sync;
        if (commit_pending && lose_commit_once)
        {
            bad = true;
            lose_commit_once = false;
        }
        commit_pending = false;
        if (bad && !confirm_lost) return false;
        return actual.sync(f) && !bad;
    }
    bool publish(const char* a, const char* b) override { return !fail() && actual.publish(a, b); }
};
static std::array<uint8_t, 768> payload(unsigned seed)
{
    std::array<uint8_t, 768> bytes{};
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(seed + i * 29);
    return bytes;
}
static Record record(unsigned id, unsigned recipient, const uint8_t* bytes, size_t size)
{
    Record value;
    value.key.transient[0] = uint8_t(id);
    value.key.transient[31] = uint8_t(id + 1); // Do not equate the transient with the payload digest.
    value.key.destination[0] = uint8_t(recipient);
    value.key.destination[15] = uint8_t(recipient + 1);
    value.payload_size = uint32_t(size);
    value.received_s = 1794499200;
    assert(SHA256(bytes, size, value.payload_hash));
    return value;
}
static void readable(Store& store, const Record& expected, const uint8_t* bytes)
{
    std::array<uint8_t, 97> output{};
    Record found;
    uint32_t offset = 0;
    while (offset < expected.payload_size)
    {
        size_t count = 999;
        check(store.read(expected.key, offset, output.data(), output.size(), count, found) == Result::Ok);
        check(count && count <= output.size() && !std::memcmp(output.data(), bytes + offset, count));
        check(found.payload_size == expected.payload_size && !std::memcmp(found.payload_hash, expected.payload_hash, 32));
        offset += uint32_t(count);
    }
    size_t count = 1;
    check(store.read(expected.key, offset, nullptr, 0, count, found) == Result::Ok && count == 0);
    auto wrong = expected.key;
    wrong.destination[15] ^= 0x80;
    check(store.read(wrong, 0, output.data(), output.size(), count, found) == Result::NotFound && count == 0);
    check(store.eraseAuthorized(wrong) == Result::NotFound);
    wrong = expected.key;
    wrong.transient[31] ^= 0x80;
    check(store.read(wrong, 0, output.data(), output.size(), count, found) == Result::NotFound && count == 0);
    check(store.eraseAuthorized(wrong) == Result::NotFound);
}
static void common(Store& store)
{
    const auto a = payload(1), b = payload(2), c = payload(3);
    const auto first = record(7, 9, a.data(), a.size()), second = record(8, 10, b.data(), b.size()), third = record(9, 9, c.data(), 256);
    check(store.putCommitted(first, a.data()) == Result::Unavailable);
    check(store.recover() == Result::Ok);
    check(store.putCommitted(first, a.data()) == Result::Stored);
    check(store.putCommitted(first, a.data()) == Result::Duplicate);
    readable(store, first, a.data());
    auto conflict = record(7, 9, b.data(), b.size());
    check(store.putCommitted(conflict, b.data()) == Result::Invalid);
    conflict = first;
    conflict.payload_hash[31] ^= 1;
    check(store.putCommitted(conflict, a.data()) == Result::Invalid);
    check(store.putCommitted(second, b.data()) == Result::Stored);
    // 768+768+256 fits the byte budget, but the two entry slots are full.
    check(store.putCommitted(third, c.data()) == Result::Full);
    Record listed[1];
    uint32_t cursor = 0;
    size_t count = 99;
    check(store.list(first.key.destination, cursor, listed, 1, count) == Result::Ok && count == 1 && listed[0].key.transient[0] == 7);
    check(store.list(first.key.destination, cursor, listed, 1, count) == Result::Ok && count == 0);
    check(store.recover() == Result::Ok);
    readable(store, first, a.data());
    readable(store, second, b.data());
    check(store.eraseAuthorized(first.key) == Result::Ok);
    check(store.recover() == Result::Ok);
    Record found;
    check(store.read(first.key, 0, nullptr, 0, count, found) == Result::NotFound);
    check(store.putCommitted(third, c.data()) == Result::Stored);
    readable(store, second, b.data());
    readable(store, third, c.data());
}
static void sql(sqlite3* db, const char* text) { assert(sqlite3_exec(db, text, nullptr, nullptr, nullptr) == SQLITE_OK); }
static void sqliteFailures(const fs::path& root)
{
    const auto bytes = payload(4), next = payload(5);
    const auto first = record(40, 9, bytes.data(), bytes.size()), second = record(41, 9, next.data(), next.size());
    const auto path = (root / "sql-failure.sqlite").string();
    chat::PropagationCustodyLimits limits{4, 4096, 12000};
    LinuxStore store(path.c_str(), limits);
    check(store.recover() == Result::Ok);
    check(store.putCommitted(first, bytes.data()) == Result::Stored);
    sqlite3* db = nullptr;
    assert(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    sql(db, "CREATE TRIGGER fail_write BEFORE INSERT ON custody_slots BEGIN SELECT RAISE(ABORT,'injected write failure'); END");
    check(store.putCommitted(second, next.data()) == Result::IoError);
    readable(store, first, bytes.data());
    sql(db, "DROP TRIGGER fail_write");
    sqlite3_close(db);
    for (const bool lost : {false, true})
    {
        check(store.recover() == Result::Ok);
        custody_test::sync_calls = 0;
        custody_test::lose_confirmation = lost;
        custody_test::fail_sync = 1;
        check(store.putCommitted(second, next.data()) == Result::Indeterminate);
        check(custody_test::sync_calls > 0);
        check(store.putCommitted(second, next.data()) == Result::Unavailable);
        custody_test::fail_sync = 0;
        check(store.recover() == Result::Ok);
        readable(store, first, bytes.data());
        const auto retry = store.putCommitted(second, next.data());
        check(retry == Result::Stored || retry == Result::Duplicate);
        readable(store, second, next.data());
        check(store.eraseAuthorized(second.key) == Result::Ok);
    }
    // Force an actual SQLite page quota on this provider's real connection.
    const auto full_path = (root / "page-full.sqlite").string();
    LinuxStore full(full_path.c_str(), limits, 4);
    check(full.recover() == Result::Ok);
    check(full.putCommitted(first, bytes.data()) == Result::Stored);
    std::array<uint8_t, 4096> large{};
    auto bigger = record(42, 9, large.data(), large.size());
    check(full.putCommitted(bigger, large.data()) == Result::Full);
    readable(full, first, bytes.data());
    check(full.recover() == Result::Ok);
    readable(full, first, bytes.data());
    check(store.recover() == Result::Ok);
    assert(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    sql(db, "UPDATE custody_slots SET payload_hash=zeroblob(32)");
    sqlite3_close(db);
    check(store.putCommitted(first, bytes.data()) == Result::Corrupt);
    check(store.recover() == Result::Corrupt);
    check(store.putCommitted(bigger, large.data()) == Result::Unavailable);
}
static void fileFailures(const fs::path& root)
{
    const auto bytes = payload(6), next = payload(7);
    const auto first = record(60, 9, bytes.data(), bytes.size()), second = record(61, 9, next.data(), next.size());
    chat::PropagationCustodyLimits limits{3, 1024, 2304};
    const auto base = (root / "base.pcs").string(), staging = (root / "base.tmp").string();
    Hash hash;
    FaultIo seed;
    storage::PropagationCustodyFileStore baseline(base.c_str(), staging.c_str(), seed, hash, limits);
    sd::test_media_ready = false;
    check(baseline.recover() == Result::Unavailable);
    sd::test_media_ready = true;
    check(baseline.recover() == Result::Ok);
    check(baseline.putCommitted(first, bytes.data()) == Result::Stored);
    // Count all actual transport calls for a clean second-record transaction.
    const auto count_path = (root / "count.pcs").string();
    fs::copy_file(base, count_path, fs::copy_options::overwrite_existing);
    FaultIo counter;
    storage::PropagationCustodyFileStore counted(count_path.c_str(), staging.c_str(), counter, hash, limits);
    check(counted.recover() == Result::Ok);
    counter.calls = 0;
    check(counted.putCommitted(second, next.data()) == Result::Stored);
    const auto operations = counter.calls;
    unsigned indeterminate = 0;
    for (const bool partial : {false, true})
    {
        for (unsigned fault = 1; fault <= operations; ++fault)
        {
            const auto path = (root / "failure.pcs").string();
            fs::copy_file(base, path, fs::copy_options::overwrite_existing);
            FaultIo io;
            storage::PropagationCustodyFileStore tested(path.c_str(), staging.c_str(), io, hash, limits);
            check(tested.recover() == Result::Ok);
            io.calls = 0;
            io.fail_at = fault;
            io.short_write = partial;
            io.confirm_lost = partial;
            const auto outcome = tested.putCommitted(second, next.data());
            check(outcome != Result::Stored && outcome != Result::Duplicate);
            if (outcome == Result::Indeterminate) ++indeterminate;
            io.fail_at = 0;
            check(tested.recover() == Result::Ok);
            readable(tested, first, bytes.data());
            const auto retry = tested.putCommitted(second, next.data());
            check(retry == Result::Stored || retry == Result::Duplicate);
            readable(tested, second, next.data());
        }
    }
    check(indeterminate > 0);
    std::printf("{\"file_transport_fault_positions\":%u,\"file_fault_runs\":%u,\"indeterminate_results\":%u}\n", operations, operations * 2, indeterminate);
    // A replacement SD session must never silently rebind the provider.
    ++sd::test_session;
    check(baseline.putCommitted(second, next.data()) == Result::Unavailable);
    check(baseline.recover() == Result::Unavailable);
    seed.actual.bindSession(sd::test_session);
    check(baseline.recover() == Result::Ok);
    readable(baseline, first, bytes.data());
    sd::test_external_owner = true;
    check(baseline.recover() == Result::Unavailable);
    sd::test_external_owner = false;
    check(baseline.recover() == Result::Ok);
    seed.fail_all_sync = true;
    check(baseline.recover() == Result::IoError);
    Record closed_record;
    size_t closed_count = 999;
    check(baseline.read(first.key, 0, nullptr, 0, closed_count, closed_record) == Result::Unavailable && closed_count == 0);
    check(baseline.putCommitted(first, bytes.data()) == Result::Unavailable);
    seed.fail_all_sync = false;
    check(baseline.recover() == Result::Ok);
    readable(baseline, first, bytes.data());
    // Corrupt actual committed payload, then verify cold failure is closed.
    std::fstream damage(base, std::ios::in | std::ios::out | std::ios::binary);
    damage.seekp(64 + 128);
    damage.put(char(0xff));
    damage.close();
    check(baseline.putCommitted(first, bytes.data()) == Result::Corrupt);
    check(baseline.recover() == Result::Corrupt);
    check(baseline.eraseAuthorized(first.key) == Result::Unavailable);
}
static void boundary(Store& store)
{
    static std::array<uint8_t, 65536> bytes{};
    const auto value = record(88, 89, bytes.data(), bytes.size());
    check(store.recover() == Result::Ok);
    check(store.putCommitted(value, bytes.data()) == Result::Stored);
    readable(store, value, bytes.data());
    auto over = value;
    over.payload_size = 65537;
    check(store.putCommitted(over, bytes.data()) == Result::Invalid);
    check(store.recover() == Result::Ok);
    readable(store, value, bytes.data());
}
static void byteQuota(Store& store)
{
    const auto first_bytes = payload(90), second_bytes = payload(91);
    const auto first = record(90, 9, first_bytes.data(), first_bytes.size());
    const auto second = record(91, 9, second_bytes.data(), second_bytes.size());
    check(store.recover() == Result::Ok);
    check(store.putCommitted(first, first_bytes.data()) == Result::Stored);
    // Four entry slots exist, but 768+768 exceeds the 1024-byte total quota.
    check(store.putCommitted(second, second_bytes.data()) == Result::Full);
    check(store.recover() == Result::Ok);
    readable(store, first, first_bytes.data());
    check(store.eraseAuthorized(first.key) == Result::Ok);
    check(store.putCommitted(second, second_bytes.data()) == Result::Stored);
    check(store.recover() == Result::Ok);
    readable(store, second, second_bytes.data());
}
static void cold(Store& store, const std::string& operation)
{
    const auto bytes = payload(11), other = payload(12);
    const auto first = record(101, 77, bytes.data(), bytes.size()), second = record(102, 78, other.data(), other.size());
    check(store.recover() == Result::Ok);
    if (operation == "seed")
    {
        check(store.putCommitted(first, bytes.data()) == Result::Stored);
        check(store.putCommitted(second, other.data()) == Result::Stored);
    }
    else if (operation == "read")
    {
        readable(store, first, bytes.data());
        readable(store, second, other.data());
        check(store.putCommitted(first, bytes.data()) == Result::Duplicate);
        Record output[1];
        uint32_t cursor = 0;
        size_t count = 0;
        check(store.list(first.key.destination, cursor, output, 1, count) == Result::Ok && count == 1 && output[0].key.transient[0] == 101);
        check(store.list(first.key.destination, cursor, output, 1, count) == Result::Ok && count == 0);
    }
    else if (operation == "fault")
    {
        const auto extra = payload(13);
        const auto third = record(103, 77, extra.data(), extra.size());
        check(store.putCommitted(third, extra.data()) == Result::Indeterminate);
        check(store.putCommitted(third, extra.data()) == Result::Unavailable);
    }
    else if (operation == "verify-fault")
    {
        readable(store, first, bytes.data());
        readable(store, second, other.data());
        const auto extra = payload(13), more = payload(14);
        const auto third = record(103, 77, extra.data(), extra.size()), fourth = record(104, 77, more.data(), more.size());
        const auto retry = store.putCommitted(third, extra.data());
        check(retry == Result::Stored || retry == Result::Duplicate);
        readable(store, third, extra.data());
        check(store.putCommitted(fourth, more.data()) == Result::Stored);
        auto fifth = fourth;
        fifth.key.transient[31] ^= 0x80;
        check(store.putCommitted(fifth, more.data()) == Result::Full);
        Record output[1];
        uint32_t cursor = 0;
        size_t count = 0;
        unsigned listed = 0;
        do
        {
            check(store.list(first.key.destination, cursor, output, 1, count) == Result::Ok);
            listed += unsigned(count);
        } while (count);
        check(listed == 3);
    }
    else if (operation == "erase") check(store.eraseAuthorized(first.key) == Result::Ok);
    else if (operation == "verify-erased")
    {
        Record found;
        size_t count = 999;
        check(store.read(first.key, 0, nullptr, 0, count, found) == Result::NotFound && count == 0);
        readable(store, second, other.data());
    }
    else assert(false);
}
int main(int argc, char** argv)
{
    assert(argc >= 3);
    custody_test::install_vfs();
    const std::string mode = argv[1];
    fs::path root = argv[2];
    if (mode == "component") root /= std::to_string(getpid());
    fs::create_directories(root);
    if (mode == "component")
    {
        chat::PropagationCustodyLimits limits{2, 1024, 2048};
        const auto sql_path = (root / "common.sqlite").string();
        LinuxStore sqlite(sql_path.c_str(), limits);
        common(sqlite);
        Hash hash;
        FaultIo io;
        const auto path = (root / "common.pcs").string(), staging = (root / "common.tmp").string();
        storage::PropagationCustodyFileStore file(path.c_str(), staging.c_str(), io, hash, limits);
        common(file);
        sqliteFailures(root);
        fileFailures(root);
        chat::PropagationCustodyLimits maximum{1, 65536, 65536};
        const auto large_sql = (root / "max.sqlite").string();
        LinuxStore sqlite_max(large_sql.c_str(), maximum);
        boundary(sqlite_max);
        const auto large_file = (root / "max.pcs").string();
        FaultIo maximum_io;
        storage::PropagationCustodyFileStore file_max(large_file.c_str(), staging.c_str(), maximum_io, hash, maximum);
        check(file_max.reservedFileBytes() == 64 + 2 * (128 + 65536 + 16));
        boundary(file_max);
        chat::PropagationCustodyLimits byte_limit{4, 1024, 1024};
        const auto quota_sql = (root / "bytes.sqlite").string();
        LinuxStore sqlite_bytes(quota_sql.c_str(), byte_limit);
        byteQuota(sqlite_bytes);
        const auto quota_file = (root / "bytes.pcs").string();
        storage::PropagationCustodyFileStore file_bytes(quota_file.c_str(), staging.c_str(), maximum_io, hash, byte_limit);
        byteQuota(file_bytes);
    }
    else
    {
        assert(argc == 4);
        chat::PropagationCustodyLimits limits{4, 1024, 3072};
        const std::string backend = argv[3];
        if (backend == "sqlite")
        {
            const auto path = (root / "cold.sqlite").string();
            LinuxStore store(path.c_str(), limits);
            if (mode == "fault")
            {
                custody_test::fail_sync = 1;
                custody_test::lose_confirmation = true;
            }
            cold(store, mode);
        }
        else
        {
            Hash hash;
            FaultIo io;
            const auto path = (root / "cold.pcs").string(), staging = (root / "cold.tmp").string();
            storage::PropagationCustodyFileStore store(path.c_str(), staging.c_str(), io, hash, limits);
            if (mode == "fault")
            {
                io.lose_commit_once = true;
                io.confirm_lost = true;
            }
            cold(store, mode);
        }
    }
    std::printf("{\"mode\":\"%s\",\"checks\":%u,\"file_provider_size\":%zu}\n", mode.c_str(), checks, sizeof(storage::PropagationCustodyFileStore));
}
