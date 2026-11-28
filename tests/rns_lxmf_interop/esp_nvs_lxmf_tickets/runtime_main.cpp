#include "platform/esp/arduino_common/chat/infra/store/esp_nvs_lxmf_tickets.h"
#include "platform/esp/arduino_common/chat/infra/store/sd_store.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/esp/arduino_common/storage/storage_runtime.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/esp/common/memory_budget.h"
#include "sys/clock.h"
#include <iostream>
#include <nvs.h>

namespace storage = platform::esp::arduino_common::storage;
using Provider = chat::infra::EspNvsLxmfTickets;
std::atomic<uint32_t> utc{1800000000U};
std::atomic<size_t> reservation{0};
namespace sys
{
uint32_t epoch_seconds_now() { return utc; }
} // namespace sys
namespace platform::esp::common::memory
{
bool admit(const char* name, size_t internal, size_t dma, size_t psram, size_t floor, size_t dma_floor, size_t psram_floor)
{
    assert(std::string(name) == "storage_owner" && floor == 40U * 1024U);
    assert(internal > 8192 && !dma && !psram && !dma_floor && !psram_floor);
    reservation = internal;
    return true; // Normal admission, no allocation-failure/pressure simulation.
}
} // namespace platform::esp::common::memory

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

int main()
{
    kernel_port::Lifetime kernel;
    nvs_port::forbidden_thread = std::this_thread::get_id();
    auto& provider = storage::lxmf_ticket_provider();
    assert(&provider == &storage::lxmf_ticket_provider());
    assert(storage::prepare_deferred_storage()); // No SD present.
    storage::start_deferred_storage(nullptr, nullptr, chat::MeshProtocol::Meshtastic);
    waitFor([&]
            { return provider.state() == Provider::State::Ready; });
    assert(!storage::initial_hydration_pending() && !storage::initial_hydration_ready());
    assert(!storage::deferred_storage_stopped() && reservation > 8192);
    chat::LxmfDeliveryTicket ticket{};
    ticket.key.local_source[0] = 1;
    ticket.key.remote_destination[0] = 2;
    ticket.bytes[0] = 3;
    ticket.expires_s = 1800001000.0;
    utc = 7; // Uptime cannot substitute for strict UTC in runtime wiring.
    assert(provider.remember(ticket, {1, 1}) == chat::LxmfTicketAdmission::Unavailable);
    utc = 1800000000;
    assert(provider.remember(ticket, {1, 1}) == chat::LxmfTicketAdmission::Queued);
    chat::LxmfTicketResult result{};
    waitFor([&]
            { return provider.takeResult(result); });
    assert(result.status == chat::LxmfTicketResultStatus::Committed && result.write_committed);

    std::mutex gate;
    std::condition_variable changed;
    bool in_commit = false, release = false;
    nvs_port::commit_hook = [&]
    {
        std::unique_lock<std::mutex> lock(gate);
        in_commit = true;
        changed.notify_one();
        changed.wait(lock, [&]
                     { return release; });
    };
    assert(provider.remember(ticket, {1, 2}) == chat::LxmfTicketAdmission::Queued);
    {
        std::unique_lock<std::mutex> lock(gate);
        assert(changed.wait_for(lock, std::chrono::seconds(3), [&]
                                { return in_commit; }));
    }
    storage::stop_deferred_storage();
    storage::tick_deferred_storage();
    assert(!storage::deferred_storage_stopped());
    assert(!provider.accepting() && provider.state() == Provider::State::Ready);
    assert(!storage::prepare_deferred_storage());
    assert(provider.recall(ticket.key, {1, 3}) == chat::LxmfTicketAdmission::Stopped);
    {
        std::lock_guard<std::mutex> lock(gate);
        release = true;
        changed.notify_one();
    }
    waitFor(storage::deferred_storage_stopped);
    assert(nvs_port::handleCount() == 0);
    assert(provider.takeResult(result) && result.write_committed && result.status == chat::LxmfTicketResultStatus::Stale);
    nvs_port::commit_hook = {};
    storage::resume_deferred_storage();
    waitFor([&]
            { return provider.state() == Provider::State::Ready; });
    assert(!storage::initial_hydration_ready());
    assert(provider.recall(ticket.key, {1, 4}) == chat::LxmfTicketAdmission::Queued);
    waitFor([&]
            { return provider.takeResult(result); });
    assert(result.status == chat::LxmfTicketResultStatus::Found);

    // Wire the ordinary SD lifecycle only after private service is live.
    chat::SdStore sd;
    storage::port_sd_ready = true;
    storage::start_deferred_storage(&sd, nullptr, chat::MeshProtocol::Meshtastic);
    waitFor(storage::initial_hydration_pending);
    assert(sd.begins == 0 && !storage::initial_hydration_ready());
    assert(provider.recall(ticket.key, {1, 5}) == chat::LxmfTicketAdmission::Queued);
    waitFor([&]
            { return provider.takeResult(result); });
    assert(result.status == chat::LxmfTicketResultStatus::Found && sd.begins == 0);
    platform::esp::boards::port_display_gate = true;
    storage::tick_deferred_storage();
    waitFor(storage::initial_hydration_ready);
    assert(sd.begins == 1 && storage::consume_hydration_ready());
    storage::stop_deferred_storage();
    waitFor(storage::deferred_storage_stopped);
    assert(kernel_port::tasks.size() == 1 && kernel_port::queues.size() == 1 && nvs_port::handleCount() == 0);
    std::cout << "production storage_runtime: singleton, strict UTC, no-SD startup/stop/commit/resume, independent gated SD hydration; one existing task/queue: pass\n";
}
