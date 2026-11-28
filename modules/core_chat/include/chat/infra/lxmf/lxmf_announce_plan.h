/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace chat::lxmf::runtime
{
// A cycle advertises each purpose once per concrete carrier connection.
// Offline carriers consume no attempts. Failed ready carriers get at most
// three attempts, then wait for a reconnect, explicit request or new cycle.
class AnnouncePlan
{
  public:
    static constexpr std::size_t kMaxTargets = 11; // LoRa, six Auto peers, four TCP slots.
    static constexpr uint8_t kPurposeCount = 3;
    static constexpr uint8_t kMaxAttempts = 3;
    static constexpr uint32_t kUnavailableRetryMs = 30000;

    void reset()
    {
        targets_ = {};
        active_ = false;
    }
    void beginCycle()
    {
        targets_ = {};
        active_ = true;
    }
    bool active() const { return active_; }
    bool due(uint32_t now, uint8_t interface_id, uint32_t generation,
             uint8_t purpose, uint32_t retry_delay_ms)
    {
        if (!active_ || !interface_id || !generation || purpose >= kPurposeCount) return false;
        Target* target = find(interface_id, generation);
        if (!target) return false;
        const uint8_t bit = static_cast<uint8_t>(1U << purpose);
        const uint32_t delay = (target->unavailable & bit) && retry_delay_ms < kUnavailableRetryMs
                                   ? kUnavailableRetryMs
                                   : retry_delay_ms;
        return !(target->completed & bit) && target->attempts[purpose] < kMaxAttempts &&
               (!(target->touched & bit) || uint32_t(now - target->last_attempt[purpose]) >= delay);
    }
    void record(uint32_t now, uint8_t interface_id, uint32_t generation,
                uint8_t purpose, bool sent)
    {
        if (!active_ || !interface_id || !generation || purpose >= kPurposeCount) return;
        Target* target = find(interface_id, generation);
        if (!target) return;
        if (target->attempts[purpose] < kMaxAttempts) ++target->attempts[purpose];
        target->last_attempt[purpose] = now;
        const uint8_t bit = static_cast<uint8_t>(1U << purpose);
        target->touched |= bit;
        target->waiting_clock &= static_cast<uint8_t>(~bit);
        target->unavailable &= static_cast<uint8_t>(~bit);
        if (sent) target->completed |= static_cast<uint8_t>(1U << purpose);
    }
    void defer(uint32_t now, uint8_t interface_id, uint32_t generation,
               uint8_t purpose, bool awaiting_time)
    {
        if (!active_ || !interface_id || !generation || purpose >= kPurposeCount) return;
        Target* target = find(interface_id, generation);
        if (!target) return;
        const uint8_t bit = static_cast<uint8_t>(1U << purpose);
        target->touched |= bit;
        target->last_attempt[purpose] = now;
        if (awaiting_time)
        {
            target->waiting_clock |= bit;
            target->unavailable &= static_cast<uint8_t>(~bit);
        }
        else
        {
            target->unavailable |= bit;
            target->waiting_clock &= static_cast<uint8_t>(~bit);
        }
    }
    void resumeClockDeferred()
    {
        for (auto& target : targets_)
        {
            target.touched &= static_cast<uint8_t>(~target.waiting_clock);
            target.waiting_clock = 0;
        }
    }

  private:
    struct Target
    {
        uint32_t generation = 0;
        std::array<uint32_t, kPurposeCount> last_attempt{};
        std::array<uint8_t, kPurposeCount> attempts{};
        uint8_t interface_id = 0;
        uint8_t completed = 0;
        uint8_t touched = 0;
        uint8_t waiting_clock = 0;
        uint8_t unavailable = 0;
    };
    static_assert(sizeof(Target) == 24, "Announce deferral must use existing target padding");
    std::array<Target, kMaxTargets> targets_{};
    bool active_ = false;
    Target* find(uint8_t interface_id, uint32_t generation)
    {
        Target* empty = nullptr;
        for (auto& target : targets_)
        {
            if (target.interface_id == interface_id)
            {
                if (target.generation != generation)
                {
                    target = {};
                    target.interface_id = interface_id;
                    target.generation = generation;
                }
                return &target;
            }
            if (!target.interface_id && !empty) empty = &target;
        }
        if (empty)
        {
            empty->interface_id = interface_id;
            empty->generation = generation;
        }
        return empty;
    }
};
} // namespace chat::lxmf::runtime
