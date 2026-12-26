#pragma once

bool awaitAirCapture(LinuxAprsRuntime& runtime, const std::string& directory,
                     std::chrono::steady_clock::time_point scan_started)
{
    if (directory.empty()) return true;
    const std::filesystem::path gate(directory);
    if (!gate.is_absolute() || !std::filesystem::is_directory(gate) ||
        std::filesystem::exists(gate / "go") || std::filesystem::exists(gate / "ready"))
    {
        std::cerr << "AIR_GATE invalid private directory\n";
        return false;
    }
    std::this_thread::sleep_until(scan_started + std::chrono::milliseconds(6500));
    if (!wait([&]
              {
            Snapshot state;
            runtime.snapshotRadio(state);
            return state.phase != Phase::Scanning; },
              5))
    {
        std::cerr << "AIR_GATE scan did not quiesce\n";
        return false;
    }
    {
        std::ofstream ready(gate / "ready");
        ready << "Scan finished; waiting for RX capture\n";
        ready.close();
        if (!ready) return false;
    }
    std::cout << "AIR_GATE_READY" << std::endl;
    if (!wait([&]
              { return std::filesystem::exists(gate / "go"); },
              30))
    {
        std::cerr << "AIR_GATE capture did not release connection\n";
        return false;
    }
    std::cout << "AIR_GATE_RELEASED" << std::endl;
    return true;
}
