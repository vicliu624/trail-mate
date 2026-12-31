/**
 * @file    buttons.cpp
 * @brief   Timestamp and debounce V4 R8 USER and auxiliary button edges.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-28
 * @note    GPIO interrupts only capture samples. No UI or timer task is created.
 */
#include "boards/heltec_v4_r8/buttons.h"

#include "pins_arduino.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace boards::heltec_v4_r8::buttons
{
namespace
{
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kDoubleClickMs = 350;
constexpr uint32_t kWakeGuardMs = 500;
constexpr uint32_t kLongPressMs = 1000;
constexpr size_t kQueueDepth = 16;

struct Button
{
    Key key;
    gpio_num_t pin;
    int active;
    bool candidate = false;
    bool stable = false;
    bool consumed = false;
    bool pending_click = false;
    uint32_t released_ms = 0;
    uint32_t changed_ms = 0;
    uint32_t down_ms = 0;
};

struct Edge
{
    Button* button;
    uint32_t time_ms;
    bool pressed;
};

static Button s_buttons[] =
    {
        {Key::User, static_cast<gpio_num_t>(USER_BUTTON_PIN), USER_BUTTON_ACTIVE},
        {Key::Aux, static_cast<gpio_num_t>(AUX_BUTTON_PIN), AUX_BUTTON_ACTIVE},
};
static StaticQueue_t s_queue_storage{};
static uint8_t s_edges[kQueueDepth * sizeof(Edge)]{};
static QueueHandle_t s_queue = nullptr;
static gesture_handler_t s_handler = nullptr;
static press_filter_t s_blocked_at_press = nullptr;
static bool s_blocked = false;
static bool s_wake_guard = false;
static uint32_t s_guard_start_ms = 0;

/** @brief Capture a GPIO transition without waiting for the UI loop. */
static void ARDUINO_ISR_ATTR capture_edge(void* arg)
{
    auto* button = static_cast<Button*>(arg);
    const Edge edge{button, millis(), gpio_get_level(button->pin) == button->active};
    // Drop the newest edge on overflow. Polling discards a saturated batch.
    (void)xQueueSendFromISR(s_queue, &edge, nullptr);
}

/** @brief Cancel both partial gestures until both buttons have settled up. */
static void block_gestures()
{
    s_blocked = true;
    for (auto& button : s_buttons)
    {
        button.pending_click = false;
        button.consumed = true;
    }
}

/** @brief Deliver gestures only from the polling thread. */
static void emit(Button& button, Gesture gesture)
{
    button.pending_click = false;
    if (s_handler != nullptr)
    {
        s_handler(button.key, gesture);
    }
}

/** @brief Use the raw release time so debounce never stretches a 999 ms tap. */
static void release(Button& button)
{
    if (button.consumed)
    {
        return;
    }
    if (button.changed_ms - button.down_ms >= kLongPressMs)
    {
        emit(button, Gesture::LongPress);
    }
    else if (button.pending_click)
    {
        emit(button, Gesture::DoubleClick);
    }
    else
    {
        button.pending_click = true;
        button.released_ms = button.changed_ms;
    }
}

/** @brief Apply a debounced transition. A wake press consumes the whole sequence. */
static void transition(Button& button, press_filter_t consume_press)
{
    button.stable = button.candidate;
    if (!button.stable)
    {
        release(button);
        return;
    }

    button.down_ms = button.changed_ms;
    button.consumed = s_blocked || s_wake_guard;
    if (consume_press != nullptr && consume_press())
    {
        s_wake_guard = true;
        block_gestures();
    }
    else if (!button.consumed && s_blocked_at_press && s_blocked_at_press())
    {
        block_gestures();
    }
}

/** @brief Advance both inputs together before replaying the next timestamped edge. */
static void advance(uint32_t now, press_filter_t consume_press)
{
    bool idle = true;
    for (auto& button : s_buttons)
    {
        if (button.candidate != button.stable && now - button.changed_ms >= kDebounceMs)
        {
            transition(button, consume_press);
        }
        idle = idle && !button.candidate && !button.stable;
        if (button.stable && button.candidate && !button.consumed &&
            now - button.down_ms >= kLongPressMs)
        {
            button.consumed = true;
            emit(button, Gesture::LongPress);
        }
        if (!button.stable && !button.candidate && button.pending_click &&
            now - button.released_ms > kDoubleClickMs)
        {
            emit(button, Gesture::Click);
        }
    }
    if (idle && s_blocked)
    {
        s_blocked = false;
    }
    if (idle && s_wake_guard && now - s_guard_start_ms >= kWakeGuardMs)
    {
        s_wake_guard = false;
    }
}

/** @brief Raw overlap cancels shortcuts even before the second debounce completes. */
static void sample(Button& button, bool pressed, uint32_t now)
{
    if (pressed == button.candidate)
    {
        return;
    }
    button.candidate = pressed;
    button.changed_ms = now;
    if (!pressed && s_blocked && s_wake_guard)
    {
        // Measure protection from the physical release, even after a delayed poll.
        s_guard_start_ms = now;
    }
    if (s_buttons[0].candidate && s_buttons[1].candidate)
    {
        block_gestures();
    }
}
} // namespace

void begin()
{
    if (s_queue != nullptr)
    {
        return;
    }
    s_queue = xQueueCreateStatic(kQueueDepth, sizeof(Edge), s_edges, &s_queue_storage);
    for (auto& button : s_buttons)
    {
        pinMode(button.pin, INPUT_PULLUP);
        button.stable = gpio_get_level(button.pin) == button.active;
        button.candidate = button.stable;
        // A key held across reset or deep sleep must be released before use.
        button.consumed = true;
        if (s_queue != nullptr)
        {
            attachInterruptArg(button.pin, capture_edge, &button, CHANGE);
        }
    }
}

void poll(press_filter_t consume_press)
{
    Edge edge{};
    if (s_queue != nullptr && uxQueueMessagesWaiting(s_queue) == kQueueDepth)
    {
        // Lost edges could turn a short press into a long press.
        block_gestures();
        xQueueReset(s_queue);
    }
    for (size_t i = 0; s_queue != nullptr && i < kQueueDepth; ++i)
    {
        if (xQueueReceive(s_queue, &edge, 0) != pdTRUE)
        {
            break;
        }
        advance(edge.time_ms, consume_press);
        sample(*edge.button, edge.pressed, edge.time_ms);
    }

    // Do not advance time past edges still in the queue.
    const uint32_t now = millis();
    for (auto& button : s_buttons)
    {
        const bool pressed = gpio_get_level(button.pin) == button.active;
        if (s_queue != nullptr && uxQueueMessagesWaiting(s_queue) != 0)
        {
            return;
        }
        sample(button, pressed, now);
    }
    advance(now, consume_press);
}

void set_gesture_handler(gesture_handler_t handler, press_filter_t blocked)
{
    s_handler = handler;
    s_blocked_at_press = blocked;
}
} // namespace boards::heltec_v4_r8::buttons
