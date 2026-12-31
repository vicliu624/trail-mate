/**
 * @file    button_bindings.h
 * @brief   V4 R8 target input bindings.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-28
 * @note    Installed by the target display composition.
 */
#ifndef HELTEC_V4_R8_BUTTON_BINDINGS_H
#define HELTEC_V4_R8_BUTTON_BINDINGS_H

namespace boards::heltec_v4_r8
{
/** @brief Bind physical shortcuts after LVGL initialization on the UI thread. */
void install_button_bindings();
} // namespace boards::heltec_v4_r8

#endif
