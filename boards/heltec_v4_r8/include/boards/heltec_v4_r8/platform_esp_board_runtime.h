/**
 * @file    platform_esp_board_runtime.h
 * @brief   ESP application bindings for Heltec V4 R8 TFT.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-08
 * @note    Keeps Heltec startup wiring in the board package.
 */

#pragma once

#include "boards/heltec_v4_r8/heltec_v4_r8_board.h"
#include "boards/heltec_v4_r8/button_bindings.h"
#include "platform/esp/boards/board_runtime.h"
#include "ui/LV_Helper.h"

namespace platform::esp::boards::detail
{

inline void initializeBoard(bool waking_from_sleep)
{
    ::boards::heltec_v4_r8::HeltecV4R8Board::instance().begin();
    if (waking_from_sleep)
    {
        ::boards::heltec_v4_r8::HeltecV4R8Board::instance().wakeUp();
    }
}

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
    beginLvglHelper(static_cast<LilyGo_Display&>(
        ::boards::heltec_v4_r8::HeltecV4R8Board::instance()));
    ::boards::heltec_v4_r8::install_button_bindings();
}

inline bool initializeStorage()
{
    return ::boards::heltec_v4_r8::HeltecV4R8Board::instance().ensureSDReady();
}

inline bool tryResolveAppContextInitHandles(AppContextInitHandles* out_handles)
{
    if (out_handles == nullptr)
    {
        return false;
    }
    *out_handles = resolveAppContextInitHandles();
    return true;
}

inline AppContextInitHandles resolveAppContextInitHandles()
{
    auto& instance = ::boards::heltec_v4_r8::HeltecV4R8Board::instance();
    return {&instance, &instance, &instance, nullptr};
}

} // namespace platform::esp::boards::detail
