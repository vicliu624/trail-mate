#include "chat/linux_sqlite_lxmf_tickets.h"
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <sqlite3.h>
#include <thread>

namespace trailmate::linux_app
{
namespace
{
using Admission = chat::LxmfTicketAdmission;
using Status = chat::LxmfTicketResultStatus;
using Operation = chat::LxmfTicketOperation;
template <class T, size_t Depth>
struct Ring
{
    std::array<T, Depth> slots{};
    size_t head = 0, count = 0;
    bool push(const T& value)
    {
        if (count == Depth) return false;
        slots[(head + count) % Depth] = value;
        ++count;
        return true;
    }
    bool pop(T& value)
    {
        if (!count) return false;
        value = slots[head];
        slots[head] = {};
        head = (head + 1) % Depth;
        --count;
        return true;
    }
    void clear()
    {
        slots = {};
        head = count = 0;
    }
};
bool usableClock(double value) { return std::isfinite(value) && value > 0; }
bool execute(sqlite3* database, const char* sql) { return sqlite3_exec(database, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }
} // namespace
struct LinuxSqliteLxmfTickets::Impl
{
    struct Request
    {
        chat::LxmfTicketKey key;
        chat::LxmfTicketRequestBinding binding;
        chat::LxmfDeliveryTicket ticket;
        Operation operation = Operation::Recall;
    };
    std::filesystem::path path;
    Options options;
    std::atomic<uint64_t> generation;
    std::atomic<State> state{State::Initializing};
    std::mutex mutex;
    std::condition_variable wake;
    Ring<Request, kQueueDepth> requests;
    Ring<chat::LxmfTicketResult, kQueueDepth> results;
    bool stopping = false;
    std::thread worker;
    Impl(std::filesystem::path value, uint64_t epoch, Options configured)
        : path(std::move(value)), options(configured), generation(epoch), worker([this]
                                                                                 { run(); }) {}
    ~Impl() { stop(); }
    double now() const noexcept { return options.utc_seconds ? options.utc_seconds(options.clock_context) : 0; }
    Admission admit(const Request& request)
    {
        if (!request.key.valid() || !request.binding.valid()) return Admission::Invalid;
        std::lock_guard<std::mutex> lock(mutex);
        if (stopping) return Admission::Stopped;
        if (state.load() != State::Ready) return Admission::Unavailable;
        if (request.binding.generation != generation.load()) return Admission::Stale;
        const auto utc = now();
        if (!usableClock(utc)) return Admission::Unavailable;
        if (request.operation == Operation::Remember && !request.ticket.live(utc)) return Admission::Invalid;
        if (!requests.push(request)) return Admission::Full;
        wake.notify_all();
        return Admission::Queued;
    }
    void sanitize(chat::LxmfTicketResult& result)
    {
        if (result.binding.generation != generation.load())
        {
            result.status = Status::Stale;
            result.ticket = {};
        }
        else if (result.status == Status::Found)
        {
            const auto utc = now();
            if (!usableClock(utc))
            {
                result.status = Status::ClockUnavailable;
                result.ticket = {};
            }
            else if (!result.ticket.live(utc))
            {
                result.status = Status::Expired;
                result.ticket = {};
            }
        }
    }
    chat::LxmfTicketResult process(sqlite3* database, const Request& request)
    {
        chat::LxmfTicketResult result;
        result.key = request.key;
        result.binding = request.binding;
        result.operation = request.operation;
        if (request.binding.generation != generation.load())
        {
            result.status = Status::Stale;
            return result;
        }
        const auto utc = now();
        if (!usableClock(utc))
        {
            result.status = Status::ClockUnavailable;
            return result;
        }
        if (request.operation == Operation::Remember && !request.ticket.live(utc))
        {
            result.status = Status::Expired;
            return result;
        }
        sqlite3_stmt* statement = nullptr;
        const char* sql = request.operation == Operation::Remember
                              ? "INSERT INTO lxmf_outbound_tickets(local_source,remote_destination,ticket,expires) VALUES(?,?,?,?) "
                                "ON CONFLICT(local_source,remote_destination) DO UPDATE SET ticket=excluded.ticket,expires=excluded.expires"
                              : "SELECT ticket,expires FROM lxmf_outbound_tickets WHERE local_source=? AND remote_destination=?";
        int code = sqlite3_prepare_v2(database, sql, -1, &statement, nullptr);
        if (code == SQLITE_OK) code = sqlite3_bind_blob(statement, 1, request.key.local_source.data(), 16, SQLITE_TRANSIENT);
        if (code == SQLITE_OK) code = sqlite3_bind_blob(statement, 2, request.key.remote_destination.data(), 16, SQLITE_TRANSIENT);
        if (code == SQLITE_OK && request.operation == Operation::Remember)
        {
            code = sqlite3_bind_blob(statement, 3, request.ticket.bytes.data(), 16, SQLITE_TRANSIENT);
            if (code == SQLITE_OK) code = sqlite3_bind_double(statement, 4, request.ticket.expires_s);
        }
        if (code == SQLITE_OK && request.binding.generation != generation.load())
        {
            sqlite3_finalize(statement);
            result.status = Status::Stale;
            return result;
        }
        if (code == SQLITE_OK) code = sqlite3_step(statement);
        if (request.operation == Operation::Remember && code == SQLITE_DONE)
        {
            result.write_committed = true;
            result.status = Status::Committed;
        }
        else if (request.operation == Operation::Recall && code == SQLITE_DONE) result.status = Status::Missing;
        else if (request.operation == Operation::Recall && code == SQLITE_ROW)
        {
            if (sqlite3_column_type(statement, 0) == SQLITE_BLOB && sqlite3_column_bytes(statement, 0) == 16 &&
                (sqlite3_column_type(statement, 1) == SQLITE_FLOAT || sqlite3_column_type(statement, 1) == SQLITE_INTEGER))
            {
                result.ticket.key = request.key;
                std::memcpy(result.ticket.bytes.data(), sqlite3_column_blob(statement, 0), 16);
                result.ticket.expires_s = sqlite3_column_double(statement, 1);
                result.status = Status::Found;
            }
            else
            {
                result.status = Status::StorageError;
                result.storage_error = SQLITE_CORRUPT;
            }
        }
        else
        {
            result.status = Status::StorageError;
            result.storage_error = code;
        }
        const int finalized = sqlite3_finalize(statement);
        if (finalized != SQLITE_OK)
        {
            result.status = Status::StorageError;
            result.storage_error = finalized;
            result.write_committed = false;
            result.ticket = {};
        }
        if (result.write_committed && !sqlite3_get_autocommit(database))
        {
            result.status = Status::StorageError;
            result.storage_error = SQLITE_MISUSE;
            result.write_committed = false;
        }
        sanitize(result);
        return result;
    }
    void run() noexcept
    {
        sqlite3* database = nullptr;
        bool opened = false;
        try
        {
            opened = !path.empty() && generation.load() && options.utc_seconds && options.busy_timeout_ms <= 500 &&
                     sqlite3_open_v2(path.string().c_str(), &database, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) == SQLITE_OK &&
                     sqlite3_busy_timeout(database, int(options.busy_timeout_ms)) == SQLITE_OK &&
                     execute(database, "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL;") &&
                     execute(database, "CREATE TABLE IF NOT EXISTS lxmf_outbound_tickets("
                                       "local_source BLOB NOT NULL CHECK(length(local_source)=16),"
                                       "remote_destination BLOB NOT NULL CHECK(length(remote_destination)=16),"
                                       "ticket BLOB NOT NULL CHECK(length(ticket)=16),expires REAL NOT NULL,"
                                       "PRIMARY KEY(local_source,remote_destination)) WITHOUT ROWID");
        }
        catch (...)
        {
            opened = false;
        }
        if (!opened)
        {
            if (database) sqlite3_close(database);
            state = State::Failed;
            wake.notify_all();
            return;
        }
        state = State::Ready;
        wake.notify_all();
        for (;;)
        {
            Request request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&]
                          { return stopping || requests.count; });
                if (!requests.pop(request))
                {
                    if (stopping) break;
                    else continue;
                }
            }
            auto result = process(database, request);
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&]
                          { return stopping || results.count < kQueueDepth; });
                if (!stopping)
                {
                    sanitize(result);
                    results.push(result);
                }
            }
        }
        sqlite3_close(database);
        state = State::Stopped;
    }
    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            wake.notify_all();
        }
        if (worker.joinable()) worker.join();
        {
            std::lock_guard<std::mutex> lock(mutex);
            requests.clear();
            results.clear();
        }
        state = State::Stopped;
    }
};
LinuxSqliteLxmfTickets::LinuxSqliteLxmfTickets(std::filesystem::path path, uint64_t generation, Options options)
    : impl_(std::make_unique<Impl>(std::move(path), generation, options)) {}
LinuxSqliteLxmfTickets::~LinuxSqliteLxmfTickets() = default;
chat::LxmfTicketAdmission LinuxSqliteLxmfTickets::remember(const chat::LxmfDeliveryTicket& ticket, chat::LxmfTicketRequestBinding binding)
{
    return impl_->admit({ticket.key, binding, ticket, Operation::Remember});
}
chat::LxmfTicketAdmission LinuxSqliteLxmfTickets::recall(const chat::LxmfTicketKey& key, chat::LxmfTicketRequestBinding binding)
{
    return impl_->admit({key, binding, {}, Operation::Recall});
}
bool LinuxSqliteLxmfTickets::takeResult(chat::LxmfTicketResult& result)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->results.pop(result)) return false;
    impl_->sanitize(result);
    impl_->wake.notify_all();
    return true;
}
bool LinuxSqliteLxmfTickets::advanceGeneration(uint64_t generation)
{
    if (!generation) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->stopping) return false;
    if (generation < impl_->generation.load()) return false;
    impl_->generation = generation;
    impl_->wake.notify_all();
    return true;
}
LinuxSqliteLxmfTickets::State LinuxSqliteLxmfTickets::state() const { return impl_->state.load(); }
size_t LinuxSqliteLxmfTickets::pendingResults() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->results.count;
}
void LinuxSqliteLxmfTickets::shutdown() { impl_->stop(); }
size_t LinuxSqliteLxmfTickets::fixedStateBytes() { return sizeof(Impl); }
} // namespace trailmate::linux_app
