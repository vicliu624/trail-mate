#pragma once

#include "lvgl.h"
#include <new>

namespace ui::support
{
// LVGL emits KEY first and CLICKED on release. Moving focus on the KEY
// would deliver that same release to a different button. Synthetic key
// dispatch without an input device still needs explicit activation.
inline bool enter_generates_click()
{
    auto* input = lv_indev_get_act();
    if (!input) return false;
    const auto type = lv_indev_get_type(input);
    return type == LV_INDEV_TYPE_KEYPAD || type == LV_INDEV_TYPE_ENCODER;
}

// Called on the LVGL thread. A successful enqueue runs on a later timer
// pass. Until then the caller owns the payload and no callback can consume it.
template <class Payload>
inline void queue_chat_action(lv_async_cb_t callback, Payload* payload)
{
    if (lv_async_call(callback, payload) == LV_RESULT_OK)
        ++payload->guard->pending_async;
    else
        delete payload;
}

template <class Guard>
inline void release_chat_guard(Guard* guard)
{
    if (guard && guard->pending_async > 0 && --guard->pending_async == 0 && !guard->alive)
        delete guard;
}

// Once detached, only outstanding callbacks own the guard. The last one
// releases it even when its own action caused the screen to be destroyed.
template <class Guard>
inline void detach_chat_guard(Guard*& owner)
{
    auto* guard = owner;
    owner = nullptr;
    if (!guard) return;
    guard->alive = false;
    if (!guard->pending_async) delete guard;
}
} // namespace ui::support
