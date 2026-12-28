/**
 * @file    buttons.h
 * @brief   V4 R8 physical button events.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-28
 * @note    All callbacks run in the board polling loop.
 */
#ifndef HELTEC_V4_R8_BUTTONS_H
#define HELTEC_V4_R8_BUTTONS_H

#include <cstdint>

namespace boards::heltec_v4_r8::buttons
{
enum class Key : uint8_t
{
    User,
    Aux
};

enum class Gesture : uint8_t
{
    Click,
    DoubleClick,
    LongPress
};

using gesture_handler_t = void (*)(Key, Gesture);
using press_filter_t = bool (*)();

/** @brief Configure the two GPIO inputs and capture both edges. */
void begin();

/**
 * @brief Process pending edges and held buttons on the UI owner thread.
 * @param[in] consume_press Return true to suppress the entire gesture, e.g. on wake.
 */
void poll(press_filter_t consume_press);

/**
 * @brief Register a target handler on the polling thread.
 * @param[in] handler Receives one event per gesture. Pass nullptr to disconnect.
 * @param[in] blocked Optional target guard, checked when a press is debounced.
 */
void set_gesture_handler(gesture_handler_t handler, press_filter_t blocked = nullptr);
} // namespace boards::heltec_v4_r8::buttons

#endif
