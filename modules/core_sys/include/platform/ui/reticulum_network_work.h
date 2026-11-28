#pragma once

#include "platform/ui/screen_runtime.h"
#include <cstdint>
#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#else
#include <mutex>
#endif

namespace platform::ui::reticulum_network_work
{
// One bounded computation hint for the installed Reticulum service. It owns
// neither a call admission nor crypto state. The mesh task alone applies the
// balanced screen lease; owners only publish their original job deadline.
struct State
{
#if defined(ESP_PLATFORM)
    portMUX_TYPE mutex = portMUX_INITIALIZER_UNLOCKED;
#else
    std::mutex mutex;
#endif
    const void* owner = nullptr;
    uint32_t deadline = 0;
    bool applied = false;
};
inline State state;
static_assert(sizeof(State) <= 64, "network computation wake budget");
struct Lock
{
    Lock()
    {
#if defined(ESP_PLATFORM)
        portENTER_CRITICAL(&state.mutex);
#else
        state.mutex.lock();
#endif
    }
    ~Lock()
    {
#if defined(ESP_PLATFORM)
        portEXIT_CRITICAL(&state.mutex);
#else
        state.mutex.unlock();
#endif
    }
};
inline bool live(uint32_t now)
{
    return state.owner && static_cast<int32_t>(state.deadline - now) > 0;
}
inline bool publish(const void* owner, uint32_t deadline, uint32_t now)
{
    const uint32_t remaining = deadline - now;
    if (!owner || !remaining || remaining > 15000) return false;
    Lock lock;
    if (live(now) && state.owner != owner) return false;
    state.owner = owner;
    state.deadline = deadline;
    return true;
}
inline void cancel(const void* owner)
{
    Lock lock;
    if (state.owner == owner) state.owner = nullptr;
}
// Call only from AppTasks::meshTask, including its paused branch. No callback
// runs inside the state critical section. Expiry releases even an orphan hint.
inline bool service(uint32_t now)
{
    bool active;
    {
        Lock lock;
        active = live(now);
        if (!active) state.owner = nullptr;
    }
    if (active != state.applied)
    {
        state.applied = active;
        if (active) screen::disable_sleep();
        else screen::enable_sleep();
    }
    return active;
}
} // namespace platform::ui::reticulum_network_work
