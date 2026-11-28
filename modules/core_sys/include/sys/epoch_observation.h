#pragma once

#include "sys/clock.h"
#include "sys/epoch_observation_types.h"
#include "sys/epoch_policy.h"
#include <atomic>
#include <chrono>
#include <cstdint>

namespace sys
{
// A successful clock-setting/synchronization event supplies provenance. A
// plausible wall clock on its own cannot create an observation. The snapshot
// is bounded and uses 32-bit atomics on embedded targets.
class EpochObservationClock
{
  public:
    static constexpr uint32_t kMinimumEpoch = kMinimumPlausibleEpoch;
    static constexpr uint64_t kFreshnessMs = 5U * 60U * 1000U;
    static constexpr uint32_t kToleranceSeconds = 2;

    uint32_t revision() const { return sequence_.load() & ~1U; }

    bool observe(EpochSource source, uint32_t epoch_s, uint32_t current_epoch_s,
                 uint64_t observed_ms)
    {
        const auto kind = static_cast<uint32_t>(source);
        if (!kind || kind > static_cast<uint32_t>(EpochSource::OsSynchronized) ||
            epoch_s < kMinimumEpoch || !agrees(epoch_s, current_epoch_s)) return false;
        uint32_t sequence = sequence_.load();
        if ((sequence & 1U) ||
            !sequence_.compare_exchange_strong(sequence, sequence + 1U)) return false;
        // A single total atomic order prevents a snapshot from accepting new
        // payload fields with an old sequence on weakly ordered processors.
        epoch_s_.store(epoch_s);
        observed_low_.store(static_cast<uint32_t>(observed_ms));
        observed_high_.store(static_cast<uint32_t>(observed_ms >> 32));
        source_.store(kind);
        sequence_.store(sequence + 2U);
        return true;
    }

    bool current(uint32_t current_epoch_s, uint64_t now_ms, EpochObservation* out = nullptr) const
    {
        for (unsigned attempt = 0; attempt < 4; ++attempt)
        {
            const uint32_t before = sequence_.load();
            if (before & 1U) continue;
            EpochObservation value;
            value.epoch_s = epoch_s_.load();
            const uint32_t low = observed_low_.load();
            const uint32_t high = observed_high_.load();
            const uint32_t source = source_.load();
            value.observed_ms = (uint64_t(high) << 32) | low;
            if (sequence_.load() != before) continue;
            if (!source || source > static_cast<uint32_t>(EpochSource::OsSynchronized) ||
                now_ms < value.observed_ms || now_ms - value.observed_ms > kFreshnessMs) return false;
            const uint64_t projected = uint64_t(value.epoch_s) + (now_ms - value.observed_ms) / 1000U;
            if (projected > UINT32_MAX || !agrees(static_cast<uint32_t>(projected), current_epoch_s)) return false;
            value.source = static_cast<EpochSource>(source);
            if (out) *out = value;
            return true;
        }
        return false;
    }

  private:
    static bool agrees(uint32_t expected, uint32_t actual)
    {
        return expected > actual ? expected - actual <= kToleranceSeconds
                                 : actual - expected <= kToleranceSeconds;
    }
    std::atomic<uint32_t> sequence_{0};
    std::atomic<uint32_t> epoch_s_{0};
    std::atomic<uint32_t> observed_low_{0};
    std::atomic<uint32_t> observed_high_{0};
    std::atomic<uint32_t> source_{0};
};

inline uint64_t epoch_observation_millis()
{
    using Clock = std::chrono::steady_clock;
    static const auto start = Clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
}

inline EpochObservationClock& epoch_observation_clock()
{
    static EpochObservationClock clock;
    return clock;
}

inline bool observe_system_epoch(EpochSource source, uint32_t epoch_s)
{
    return epoch_observation_clock().observe(source, epoch_s, epoch_seconds_now(), epoch_observation_millis());
}

inline uint32_t epoch_observation_revision()
{
    return epoch_observation_clock().revision();
}

inline bool has_fresh_epoch_observation(uint32_t epoch_s, EpochObservation* out = nullptr)
{
    const uint32_t actual = epoch_seconds_now();
    const uint32_t difference = actual > epoch_s ? actual - epoch_s : epoch_s - actual;
    if (difference > EpochObservationClock::kToleranceSeconds) return false;
    return epoch_observation_clock().current(epoch_s, epoch_observation_millis(), out);
}
} // namespace sys
