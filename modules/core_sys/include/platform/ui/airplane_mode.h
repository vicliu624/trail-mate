#pragma once

#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
#include "platform/ui/settings_store.h"
#include <atomic>
#endif

namespace platform::ui::airplane_mode
{
#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)
// Board power and wireless services must see the same policy from the first
// GPIO write. A mode change takes effect on restart, before SD config import.
// Keep this device switch independent of imported per-radio preferences.
inline bool active()
{
    static const bool at_boot = settings_store::get_bool("settings", "airplane_mode", false);
    return at_boot;
}

inline std::atomic<bool> restart_pending{false};

inline bool pending()
{
    return restart_pending.load();
}

inline bool radios_blocked()
{
    return active() || pending();
}

inline bool request(bool enabled)
{
    if (pending()) return false;
    if (enabled == active()) return true;
    settings_store::put_bool("settings", "airplane_mode", enabled);
    if (settings_store::get_bool("settings", "airplane_mode", !enabled) != enabled) return false;
    restart_pending.store(true);
    return true;
}
#else
inline constexpr bool active()
{
    return false;
}
#endif
} // namespace platform::ui::airplane_mode
