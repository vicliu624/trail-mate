#pragma once

#include "platform/ui/wifi_runtime.h"
#include <cstdio>

namespace ui::presentation_sources::wifi_settings
{
namespace port = ::platform::ui::wifi;

enum class Result
{
    Applied,
    SaveFailed,
    Rejected,
};

// Credentials belong to the selected profile. Never carry the password of
// the preceding network into a newly selected access point.
inline bool selectProfile(const char* ssid, bool enabled, port::Config& config)
{
    // The display or scan result owns ssid. Reuse the caller's output slot.
    const bool found = port::find_saved_config(ssid, config);
    if (!found)
    {
        std::snprintf(config.ssid, sizeof(config.ssid), "%s", ssid);
        config.password[0] = '\0';
    }
    config.enabled = enabled;
    return found;
}

inline bool save(const port::Config& config)
{
    return port::save_config(config);
}

inline bool setEnabled(bool enabled)
{
    // The platform owns radio leases, profile order and transition rollback.
    return port::set_user_enabled(enabled);
}

inline Result connect(port::Config& config)
{
    if (!config.ssid[0]) return Result::Rejected;
    config.enabled = true;
    if (!save(config)) return Result::SaveFailed;
    if (!port::apply_enabled(true) || !port::connect(&config)) return Result::Rejected;
    return Result::Applied;
}

inline void disconnect()
{
    port::disconnect();
}

inline bool scan(port::ScanResult* results, std::size_t capacity, std::size_t& count)
{
    count = 0;
    if (port::scan(results, capacity, count) && count <= capacity) return true;
    count = 0;
    return false;
}
} // namespace ui::presentation_sources::wifi_settings
