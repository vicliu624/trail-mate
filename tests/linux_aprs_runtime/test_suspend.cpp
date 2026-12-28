#include "platform/linux/aprs_runtime.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>

void testSuspension(const std::filesystem::path& root)
{
    using namespace platform::linux_runtime;
    using namespace radio_link;
    LinuxAprsRuntime runtime((root / ("suspension-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string());
    auto wait_phase = [&](bool suspended)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline)
        {
            radio_link::Snapshot link;
            runtime.snapshotRadio(link);
            if ((link.phase == Phase::Suspended) == suspended) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(false && "Suspension transition timed out");
    };
    assert(runtime.setSuspended(static_cast<AprsSuspendSource>(255), true) == Error::InvalidInput);
    assert(runtime.setSuspended(AprsSuspendSource::Maintenance, true) == Error::None);
    runtime.start();
    wait_phase(true);
    assert(runtime.setSuspended(AprsSuspendSource::Realtime, true) == Error::None);
    assert(runtime.setSuspended(AprsSuspendSource::Maintenance, false) == Error::None);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    wait_phase(true);
    assert(runtime.scan(1, 100).error == Error::Busy);
    assert(runtime.connect(2).error == Error::Busy);
    assert(runtime.requestBeacon(3).error == Error::Busy);
    aprs::MessageRequest request;
    request.request = 4;
    assert(runtime.requestMessage(request).error == Error::Busy);
    aprs::Snapshot snapshot;
    runtime.snapshot(snapshot);
    assert(!snapshot.radio_ready && !snapshot.tx_permitted);
    assert(snapshot.beacon.state == aprs::BeaconState::Suspended && snapshot.beacon.remaining_ms == 0);
    aprs::Settings settings;
    std::uint64_t before = 0, after = 0;
    runtime.settings(settings, before);
    assert(!settings.enabled && !settings.radio_tx_permitted);
    // Admission pressure for settings must not prevent a resource pause/release.
    for (unsigned i = 0; i < 80; ++i)
        runtime.requestSettingsReplace(100 + i, UINT64_MAX, settings);
    assert(runtime.setSuspended(AprsSuspendSource::SystemSleep, true) == Error::None);
    assert(runtime.setSuspended(AprsSuspendSource::Realtime, false) == Error::None);
    wait_phase(true);
    assert(runtime.setSuspended(AprsSuspendSource::SystemSleep, false) == Error::None);
    wait_phase(false);
    runtime.settings(settings, after);
    assert(after == before && !settings.enabled && !settings.radio_tx_permitted);
    runtime.stop();
    LinuxAprsRuntime unavailable((root / ("suspension-unavailable-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string());
    unavailable.start();
    assert(unavailable.scan(500, 100).admission == Admission::Accepted);
    auto wait_unavailable = [&]()
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline)
        {
            radio_link::Snapshot link;
            unavailable.snapshotRadio(link);
            if (link.phase == Phase::Unavailable) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(false && "Backend failure must be visible after resume");
    };
    wait_unavailable();
    assert(unavailable.setSuspended(AprsSuspendSource::Maintenance, true) == Error::None);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    radio_link::Snapshot paused;
    unavailable.snapshotRadio(paused);
    assert(paused.phase == Phase::Suspended);
    assert(unavailable.setSuspended(AprsSuspendSource::Maintenance, false) == Error::None);
    wait_unavailable();
    unavailable.stop();
}
