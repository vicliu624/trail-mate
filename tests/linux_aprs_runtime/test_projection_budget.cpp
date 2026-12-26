#include "platform/linux/aprs_runtime.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>

namespace
{
template <class Predicate>
void waitForProjection(Predicate ready)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!ready() && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(ready());
}
} // namespace
void testProjectionBudget(const std::filesystem::path& root)
{
    using namespace platform::linux_runtime;
    using namespace radio_link;
    const auto directory = root / ("projection-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    LinuxAprsRuntime runtime(directory.string());
    runtime.start();
    waitForProjection([&]
                      { return runtime.projectionStats().models == 1; });
    auto baseline = runtime.projectionStats();
    assert(baseline.staging_bytes == 0 && baseline.published_bytes == 0);
    waitForProjection([&]
                      { return runtime.projectionStats().ticks >= baseline.ticks + 5; });
    auto stats = runtime.projectionStats();
    assert(stats.models == baseline.models && stats.settings == baseline.settings);

    aprs::Settings settings;
    std::uint64_t revision = 0;
    runtime.settings(settings, revision);
    settings.local_station.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
    settings.local_station.callsign.size = 6;
    assert(runtime.requestSettingsReplace(40, revision, settings).admission == Admission::Accepted);
    waitForProjection([&]
                      { return runtime.projectionStats().settings == baseline.settings + 1; });
    assert(runtime.projectionStats().models == baseline.models);
    aprs::Settings saved;
    runtime.settings(saved, revision);
    assert(revision == 1 && saved.local_station.callsign.size == 6);

    communication::ContactView contact;
    auto peer = saved.local_station;
    peer.ssid = 1;
    contact.address = {communication::Protocol::Aprs, peer};
    contact.favorite = true;
    assert(runtime.requestContactUpdate(41, contact).admission == Admission::Accepted);
    waitForProjection([&]
                      { return runtime.projectionStats().models == baseline.models + 1; });
    aprs::PageResult page;
    communication::ContactView actual;
    assert(runtime.contacts({0, 1}, &actual, 1, page) == Error::None);
    assert(page.total == 1 && page.written == 1 && actual.favorite);
    stats = runtime.projectionStats();
    assert(stats.published_bytes == sizeof(communication::ContactView) && stats.staging_bytes == 0);
    // Warm both sides once. Updating the same contact reuses its record buffers.
    contact.favorite = false;
    assert(runtime.requestContactUpdate(43, contact).admission == Admission::Accepted);
    const auto previous_models = stats.models;
    waitForProjection([&]
                      { return runtime.projectionStats().models == previous_models + 1; });
    stats = runtime.projectionStats();
    assert(stats.published_bytes == sizeof(communication::ContactView) && stats.staging_bytes == sizeof(communication::ContactView));

    // A rejected settings transaction must not invalidate either projection.
    baseline = runtime.projectionStats();
    assert(runtime.requestSettingsReplace(42, 0, settings).admission == Admission::Accepted);
    bool rejected = false;
    waitForProjection([&]
                      {
        aprs::Event event;
        while (runtime.pollEvent(event))
            if (const auto* result = std::get_if<aprs::SettingsCommitted>(&event.value))
                if (result->request == 42) rejected = result->error == Error::RevisionConflict;
        return rejected; });
    waitForProjection([&]
                      { return runtime.projectionStats().ticks >= baseline.ticks + 5; });
    stats = runtime.projectionStats();
    assert(stats.models == baseline.models && stats.settings == baseline.settings);
    runtime.stop();
}
