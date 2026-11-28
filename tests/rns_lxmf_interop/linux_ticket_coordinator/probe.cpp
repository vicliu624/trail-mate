#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"
#include "chat/linux_sqlite_lxmf_tickets.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

using Coordinator = chat::lxmf::DeliveryTicketCoordinator;
using State = Coordinator::State;
using Status = chat::LxmfTicketResultStatus;
using Admission = chat::LxmfTicketAdmission;
static unsigned checks = 0;
#define CHECK(value)   \
    do                 \
    {                  \
        ++checks;      \
        assert(value); \
    } while (false)

class ScriptedProvider final : public chat::ILxmfTicketProvider
{
  public:
    uint64_t epoch = 0;
    unsigned recalls = 0, remembers = 0, full = 0, taken = 0;
    chat::LxmfTicketRequestBinding last_request;
    chat::LxmfTicketKey last_key;
    std::array<chat::LxmfTicketResult, 8> results{};
    unsigned head = 0, count = 0;
    Admission remember(const chat::LxmfDeliveryTicket&, chat::LxmfTicketRequestBinding request) override
    {
        ++remembers;
        last_request = request;
        return Admission::Queued;
    }
    Admission recall(const chat::LxmfTicketKey& key, chat::LxmfTicketRequestBinding request) override
    {
        ++recalls;
        last_request = request;
        last_key = key;
        if (full)
        {
            --full;
            return Admission::Full;
        }
        return Admission::Queued;
    }
    bool takeResult(chat::LxmfTicketResult& result) override
    {
        if (!count) return false;
        result = results[head];
        head = (head + 1) % results.size();
        --count;
        ++taken;
        return true;
    }
    bool advanceGeneration(uint64_t value) override
    {
        if (!value || value < epoch) return false;
        epoch = value;
        return true;
    }
    void push(chat::LxmfTicketResult value)
    {
        assert(count < results.size());
        results[(head + count++) % results.size()] = value;
    }
};

static chat::LxmfDeliveryTicket ticket()
{
    chat::LxmfDeliveryTicket value;
    value.key.local_source.fill(0x11);
    value.key.remote_destination.fill(0x22);
    value.expires_s = 200;
    return value;
}
static chat::LxmfTicketResult conclusion(const chat::LxmfDeliveryTicket& value, chat::LxmfTicketRequestBinding request,
                                         Status status = Status::Found)
{
    chat::LxmfTicketResult result;
    result.key = value.key;
    result.binding = request;
    result.ticket = value;
    result.status = status;
    return result;
}
static void isolated()
{
    ScriptedProvider provider;
    Coordinator owner(provider);
    const auto value = ticket();
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Unavailable);
    CHECK(owner.observeAuthenticated(value) == Admission::Unavailable);
    CHECK(owner.bind(value.key.local_source, 7));
    CHECK(owner.observeAuthenticated(value) == Admission::Queued);
    auto written = conclusion(value, provider.last_request, Status::Stale);
    written.operation = chat::LxmfTicketOperation::Remember;
    written.write_committed = true;
    provider.push(written);
    CHECK(owner.tick(100, true) == State::Idle);
    CHECK(owner.statistics().writes_committed == 1);
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    const auto first = owner.request();
    provider.full = 2;
    CHECK(owner.tick(100, true) == State::Admitting);
    CHECK(owner.tick(100, true) == State::Admitting);
    CHECK(owner.tick(100, true) == State::Waiting);
    CHECK(owner.request().token == first.token && provider.last_request.token == first.token);
    CHECK(owner.statistics().recall_full == 2);
    auto wrong = conclusion(value, first);
    ++wrong.binding.generation;
    provider.push(wrong);
    wrong = conclusion(value, first);
    ++wrong.binding.token;
    provider.push(wrong);
    wrong = conclusion(value, first);
    ++wrong.key.remote_destination[0];
    provider.push(wrong);
    provider.push(written);
    provider.push(conclusion(value, first));
    const auto before = provider.taken;
    CHECK(owner.tick(100, true, 255) == State::Waiting);
    CHECK(provider.taken == before + 4 && owner.statistics().ignored_recalls == 3);
    CHECK(owner.tick(100, true) == State::Ticket);
    Coordinator::Selection selected;
    CHECK(owner.copyTicket(selected, 150, true));
    CHECK(selected.ticket.key == value.key && selected.request.token == first.token);
    selected.ticket.bytes.fill(0xff);
    CHECK(owner.copyTicket(selected, 150, true) && selected.ticket.bytes == value.bytes);
    CHECK(!owner.copyTicket(selected, 200, true) && owner.state() == State::Failed);
    CHECK(!selected.ticket.key.valid() && selected.request.token == 0);
    owner.cancel();
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    const auto second = owner.request();
    CHECK(second.token > first.token);
    CHECK(owner.tick(100, true) == State::Waiting);
    provider.push(conclusion(value, first));
    provider.push(conclusion(value, second, Status::Missing));
    CHECK(owner.tick(100, true) == State::NoTicket && owner.lookupStatus() == Status::Missing);
    owner.cancel();
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    CHECK(owner.tick(100, true) == State::Waiting);
    wrong = conclusion(value, owner.request(), Status::StorageError);
    wrong.storage_error = 5;
    provider.push(wrong);
    CHECK(owner.tick(100, true) == State::Failed && owner.storageError() == 5);
    CHECK(owner.bind(value.key.local_source, 8) && owner.state() == State::Idle);
    CHECK(!owner.bind(value.key.local_source, 7));
    auto another = value.key.local_source;
    ++another[0];
    CHECK(!owner.bind(another, 8));
    CHECK(owner.bind(another, 9));
    CHECK(owner.observeAuthenticated(value) == Admission::Invalid);
    CHECK(owner.bind(value.key.local_source, 10));
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    const auto calls = provider.recalls;
    CHECK(owner.tick(0, false) == State::Failed && owner.lookupStatus() == Status::ClockUnavailable);
    CHECK(provider.recalls == calls);
    owner.cancel();
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    CHECK(owner.tick(100, true) == State::Waiting);
    auto expired = value;
    expired.expires_s = 100;
    provider.push(conclusion(expired, owner.request()));
    CHECK(owner.tick(100, true) == State::NoTicket && owner.lookupStatus() == Status::Expired);
    owner.cancel();
    CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
    CHECK(owner.tick(100, true) == State::Waiting);
    wrong = conclusion(value, owner.request());
    ++wrong.ticket.key.local_source[0];
    provider.push(wrong);
    CHECK(owner.tick(100, true) == State::Failed && owner.lookupStatus() == Status::StorageError);
}
int main(int argc, char** argv)
{
    assert(argc == 3);
    const std::string mode = argv[1];
    if (mode == "checks") isolated();
    else
    {
        using Provider = trailmate::linux_app::LinuxSqliteLxmfTickets;
        Provider::Options options;
        options.utc_seconds = +[](void*) noexcept
        { return 100.0; };
        Provider provider(argv[2], 1, options);
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (provider.state() == Provider::State::Initializing)
        {
            CHECK(std::chrono::steady_clock::now() < limit);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(provider.state() == Provider::State::Ready);
        Coordinator owner(provider);
        const auto value = ticket();
        CHECK(owner.bind(value.key.local_source, 1));
        if (mode == "write")
        {
            CHECK(owner.observeAuthenticated(value) == Admission::Queued);
            CHECK(owner.statistics().writes_committed == 0);
            while (!owner.statistics().writes_committed)
            {
                owner.tick(100, true);
                CHECK(std::chrono::steady_clock::now() < limit);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            CHECK(owner.statistics().writes_committed == 1);
        }
        else
        {
            CHECK(mode == "read");
            CHECK(owner.beginRecall(value.key) == Coordinator::Begin::Started);
            while (owner.tick(100, true) == State::Admitting || owner.state() == State::Waiting)
            {
                CHECK(std::chrono::steady_clock::now() < limit);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            Coordinator::Selection selected;
            CHECK(owner.copyTicket(selected, 100, true));
            CHECK(selected.ticket.key == value.key && selected.ticket.bytes == value.bytes && selected.ticket.expires_s == 200);
        }
        provider.shutdown();
    }
    std::cout << "{\"mode\":\"" << mode << "\",\"checks\":" << checks
              << ",\"coordinator_bytes\":" << sizeof(Coordinator) << "}\n";
}
