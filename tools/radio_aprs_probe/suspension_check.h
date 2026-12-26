#pragma once

// Included inside the diagnostic tool's helper namespace. Never a product API.
bool suspensionCheck(LinuxAprsRuntime& runtime)
{
    auto phase = [&](Phase expected)
    {
        return wait([&]
                    { Snapshot s; runtime.snapshotRadio(s); return s.phase == expected; },
                    8);
    };
    auto hold = [&]()
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2600);
        while (std::chrono::steady_clock::now() < until)
        {
            Snapshot s;
            runtime.snapshotRadio(s);
            if (s.phase != Phase::Suspended || s.tx_permitted) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return true;
    };
    runtime.setSuspended(AprsSuspendSource::Maintenance, true);
    runtime.setSuspended(AprsSuspendSource::Realtime, true);
    if (!phase(Phase::Suspended)) return false;
    if (runtime.connect(501).error != Error::Busy || runtime.scan(502, 100).error != Error::Busy ||
        runtime.requestBeacon(503).error != Error::Busy) return false;
    runtime.setSuspended(AprsSuspendSource::Maintenance, false);
    if (!hold()) return false;
    runtime.setSuspended(AprsSuspendSource::Realtime, false);
    if (!phase(Phase::Receiving)) return false;
    if (!wait([&]
              { Snapshot s; runtime.snapshotRadio(s); return s.rx_frames >= 4; },
              8)) return false;
    std::cout << "SUSPENSION resumed_rx=4 independent_owners=1 busy_admission=1" << std::endl;

    runtime.setSuspended(AprsSuspendSource::Maintenance, true);
    if (!phase(Phase::Suspended)) return false;
    if (runtime.disconnect(504).admission == Admission::Rejected) return false;
    // FIFO settings completion is a barrier proving Disconnect was processed.
    ::aprs::Settings config;
    std::uint64_t revision = 0;
    runtime.settings(config, revision);
    if (runtime.requestSettingsReplace(505, revision, config).admission == Admission::Rejected || !committed(runtime, 505)) return false;
    runtime.setSuspended(AprsSuspendSource::Maintenance, false);
    if (!wait([&]
              { Snapshot s; runtime.snapshotRadio(s); return s.phase == Phase::Disabled || s.phase == Phase::Idle; },
              8)) return false;
    const auto quiet = std::chrono::steady_clock::now() + std::chrono::milliseconds(2600);
    while (std::chrono::steady_clock::now() < quiet)
    {
        Snapshot s;
        runtime.snapshotRadio(s);
        if (s.phase != Phase::Disabled && s.phase != Phase::Idle) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (runtime.connect(506).admission == Admission::Rejected || !phase(Phase::Receiving)) return false;
    if (!wait([&]
              { Snapshot s; runtime.snapshotRadio(s); return s.rx_frames >= 6; },
              8)) return false;
    std::cout << "SUSPENSION manual_disconnect_preserved=1 explicit_reconnect_rx=6" << std::endl;
    return true;
}
