#include "platform/esp/arduino_common/chat/infra/store/esp_nvs_lxmf_tickets.h"
#include "platform/esp/common/storage/storage_maintenance_owner.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <nvs.h>

using Provider = chat::infra::EspNvsLxmfTickets;
using Admission = chat::LxmfTicketAdmission;
using Status = chat::LxmfTicketResultStatus;
using Ticket = chat::LxmfDeliveryTicket;
using Result = chat::LxmfTicketResult;
using Owner = platform::esp::common::storage::StorageMaintenanceOwner;
using Config = platform::esp::common::storage::StorageMaintenanceOwnerConfig;

struct Clock
{
    std::atomic<double> utc{1800000000.0};
    std::atomic<unsigned> wakes{0};
    static double now(void* context) noexcept { return static_cast<Clock*>(context)->utc; }
    static void wake(void* context) noexcept { ++static_cast<Clock*>(context)->wakes; }
    Provider::Options options() { return {now, this, wake, this}; }
};

Ticket ticket(unsigned id = 1)
{
    Ticket value{};
    value.key.local_source[0] = uint8_t(id);
    value.key.remote_destination[0] = 0xa1;
    value.bytes[0] = uint8_t(id);
    value.expires_s = 1800001000.0;
    return value;
}

void drain(Provider& provider)
{
    unsigned slices = 0;
    while (provider.pending())
    {
        const unsigned before = nvs_port::callCount();
        assert(provider.serviceOne());
        assert(nvs_port::callCount() - before <= 1);
        assert(++slices <= 256);
    }
}

Result take(Provider& provider)
{
    Result result{};
    assert(provider.takeResult(result));
    return result;
}

struct Fixture
{
    Clock clock;
    Provider provider{1, clock.options()};
    Fixture()
    {
        drain(provider);
        assert(provider.state() == Provider::State::Ready && provider.accepting());
    }
    ~Fixture()
    {
        provider.stop();
        assert(nvs_port::handleCount() == 0);
    }
    Result remember(const Ticket& value, unsigned token = 1)
    {
        assert(provider.remember(value, {provider.generation(), token}) == Admission::Queued);
        drain(provider);
        return take(provider);
    }
    Result recall(const Ticket& value, unsigned token = 2)
    {
        assert(provider.recall(value.key, {provider.generation(), token}) == Admission::Queued);
        drain(provider);
        return take(provider);
    }
};

void persistenceAndFullKeys()
{
    nvs_port::reset();
    {
        Fixture f;
        auto value = ticket();
        value.bytes = {}; // A zero-valued 16-byte ticket is valid.
        assert(f.recall(value).status == Status::Missing);
        const auto saved = f.remember(value);
        assert(saved.status == Status::Committed && saved.write_committed);
        assert(nvs_port::durable.at("t00").size() == 64);
        auto other = value;
        other.key.local_source[15] = 2;
        other.bytes[15] = 3;
        assert(f.remember(other, 3).write_committed);
        assert(f.recall(value).ticket.bytes == value.bytes);
        assert(f.recall(other).ticket.bytes == other.bytes);
        other.key.remote_destination[15] = 4;
        assert(f.recall(other).status == Status::Missing);
    }
    {
        Fixture cold;
        const auto found = cold.recall(ticket());
        assert(found.status == Status::Found && found.ticket.bytes == Ticket{}.bytes);
        assert(!found.write_committed && nvs_port::commits == 2);
    }
    std::cout << "persistence, explicit record, full local/remote keys and cold restart: pass\n";
}

void errorsAndCorruption()
{
    for (int operation = 0; operation < 4; ++operation)
    {
        nvs_port::reset();
        Fixture f;
        constexpr int error = 0x3456;
        if (operation == 0) nvs_port::open_error = error;
        if (operation == 1) nvs_port::read_error = error;
        if (operation == 2) nvs_port::write_error = error;
        if (operation == 3) nvs_port::commit_error = error;
        const auto result = f.remember(ticket());
        assert(result.status == Status::StorageError && result.storage_error == error);
        assert(!result.write_committed && nvs_port::durable.empty());
    }
    for (int kind = 0; kind < 5; ++kind)
    {
        nvs_port::reset();
        Fixture f;
        assert(f.remember(ticket()).write_committed);
        auto& record = nvs_port::durable.at("t00");
        if (kind == 0) record[40] ^= 1;
        if (kind == 1) record.resize(63);
        if (kind == 2) record.resize(65);
        if (kind == 3) record[0] ^= 1;
        if (kind == 4) nvs_port::durable["t01"] = record;
        const auto before = nvs_port::durable;
        const auto result = f.recall(ticket());
        assert(result.status == Status::StorageError && !result.write_committed);
        assert(nvs_port::durable == before && nvs_port::commits == 1);
    }
    nvs_port::reset();
    {
        Clock clock;
        nvs_port::open_error = 0x4567;
        Provider provider(1, clock.options());
        drain(provider);
        assert(provider.state() == Provider::State::Failed);
        assert(provider.recall(ticket().key, {1, 1}) == Admission::Unavailable);
        provider.stop();
    }
    std::cout << "ordinary open/read/write/commit errors, CRC/schema/length/duplicates and no erase: pass\n";
}

void finiteSlotsAndQueues()
{
    nvs_port::reset();
    Fixture f;
    for (unsigned i = 1; i <= 16; ++i) assert(f.remember(ticket(i), i).write_committed);
    const auto full = nvs_port::durable;
    auto overflow = f.remember(ticket(17), 17);
    assert(overflow.status == Status::StorageError && overflow.storage_error == Provider::kCapacity);
    assert(!overflow.write_committed && nvs_port::durable == full);
    auto replacement = ticket(1);
    replacement.bytes[1] = 9;
    assert(f.remember(replacement).write_committed); // Exact-key replacement.
    f.clock.utc = 1800001001.0;
    auto fresh = ticket(17);
    fresh.expires_s = 1800002000.0;
    assert(f.remember(fresh).write_committed); // Expired slot may be reused.
    assert(nvs_port::durable.size() == 16);
    assert(f.provider.recall(fresh.key, {1, 11}) == Admission::Queued);
    assert(f.provider.recall(fresh.key, {1, 12}) == Admission::Queued);
    const auto before_full = nvs_port::callCount();
    assert(f.provider.recall(fresh.key, {1, 13}) == Admission::Full);
    assert(nvs_port::callCount() == before_full); // Admission does no I/O.
    drain(f.provider);                            // Two completed results occupy the result ring.
    assert(f.provider.recall(fresh.key, {1, 13}) == Admission::Queued);
    const auto parked = nvs_port::callCount();
    assert(!f.provider.pending() && !f.provider.serviceOne());
    assert(nvs_port::callCount() == parked);
    assert(take(f.provider).binding.token == 11);
    drain(f.provider);
    assert(take(f.provider).binding.token == 12);
    assert(take(f.provider).binding.token == 13);
    std::cout << "16 finite slots, exact update/expired reuse, no live eviction, requests2/results2 parking: pass\n";
}

void clockAndGenerations()
{
    nvs_port::reset();
    Fixture f;
    const auto value = ticket();
    for (double invalid : {0.0, 1577836799.0, std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()})
    {
        f.clock.utc = invalid;
        assert(f.provider.recall(value.key, {1, 1}) == Admission::Unavailable);
    }
    f.clock.utc = 1800000000.0;
    auto bad = value;
    bad.expires_s = std::numeric_limits<double>::infinity();
    assert(f.provider.remember(bad, {1, 1}) == Admission::Invalid);
    assert(f.provider.recall({}, {1, 1}) == Admission::Invalid);
    assert(f.provider.recall(value.key, {1, 0}) == Admission::Invalid);
    assert(f.provider.advanceGeneration(1) && !f.provider.advanceGeneration(0));
    assert(f.provider.remember(value, {1, 1}) == Admission::Queued);
    f.clock.utc = 0;
    drain(f.provider);
    assert(take(f.provider).status == Status::ClockUnavailable);
    f.clock.utc = 1800000000.0;
    nvs_port::commit_hook = [&]
    { assert(f.provider.advanceGeneration(2)); };
    const auto committed = f.remember(value);
    assert(committed.status == Status::Stale && committed.write_committed);
    assert(committed.ticket.bytes == Ticket{}.bytes && !committed.ticket.key.valid());
    nvs_port::commit_hook = {};
    assert(f.provider.generation() == 2 && !f.provider.advanceGeneration(1));
    assert(f.provider.recall(value.key, {1, 2}) == Admission::Stale);
    assert(f.provider.recall(value.key, {2, 3}) == Admission::Queued);
    drain(f.provider);
    f.clock.utc = value.expires_s;
    assert(take(f.provider).status == Status::Expired); // Consumption recheck.
    f.clock.utc = 1800000000.0;
    assert(f.provider.recall(value.key, {2, 4}) == Admission::Queued);
    drain(f.provider);
    f.clock.utc = 0;
    assert(take(f.provider).status == Status::ClockUnavailable);
    f.clock.utc = 1800000000.0;
    nvs_port::commit_hook = [&]
    { assert(!f.provider.advanceGeneration(UINT64_MAX)); };
    const auto exhausted = f.remember(value);
    assert(exhausted.status == Status::Stale && exhausted.write_committed);
    assert(f.provider.generation() == UINT64_MAX && f.provider.state() == Provider::State::Failed);
    f.provider.stop();
    f.provider.resume();
    assert(!f.provider.pending() && !f.provider.advanceGeneration(1));
    assert(f.provider.recall(value.key, {UINT64_MAX, 9}) != Admission::Queued);
    std::cout << "strict UTC/expiry, generation admission and commit race, monotonic exhaustion: pass\n";
}

template <class Predicate>
void waitFor(Predicate predicate)
{
    const auto due = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!predicate())
    {
        assert(std::chrono::steady_clock::now() < due);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

struct OwnerContext
{
    Clock clock;
    Provider provider;
    Owner* owner = nullptr;
    std::atomic<unsigned> slices{0};
    OwnerContext() : provider(1, {Clock::now, &clock, wake, this}) {}
    static void wake(void* context) noexcept
    {
        auto& self = *static_cast<OwnerContext*>(context);
        if (self.owner) (void)self.owner->notifyPrivateWork();
    }
    static bool pending(void* context) { return static_cast<OwnerContext*>(context)->provider.pending(); }
    static void step(void* context)
    {
        auto& self = *static_cast<OwnerContext*>(context);
        ++self.slices;
        (void)self.provider.serviceOne();
    }
    static void stop(void* context) { static_cast<OwnerContext*>(context)->provider.stop(); }
    static void resume(void* context) { static_cast<OwnerContext*>(context)->provider.resume(); }
    Config config()
    {
        Config result{};
        result.private_context = this;
        result.private_pending = pending;
        result.private_step = step;
        result.private_stop = stop;
        result.private_resume = resume;
        result.startup_gate = platform::esp::common::storage::StorageStartupGate::DisplayTransaction;
        return result;
    }
};

void ownerLifecycle()
{
    nvs_port::reset();
    OwnerContext context;
    Owner owner;
    kernel_port::Lifetime kernel;
    context.owner = &owner;
    owner.configure(context.config());
    assert(owner.prepareTask() && owner.resumePrivateWork());
    waitFor([&]
            { return context.provider.state() == Provider::State::Ready; });
    assert(!owner.isArmed() && !owner.initialHydrationReady() && !owner.initialHydrationPending());
    // Callback configuration is immutable after task creation.
    OwnerContext replacement;
    owner.configure(replacement.config());
    assert(context.provider.remember(ticket(), {1, 1}) == Admission::Queued);
    Result result{};
    waitFor([&]
            { return context.provider.takeResult(result); });
    assert(result.write_committed && replacement.slices == 0);

    // Hold one ordinary commit at its real owner boundary, then request Stop.
    std::mutex gate;
    std::condition_variable changed;
    bool entered = false, release = false;
    nvs_port::commit_hook = [&]
    {
        std::unique_lock<std::mutex> lock(gate);
        entered = true;
        changed.notify_one();
        changed.wait(lock, [&]
                     { return release; });
    };
    assert(context.provider.remember(ticket(2), {1, 2}) == Admission::Queued);
    {
        std::unique_lock<std::mutex> lock(gate);
        assert(changed.wait_for(lock, std::chrono::seconds(3), [&]
                                { return entered; }));
    }
    context.provider.requestStop();
    assert(owner.requestStop());
    assert(!context.provider.accepting());
    assert(!owner.stopped()); // SD was never armed; private I/O is still active.
    assert(context.provider.recall(ticket().key, {1, 3}) == Admission::Stopped);
    {
        std::lock_guard<std::mutex> lock(gate);
        release = true;
        changed.notify_one();
    }
    waitFor([&]
            { return owner.stopped(); });
    assert(nvs_port::handleCount() == 0 && context.provider.state() == Provider::State::Stopped);
    result = take(context.provider);
    assert(result.status == Status::Stale && result.write_committed);
    nvs_port::commit_hook = {};
    assert(owner.resumePrivateWork());
    waitFor([&]
            { return context.provider.state() == Provider::State::Ready; });
    assert(context.provider.advanceGeneration(2));
    assert(context.provider.recall(ticket(2).key, {2, 4}) == Admission::Queued);
    waitFor([&]
            { return context.provider.takeResult(result); });
    assert(result.status == Status::Found);

    // Private service also runs while the SD display gate is closed.
    assert(owner.arm(1, false));
    waitFor([&]
            { return owner.initialHydrationPending(); });
    assert(context.provider.recall(ticket().key, {2, 5}) == Admission::Queued);
    assert(context.provider.recall(ticket().key, {2, 6}) == Admission::Queued);
    waitFor([&]
            { return !context.provider.pending(); });
    assert(context.provider.recall(ticket().key, {2, 7}) == Admission::Queued);
    const auto parked = context.slices.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    assert(context.slices == parked); // Result-full parks, does not requeue.
    context.provider.requestStop();
    assert(owner.requestStop());
    waitFor([&]
            { return owner.stopped(); });
    assert(!owner.initialHydrationReady() && kernel_port::tasks.size() == 1 && kernel_port::queues.size() == 1);
    while (context.provider.takeResult(result)) assert(result.status == Status::Stale);
    std::cout << "existing owner: no SD, immutable callbacks, gated hydration, stop during commit, resume, result-full fairness: pass\n";
}

void stopBeforeStartup()
{
    nvs_port::reset();
    OwnerContext context;
    Owner owner;
    kernel_port::Lifetime kernel;
    context.owner = &owner;
    owner.configure(context.config());
    context.provider.requestStop();
    assert(owner.requestStop() && owner.stopped());
    assert(context.provider.state() == Provider::State::Stopped);
    assert(nvs_port::callCount() == 0 && kernel_port::tasks.empty());
    assert(owner.resumePrivateWork());
    waitFor([&]
            { return context.provider.state() == Provider::State::Ready; });
    context.provider.requestStop();
    owner.requestStop();
    waitFor([&]
            { return owner.stopped(); });
    std::cout << "unstarted stop without I/O/task creation, then normal resume: pass\n";
}

void stoppedResultsStayStaleAfterResume()
{
    nvs_port::reset();
    Fixture f;
    assert(f.remember(ticket()).write_committed);
    assert(f.provider.recall(ticket().key, {1, 10}) == Admission::Queued);
    assert(f.provider.remember(ticket(2), {1, 11}) == Admission::Queued);
    drain(f.provider);
    // Two completed results and two queued requests span the same generation.
    assert(f.provider.recall(ticket().key, {1, 12}) == Admission::Queued);
    assert(f.provider.recall(ticket(2).key, {1, 13}) == Admission::Queued);
    assert(!f.provider.pending());
    f.provider.requestStop();
    f.provider.stop();
    f.provider.resume();
    drain(f.provider);
    assert(f.provider.accepting() && f.provider.generation() == 1);
    auto result = take(f.provider);
    assert(result.binding.token == 10 && result.status == Status::Stale && !result.ticket.key.valid());
    result = take(f.provider);
    assert(result.binding.token == 11 && result.status == Status::Stale && result.write_committed);
    assert(!result.ticket.key.valid());
    const auto before = nvs_port::callCount();
    drain(f.provider);
    for (unsigned token : {12U, 13U})
    {
        result = take(f.provider);
        assert(result.binding.token == token && result.status == Status::Stale && !result.write_committed);
        assert(!result.ticket.key.valid());
    }
    assert(nvs_port::callCount() == before);                 // Cancelled queued work performs no I/O.
    assert(f.recall(ticket(2), 14).status == Status::Found); // Durable data is retained.
    std::cout << "completed/queued results stay stale across same-generation Stop/resume; commit facts and durable data preserved: pass\n";
}

int main()
{
    persistenceAndFullKeys();
    errorsAndCorruption();
    finiteSlotsAndQueues();
    clockAndGenerations();
    ownerLifecycle();
    stopBeforeStartup();
    stoppedResultsStayStaleAfterResume();
    std::cout << "ordinary ESP private ticket production-port checks passed; host Impl="
              << Provider::fixedStateBytes() << ", host provider=" << sizeof(Provider)
              << "; no ESP aggregate memory claim\n";
}
