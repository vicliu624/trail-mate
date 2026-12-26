#include "platform/linux/aprs_runtime.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif

using namespace platform::linux_runtime;
using namespace radio_link;
void testSuspension(const std::filesystem::path& root);
void testMaintenance(const std::filesystem::path& root);
void testMessagePages(const std::filesystem::path& root);
void testProjectionBudget(const std::filesystem::path& root);
template <class Predicate>
void until(Predicate ready)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!ready() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(ready());
}
int main(int argc, char** argv)
{
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    assert(argc == 2);
    testMessagePages(std::filesystem::path(argv[1]));
    testProjectionBudget(std::filesystem::path(argv[1]));
    testSuspension(std::filesystem::path(argv[1]));
    testMaintenance(std::filesystem::path(argv[1]));
    const auto directory = std::filesystem::path(argv[1]) / ("runtime-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::uint64_t expected_settings_revision = 0;
    {
        LinuxAprsRuntime runtime(directory.string());
        runtime.start();
        aprs::Settings settings;
        std::uint64_t revision = 0;
        settings.local_station.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
        settings.local_station.callsign.size = 6;
        settings.enabled = true;
        assert(runtime.requestSettingsReplace(100, 0, settings).admission == Admission::Accepted);
        until([&]
              {std::uint64_t r=0;aprs::Settings s;runtime.settings(s,r);return r==1; });
        aprs::Event e;
        bool committed = false;
        while (runtime.pollEvent(e))
            if (const auto* c = std::get_if<aprs::SettingsCommitted>(&e.value))
            {
                assert(c->request == 100 && c->error == Error::None);
                committed = true;
            }
        assert(committed);
        // A suspended UI must not silently lose accepted settings completions.
        unsigned accepted = 0;
        for (unsigned i = 0; i < 80; ++i)
        {
            const auto submitted = runtime.requestSettingsReplace(1000 + i, 1 + accepted, settings);
            if (submitted.admission == Admission::Rejected)
            {
                assert(submitted.error == Error::NoCapacity);
                break;
            }
            ++accepted;
            until([&]
                  {std::uint64_t r=0;aprs::Settings s;runtime.settings(s,r);return r==1+accepted; });
        }
        assert(accepted > 0 && accepted < 80);
        unsigned completions = 0;
        while (runtime.pollEvent(e))
            if (const auto* saved = std::get_if<aprs::SettingsCommitted>(&e.value))
            {
                assert(saved->request == 1000 + completions && saved->error == Error::None);
                ++completions;
            }
        assert(completions == accepted);
        assert(runtime.requestSettingsReplace(2000, 1 + accepted, settings).admission == Admission::Accepted);
        bool resumed = false;
        until([&]
              {while(runtime.pollEvent(e))if(const auto* saved=std::get_if<aprs::SettingsCommitted>(&e.value))if(saved->request==2000){assert(saved->error==Error::None);expected_settings_revision=saved->revision;resumed=true;}return resumed; });
        RadioLinkSettings radio;
        runtime.radioSettings(radio, revision);
        assert(!radio.enabled && !radio.peer.selected && revision == 0);
        DiscoverySnapshot discovery;
        runtime.snapshotDiscovery(discovery);
        assert(discovery.operation == 0 && !discovery.active && !discovery.complete);
        assert(runtime.scan(0, 1000).error == Error::InvalidInput);
        assert(runtime.scan(200, 1000).admission == Admission::Accepted);
        until([&]
              {radio_link::Snapshot s;runtime.snapshotRadio(s);return s.phase==Phase::Unavailable; });
        assert(runtime.peers().empty());
        until([&]
              { runtime.snapshotDiscovery(discovery); return discovery.operation == 200 && discovery.complete; });
        assert(!discovery.active && discovery.error == Error::BackendUnavailable);
        assert(runtime.scan(202, 1000).admission == Admission::Accepted);
        until([&]
              { runtime.snapshotDiscovery(discovery); return discovery.operation == 202 && discovery.complete; });
        assert(!discovery.active && discovery.error == Error::BackendUnavailable);
        assert(runtime.setSuspended(AprsSuspendSource::Maintenance, true) == Error::None);
        assert(runtime.scan(203, 1000).error == Error::Busy);
        runtime.snapshotDiscovery(discovery);
        assert(discovery.operation == 202 && discovery.complete && discovery.error == Error::BackendUnavailable);
        runtime.setSuspended(AprsSuspendSource::Maintenance, false);
        runtime.stop();
        assert(runtime.connect(201).admission == Admission::Rejected);
    }
    {
        LinuxAprsRuntime restored(directory.string());
        restored.start();
        until([&]
              {aprs::Settings s;std::uint64_t r=0;restored.settings(s,r);return r==expected_settings_revision; });
        aprs::Settings settings;
        std::uint64_t revision = 0;
        restored.settings(settings, revision);
        assert(settings.enabled && settings.local_station.callsign.size == 6 && !settings.radio_tx_permitted);
        restored.stop();
    }
    std::cout << "Worker queue/settings commit, disabled radio defaults, unavailable backend, shutdown admission and restart restoration passed (no GIO/hardware)\n";
}
