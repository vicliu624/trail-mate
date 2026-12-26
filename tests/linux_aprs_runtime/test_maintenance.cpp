#include "platform/linux/detail/aprs_maintenance_lease.h"
#include <cassert>
#include <filesystem>

void testMaintenance(const std::filesystem::path& root)
{
    using namespace platform::linux_runtime;
    using namespace radio_link;
    auto runtime = std::make_shared<LinuxAprsRuntime>((root / ("maintenance-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string());
    {
        detail::AprsMaintenanceLease timeout(runtime, std::chrono::milliseconds(0));
        assert(!timeout);
    }
    runtime->start();
    auto wait = [&](bool suspended)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline)
        {
            Snapshot state;
            runtime->snapshotRadio(state);
            if ((state.phase == Phase::Suspended) == suspended) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(false && "Maintenance lease transition timed out");
    };
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    wait(false);
    {
        detail::AprsMaintenanceLease gate(runtime);
        assert(gate);
        assert(runtime->connect(1).error == Error::Busy);
        runtime->setSuspended(AprsSuspendSource::Realtime, true);
    }
    wait(true);
    runtime->setSuspended(AprsSuspendSource::Realtime, false);
    wait(false);
    {
        detail::AprsMaintenanceLease gate(runtime);
        assert(gate);
        gate.retainUntilShutdown();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    wait(true);
    runtime->stop();
}
