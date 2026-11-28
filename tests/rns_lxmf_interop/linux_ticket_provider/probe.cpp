#include "chat/linux_sqlite_lxmf_tickets.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <sqlite3.h>
#include <thread>
#include <vector>

using Store = trailmate::linux_app::LinuxSqliteLxmfTickets;
using Admission = chat::LxmfTicketAdmission;
using Status = chat::LxmfTicketResultStatus;
using namespace std::chrono_literals;
static std::atomic<double> utc{1000};
static std::atomic<uint64_t> clock_reads{0};
static unsigned checks = 0;
static void check(bool value)
{
    ++checks;
    assert(value);
}
template <class Predicate>
static void eventually(Predicate predicate)
{
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (!predicate())
    {
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::sleep_for(1ms);
    }
}
static Store::Options options()
{
    Store::Options value;
    value.utc_seconds = +[](void*) noexcept
    { ++clock_reads; return utc.load(); };
    return value;
}
static void ready(Store& store)
{
    eventually([&]
               { return store.state() != Store::State::Initializing; });
    check(store.state() == Store::State::Ready);
}
static chat::LxmfTicketKey key(unsigned index)
{
    chat::LxmfTicketKey value;
    value.local_source.fill(1);
    value.remote_destination.fill(2);
    if (index == 1) value.remote_destination[15] = 3;
    else if (index == 2) value.local_source[15] = 4;
    else if (index)
    {
        value.local_source[14] = uint8_t(index);
        value.remote_destination[15] = 5;
    }
    return value;
}
static chat::LxmfDeliveryTicket ticket(unsigned index, double expiry = 5000)
{
    chat::LxmfDeliveryTicket value;
    value.key = key(index);
    value.expires_s = expiry;
    if (index != 3)
        for (size_t i = 0; i < 16; ++i) value.bytes[i] = uint8_t(index * 17 + i);
    return value;
}
static chat::LxmfTicketResult take(Store& store, uint64_t token)
{
    chat::LxmfTicketResult result;
    eventually([&]
               { return store.takeResult(result); });
    check(result.binding.token == token);
    return result;
}
static void remember(Store& store, const chat::LxmfDeliveryTicket& value, uint64_t generation, uint64_t token)
{
    check(store.remember(value, {generation, token}) == Admission::Queued);
    const auto result = take(store, token);
    check(result.status == Status::Committed && result.write_committed);
    check(!result.ticket.key.valid()); // Write conclusions never expose ticket bytes.
}
static chat::LxmfTicketResult recall(Store& store, const chat::LxmfTicketKey& value, uint64_t generation, uint64_t token)
{
    check(store.recall(value, {generation, token}) == Admission::Queued);
    return take(store, token);
}
struct Sql
{
    sqlite3* value = nullptr;
    explicit Sql(const std::filesystem::path& path) { check(sqlite3_open(path.string().c_str(), &value) == SQLITE_OK); }
    ~Sql() { sqlite3_close(value); }
    void exec(const char* text) { check(sqlite3_exec(value, text, nullptr, nullptr, nullptr) == SQLITE_OK); }
    int count()
    {
        sqlite3_stmt* statement = nullptr;
        check(sqlite3_prepare_v2(value, "SELECT COUNT(*) FROM lxmf_outbound_tickets", -1, &statement, nullptr) == SQLITE_OK);
        check(sqlite3_step(statement) == SQLITE_ROW);
        const auto result = sqlite3_column_int(statement, 0);
        sqlite3_finalize(statement);
        return result;
    }
};
static void delayedWriteCases(const std::filesystem::path& path, bool generation_change)
{
    utc = 1100;
    Store store(path, 1, options());
    ready(store);
    remember(store, ticket(0), 1, 1);
    Sql sql(path);
    for (size_t i = 0; i < Store::kQueueDepth; ++i) check(store.recall(key(0), {1, 100 + i}) == Admission::Queued);
    eventually([&]
               { return store.pendingResults() == Store::kQueueDepth; });
    check(store.remember(ticket(20), {1, 200}) == Admission::Queued);
    // The full result ring holds this confirmed write's conclusion. An actual
    // SQLite read witnesses the effect before its generation is retired.
    eventually([&]
               { return sql.count() == 2; });
    check(store.remember(ticket(21, generation_change ? 5000 : 1100.5), {1, 201}) == Admission::Queued);
    if (generation_change) check(store.advanceGeneration(2));
    else utc = 1101;
    for (size_t i = 0; i < Store::kQueueDepth; ++i)
    {
        const auto result = take(store, 100 + i);
        check(result.status == (generation_change ? Status::Stale : Status::Found));
        if (generation_change) check(!result.ticket.key.valid());
    }
    const auto committed = take(store, 200);
    check(committed.write_committed && committed.status == (generation_change ? Status::Stale : Status::Committed));
    check(!committed.ticket.key.valid());
    const auto retired = take(store, 201);
    check(!retired.write_committed && retired.status == (generation_change ? Status::Stale : Status::Expired));
    check(!retired.ticket.key.valid());
    store.shutdown();
    check(sql.count() == 2);
    Store reopened(path, 3, options());
    ready(reopened);
    check(recall(reopened, key(20), 3, 300).status == Status::Found);
    check(recall(reopened, key(21), 3, 301).status == Status::Missing);
    reopened.shutdown();
}
int main(int argc, char** argv)
{
    assert(argc == 3);
    const std::string mode = argv[1];
    const auto path = std::filesystem::absolute(argv[2]);
    if (mode == "cold_write")
    {
        Store store(path, 7, options());
        ready(store);
        for (unsigned i = 0; i < 4; ++i) remember(store, ticket(i), 7, i + 1);
        store.shutdown();
        check(store.state() == Store::State::Stopped);
    }
    else if (mode == "cold_read")
    {
        Store store(path, 7, options());
        ready(store);
        for (unsigned i = 0; i < 4; ++i)
        {
            const auto result = recall(store, key(i), 7, i + 1);
            check(result.status == Status::Found && result.ticket.key == key(i));
            check(result.ticket.bytes == ticket(i).bytes && result.ticket.expires_s == 5000);
        }
        check(recall(store, key(40), 7, 9).status == Status::Missing);
        utc = 5000;
        const auto expired = recall(store, key(0), 7, 10);
        check(expired.status == Status::Expired && !expired.ticket.key.valid());
        store.shutdown();
        Sql sql(path);
        check(sql.count() == 4); // No expiry deletion.
    }
    else
    {
        check(mode == "checks");
        Store store(path, 1, options());
        ready(store);
        check(store.remember(ticket(0), {0, 1}) == Admission::Invalid);
        check(store.recall({}, {1, 1}) == Admission::Invalid);
        check(store.recall(key(0), {1, 0}) == Admission::Invalid);
        check(store.remember(ticket(0, 1000), {1, 1}) == Admission::Invalid);
        check(store.remember(ticket(0, std::numeric_limits<double>::infinity()), {1, 1}) == Admission::Invalid);
        utc = 0;
        check(store.recall(key(0), {1, 1}) == Admission::Unavailable);
        utc = 1000;
        remember(store, ticket(0), 1, 1);
        remember(store, ticket(3), 1, 2); // Sixteen zero bytes is valid upstream.
        check(recall(store, key(1), 1, 3).status == Status::Missing);
        check(recall(store, key(2), 1, 4).status == Status::Missing);
        check(store.recall(key(0), {1, 5}) == Admission::Queued);
        eventually([&]
                   { return store.pendingResults() == 1; });
        check(store.advanceGeneration(2));
        check(!store.advanceGeneration(1));
        check(!store.advanceGeneration(0));
        auto result = take(store, 5);
        check(result.status == Status::Stale && !result.ticket.key.valid());
        check(store.recall(key(0), {1, 6}) == Admission::Stale);
        check(recall(store, key(0), 2, 7).status == Status::Found);
        check(store.recall(key(0), {2, 8}) == Admission::Queued);
        eventually([&]
                   { return store.pendingResults() == 1; });
        utc = 0;
        result = take(store, 8);
        check(result.status == Status::ClockUnavailable && !result.ticket.key.valid());
        utc = 1000;
        remember(store, ticket(1, 1001.25), 2, 9);
        check(store.recall(key(1), {2, 10}) == Admission::Queued);
        eventually([&]
                   { return store.pendingResults() == 1; });
        utc = 1001.25;
        result = take(store, 10);
        check(result.status == Status::Expired && !result.ticket.key.valid());
        utc = 1002;
        Sql sql(path);
        const int retained = sql.count();
        sql.exec("BEGIN IMMEDIATE");
        check(store.remember(ticket(11), {2, 11}) == Admission::Queued);
        result = take(store, 11);
        check(result.status == Status::StorageError && !result.write_committed && !result.ticket.key.valid());
        check(result.storage_error == SQLITE_BUSY || result.storage_error == SQLITE_LOCKED);
        sql.exec("ROLLBACK");
        check(sql.count() == retained);
        check(recall(store, key(11), 2, 12).status == Status::Missing);
        // Fill the bounded result ring, then queue writes. At most one write
        // can be in flight before publishing blocks, so Full is deterministic.
        for (size_t i = 0; i < Store::kQueueDepth; ++i) check(store.recall(key(0), {2, 100 + i}) == Admission::Queued);
        eventually([&]
                   { return store.pendingResults() == Store::kQueueDepth; });
        std::vector<unsigned> admitted;
        bool full = false;
        for (unsigned i = 20; i < 52; ++i)
        {
            const auto admission = store.remember(ticket(i), {2, 200 + i});
            if (admission == Admission::Full)
            {
                full = true;
                break;
            }
            check(admission == Admission::Queued);
            admitted.push_back(i);
        }
        check(full && !admitted.empty() && admitted.size() <= Store::kQueueDepth + 1);
        store.shutdown();
        check(store.state() == Store::State::Stopped);
        check(store.recall(key(0), {2, 999}) == Admission::Stopped);
        const auto retired_clock_reads = clock_reads.load();
        utc = 0;
        check(store.recall(key(0), {2, 1000}) == Admission::Stopped);
        check(store.remember(ticket(30), {2, 1001}) == Admission::Stopped);
        check(clock_reads.load() == retired_clock_reads);
        utc = 1002;
        check(sql.count() == retained + int(admitted.size()));
        Store reopened(path, 3, options());
        ready(reopened);
        for (auto index : admitted) check(recall(reopened, key(index), 3, 1000 + index).status == Status::Found);
        reopened.shutdown();
        const auto directory_path = path.parent_path() / "database-is-directory";
        std::filesystem::create_directory(directory_path);
        Store invalid(directory_path, 1, options());
        eventually([&]
                   { return invalid.state() != Store::State::Initializing; });
        check(invalid.state() == Store::State::Failed);
        check(invalid.recall(key(0), {1, 1}) == Admission::Unavailable);
        invalid.shutdown();
        delayedWriteCases(path.parent_path() / "generation.sqlite", true);
        delayedWriteCases(path.parent_path() / "processing-expiry.sqlite", false);
    }
    std::printf("{\"mode\":\"%s\",\"checks\":%u,\"fixed_owner_bytes\":%zu,\"snapshot_bytes\":%zu,\"queue_depth\":%zu}\n",
                mode.c_str(), checks, Store::fixedStateBytes(), sizeof(chat::LxmfDeliveryTicket), Store::kQueueDepth);
}
