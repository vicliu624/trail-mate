#pragma once

#include "platform/ui/wifi_runtime.h"
#include <cstring>

namespace platform::ui::wifi::profile_catalog
{
// Operations borrow the existing platform array. There is no second catalog,
// allocation or connection state here; index zero is the connection priority.
inline bool validConfig(const Config& profile, bool require_ssid = true)
{
    return std::memchr(profile.ssid, 0, sizeof(profile.ssid)) &&
           std::memchr(profile.password, 0, sizeof(profile.password)) &&
           (!require_ssid || profile.ssid[0]);
}

inline bool sameSsid(const Config& left, const Config& right)
{
    return std::strncmp(left.ssid, right.ssid, sizeof(left.ssid)) == 0;
}

inline bool validSet(const Config* profiles, std::size_t count, std::size_t capacity)
{
    if (capacity > kMaxSavedProfileCount || count > capacity || (count && !profiles)) return false;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (!validConfig(profiles[i])) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (sameSsid(profiles[i], profiles[j])) return false;
    }
    return true;
}

inline bool appendUnique(Config* profiles, std::size_t capacity, std::size_t& count, const Config& profile)
{
    if (!profiles || count > capacity || capacity > kMaxSavedProfileCount || !validConfig(profile)) return false;
    for (std::size_t i = 0; i < count; ++i)
        if (sameSsid(profiles[i], profile)) return false;
    if (count == capacity) return false;
    profiles[count] = profile;
    profiles[count++].enabled = true;
    return true;
}

inline bool upsertFront(Config* profiles, std::size_t capacity, std::size_t& count, const Config& profile)
{
    if (!profiles || !capacity || count > capacity || capacity > kMaxSavedProfileCount || !validConfig(profile)) return false;
    std::size_t existing = 0;
    while (existing < count && !sameSsid(profiles[existing], profile)) ++existing;
    std::size_t last = existing;
    if (existing == count)
    {
        if (count < capacity) ++count;
        last = count - 1;
    }
    // A caller may promote a borrowed profile from the same array. Keep only
    // that one small record while shifting; never stage a ten-profile array.
    static_assert(sizeof(Config) <= 100, "Wi-Fi catalog scratch must remain one small record");
    const Config selected = profile;
    for (std::size_t i = last; i > 0; --i) profiles[i] = profiles[i - 1];
    profiles[0] = selected;
    profiles[0].enabled = true;
    return true;
}

inline bool replace(Config* destination, std::size_t capacity, std::size_t& count,
                    const Config* source, std::size_t source_count)
{
    if (!destination || !validSet(source, source_count, capacity)) return false;
    for (std::size_t i = 0; i < source_count; ++i)
    {
        destination[i] = source[i];
        destination[i].enabled = true;
    }
    for (std::size_t i = source_count; i < capacity; ++i) destination[i] = {};
    count = source_count;
    return true;
}
} // namespace platform::ui::wifi::profile_catalog
