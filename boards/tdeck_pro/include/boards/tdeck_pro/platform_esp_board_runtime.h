#pragma once

#include "boards/tdeck_pro/tdeck_pro_board.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/ui/airplane_mode.h"
#include "ui/LV_Helper.h"

namespace platform::esp::boards::detail
{

inline void initializeBoard(bool waking_from_sleep)
{
    (void)waking_from_sleep;
    ::boards::tdeck_pro::instance.begin(NO_HW_SD);
}

// T-LoRa uses the staged display-first contract. Keep the existing T-Deck Pro
// bootstrap intact until its board class exposes the same split entry points.
inline void initializeBoardDisplayHardware(bool waking_from_sleep)
{
    initializeBoard(waking_from_sleep);
}

inline void initializeBoardServices(bool waking_from_sleep)
{
    (void)waking_from_sleep;
}

inline void initializeDisplay()
{
    beginLvglHelper(static_cast<LilyGo_Display&>(::boards::tdeck_pro::instance));
}

inline bool initializeStorage()
{
    return ::boards::tdeck_pro::instance.ensureSDReady();
}

inline bool tryResolveAppContextInitHandles(AppContextInitHandles* out_handles)
{
    if (!out_handles)
    {
        return false;
    }
    *out_handles = resolveAppContextInitHandles();
    return true;
}

inline AppContextInitHandles resolveAppContextInitHandles()
{
    // A null LoRa handle keeps local chat storage and the UI available while
    // skipping the mesh backend, background radio tasks and first broadcast.
    auto* hardware = &::boards::tdeck_pro::instance;
    return {&::boards::tdeck_pro::board, ::platform::ui::airplane_mode::active() ? nullptr : hardware, hardware, hardware};
}

} // namespace platform::esp::boards::detail
