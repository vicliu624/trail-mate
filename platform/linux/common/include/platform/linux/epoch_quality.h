#pragma once

#include "sys/epoch_observation.h"
#if defined(__linux__)
#include <sys/timex.h>
#endif

namespace platform::linux_runtime
{
// Read-only kernel quality query. A wall-clock value or RTC read alone does
// not establish synchronization. See Linux man-pages adjtimex(2).
inline bool observe_synchronized_epoch(uint32_t epoch_s)
{
#if defined(__linux__)
    struct timex state
    {
    }; // modes=0: query only.
    const int result = ::adjtimex(&state);
    if (result < TIME_OK || result >= TIME_ERROR ||
        (state.status & (STA_UNSYNC | STA_CLOCKERR)) || state.maxerror < 0 ||
        state.maxerror > int64_t(sys::EpochObservationClock::kToleranceSeconds) * 1000000LL ||
        state.time.tv_sec < sys::kMinimumPlausibleEpoch || uint64_t(state.time.tv_sec) > UINT32_MAX) return false;
    const uint64_t kernel_epoch = static_cast<uint64_t>(state.time.tv_sec);
    const uint64_t difference = kernel_epoch > epoch_s ? kernel_epoch - epoch_s : epoch_s - kernel_epoch;
    if (difference > sys::EpochObservationClock::kToleranceSeconds) return false;
    return sys::observe_system_epoch(sys::EpochSource::OsSynchronized, epoch_s);
#else
    (void)epoch_s;
    return false;
#endif
}
} // namespace platform::linux_runtime
