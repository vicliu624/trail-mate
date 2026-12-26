#pragma once

#include "platform/ui/settings_store.h"
#include "platform/ui/wifi_profile_catalog.h"
#include <algorithm>
#include <cstdio>

namespace platform::esp::common::wifi_profiles
{
using ::platform::ui::wifi::Config;
namespace catalog = ::platform::ui::wifi::profile_catalog;
namespace store = ::platform::ui::settings_store;
constexpr const char* kNamespace = "settings";
constexpr const char* kCount = "wifi_prof_count";

inline void key(char* out, std::size_t capacity, const char* field, std::size_t index)
{
    std::snprintf(out, capacity, "wifi_%s_%u", field, static_cast<unsigned>(index));
}

inline bool persistSlots(const Config* profiles, std::size_t count, std::size_t capacity)
{
    if (!catalog::validSet(profiles, count, capacity)) return false;
    for (std::size_t i = 0; i < capacity; ++i)
    {
        char ssid_key[24], password_key[24];
        key(ssid_key, sizeof(ssid_key), "ssid", i);
        key(password_key, sizeof(password_key), "password", i);
        if (!store::put_string(kNamespace, ssid_key, i < count ? profiles[i].ssid : "") ||
            !store::put_string(kNamespace, password_key, i < count ? profiles[i].password : "")) return false;
    }
    // ESP multi-key writes publish the count last. Its SD working projection
    // remains the recovery authority after partial writes; this is not an atomic batch.
    store::put_int(kNamespace, kCount, static_cast<int>(count));
    return store::get_int(kNamespace, kCount, -1) == static_cast<int>(count);
}

inline bool readProfile(std::size_t index, Config& profile)
{
    profile = {};
    profile.enabled = true;
    char ssid_key[24], password_key[24];
    key(ssid_key, sizeof(ssid_key), "ssid", index);
    key(password_key, sizeof(password_key), "password", index);
    if (!store::get_string_into(kNamespace, ssid_key, profile.ssid, sizeof(profile.ssid), nullptr) || !profile.ssid[0]) return false;
    if (!store::get_string_into(kNamespace, password_key, profile.password, sizeof(profile.password), nullptr))
    {
        char legacy_key[24];
        key(legacy_key, sizeof(legacy_key), "pass", index);
        if (store::get_string_into(kNamespace, legacy_key, profile.password, sizeof(profile.password), nullptr))
        {
            const bool migrated = store::put_string(kNamespace, password_key, profile.password);
            const char* keys[] = {legacy_key};
            if (migrated) store::remove_keys(kNamespace, keys, 1);
        }
    }
    return true;
}

// Runtime boot recovery intentionally differs from strict export admission:
// inspect surviving slots when the legacy count is absent and retain first priority.
template <typename ReadProfile>
inline bool loadRuntimeProfiles(Config& primary, Config* profiles, std::size_t capacity,
                                std::size_t& count, ReadProfile read_profile)
{
    primary = {};
    primary.enabled = store::get_bool(kNamespace, "wifi_enabled", false);
    (void)store::get_string_into(kNamespace, "wifi_ssid", primary.ssid, sizeof(primary.ssid), nullptr);
    (void)store::get_string_into(kNamespace, "wifi_password", primary.password, sizeof(primary.password), nullptr);
    const bool had_primary = primary.ssid[0] != 0;
    for (std::size_t i = 0; i < capacity; ++i) profiles[i] = {};
    count = 0;
    const int stored_count = std::clamp(store::get_int(kNamespace, kCount, 0), 0, static_cast<int>(capacity));
    const auto slots = stored_count ? static_cast<std::size_t>(stored_count) : capacity;
    std::size_t loaded = 0;
    for (std::size_t i = 0; i < slots; ++i)
    {
        Config profile;
        if (read_profile(i, profile))
        {
            (void)catalog::appendUnique(profiles, capacity, count, profile);
            ++loaded;
        }
    }
    (void)catalog::appendUnique(profiles, capacity, count, primary);
    if (!had_primary && count)
    {
        std::memcpy(primary.ssid, profiles[0].ssid, sizeof(primary.ssid));
        std::memcpy(primary.password, profiles[0].password, sizeof(primary.password));
    }
    return stored_count == 0 && loaded > 0;
}

inline bool persistPrimary(const Config& primary)
{
    const bool ssid_ok = store::put_string(kNamespace, "wifi_ssid", primary.ssid);
    const bool password_ok = store::put_string(kNamespace, "wifi_password", primary.password);
    store::put_bool(kNamespace, "wifi_enabled", primary.enabled);
    const bool enabled_ok = store::get_bool(kNamespace, "wifi_enabled", !primary.enabled) == primary.enabled;
    return ssid_ok && password_ok && enabled_ok;
}
} // namespace platform::esp::common::wifi_profiles
