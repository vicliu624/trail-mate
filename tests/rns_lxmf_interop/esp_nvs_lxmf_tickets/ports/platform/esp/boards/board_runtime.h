#pragma once
#include <atomic>
namespace platform::esp::boards
{
inline std::atomic<bool> port_display_gate{false};
struct StorageCapabilities
{
    bool requiresDisplayTransactionGate() const { return true; }
};
inline StorageCapabilities storageCapabilities() { return {}; }
inline bool storageStartupGateSatisfied() { return port_display_gate; }
} // namespace platform::esp::boards
