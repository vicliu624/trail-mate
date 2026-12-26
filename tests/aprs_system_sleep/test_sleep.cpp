#include "platform/linux/aprs_runtime.h"
#include "platform/linux/detail/aprs_sleep_monitor.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

using namespace platform::linux_runtime;
using namespace radio_link;
namespace fs = std::filesystem;
void require(bool value, const char* error)
{
    if (!value) throw std::runtime_error(error);
}
template <typename Predicate>
void wait(Predicate predicate)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!predicate())
    {
        require(std::chrono::steady_clock::now() < end, "Sleep test transition timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
int main(int argc, char** argv)
{
    try
    {
        const char* address = std::getenv("DBUS_SYSTEM_BUS_ADDRESS");
        require(address && std::string(address).find("unix:path=/tmp/tm-aprs-sleep-") == 0,
                "Owned private bus required");
        require(argc == 3, "Expected mode and private directory");
        const fs::path root = argv[2];
        auto stage = [&](const char* value)
        { std::ofstream(root / value) << "ready"; };
        if (std::string(argv[1]) == "monitor")
        {
            detail::AprsSleepMonitor monitor;
            auto until = [&](auto predicate)
            { wait([&]
                   { monitor.poll(); return predicate(); }); };
            until([&]
                  { return monitor.protectedByInhibitor(); });
            stage("ready");
            until([&]
                  { return monitor.preparing(); });
            require(monitor.protectedByInhibitor(), "Delay lock absent before preparation");
            monitor.complete(false);
            require(monitor.protectedByInhibitor(), "Delay lock released before quiescence");
            stage("preparing");
            until([&]
                  { return !monitor.protectedByInhibitor(); });
            require(monitor.preparing(), "Daemon loss incorrectly resumed radio");
            stage("owner-lost");
            until([&]
                  { return monitor.protectedByInhibitor(); });
            require(monitor.preparing(), "Replacement owner failed to preserve sleep");
            stage("owner-restored");
            until([&]
                  { return fs::exists(root / "complete"); });
            monitor.complete(true);
            require(!monitor.protectedByInhibitor() && monitor.preparing(), "Quiescence did not release only the delay lock");
            stage("quiet");
            until([&]
                  { return !monitor.preparing() && monitor.protectedByInhibitor(); });
            stage("awake");
        }
        else
        {
            require(std::string(argv[1]) == "runtime", "Unknown sleep test mode");
            LinuxAprsRuntime runtime((root / "state").string());
            runtime.start();
            wait([&]
                 { aprs::Settings settings; std::uint64_t revision = 0;
                       return runtime.settings(settings, revision) == Error::None; });
            stage("ready");
            wait([&]
                 { Snapshot link; runtime.snapshotRadio(link); return link.phase == Phase::Suspended; });
            require(runtime.scan(1, 100).error == Error::Busy && runtime.connect(2).error == Error::Busy &&
                        runtime.requestBeacon(3).error == Error::Busy,
                    "Sleep did not block radio admission");
            require(runtime.setSuspended(AprsSuspendSource::SystemSleep, true) == Error::None, "Public sleep hold failed");
            stage("quiet");
            wait([&]
                 { return fs::exists(root / "resume-sent"); });
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            Snapshot link;
            runtime.snapshotRadio(link);
            require(link.phase == Phase::Suspended, "logind wake released another owner's hold");
            runtime.setSuspended(AprsSuspendSource::SystemSleep, false);
            wait([&]
                 { runtime.snapshotRadio(link); return link.phase != Phase::Suspended; });
            aprs::Settings settings;
            std::uint64_t revision = 0;
            require(runtime.settings(settings, revision) == Error::None && !settings.enabled && !settings.radio_tx_permitted,
                    "Sleep changed persisted radio permissions");
            runtime.stop();
            stage("awake");
        }
        std::cout << "PASS native logind " << argv[1] << '\n';
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
