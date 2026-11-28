/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include "chat/domain/reticulum_announce_state.h"
#include <atomic>
#include <cstdint>

namespace chat::lxmf::runtime
{
// A one-boot fact created only after new random identity keys are durable.
// Copies cannot inherit permission to initialize missing announce history.
// The same identity owns readiness across all announce builders/carriers;
// atomic snapshots let the UI read it without entering the identity owner.
class AnnounceBootstrapPermits
{
  public:
    AnnounceBootstrapPermits() = default;
    AnnounceBootstrapPermits(const AnnounceBootstrapPermits&) noexcept {}
    AnnounceBootstrapPermits& operator=(const AnnounceBootstrapPermits& other) noexcept
    {
        if (this != &other) word_.store(0);
        return *this;
    }
    AnnounceBootstrapPermits(AnnounceBootstrapPermits&& other) noexcept : word_(other.word_.exchange(0)) {}
    AnnounceBootstrapPermits& operator=(AnnounceBootstrapPermits&& other) noexcept
    {
        if (this != &other)
        {
            word_.store(other.word_.exchange(0));
        }
        return *this;
    }
    void grant() { word_.store(0x07); } // Delivery, propagation, telephony.
    void reset() { word_.store(0); }
    bool allows(uint8_t purpose) const { return purpose < 3 && (word_.load() & (1U << purpose)); }
    void consume(uint8_t purpose) const
    {
        if (purpose < 3) word_.fetch_and(static_cast<uint16_t>(~(1U << purpose)));
    }
    void noteState(uint8_t purpose, ReticulumAnnounceState state) const
    {
        if (purpose >= 3 || state > ReticulumAnnounceState::NeedsRepair) return;
        const unsigned shift = 3 + purpose * 3;
        const auto mask = static_cast<uint16_t>(7U << shift);
        auto before = word_.load();
        while (!word_.compare_exchange_weak(before, static_cast<uint16_t>((before & ~mask) | (static_cast<uint16_t>(state) << shift))))
        {
        }
    }
    ReticulumAnnounceState state(uint8_t active_mask) const
    {
        const auto snapshot = word_.load();
        auto result = ReticulumAnnounceState::Ready;
        bool pending = !(active_mask & 7U);
        for (uint8_t purpose = 0; purpose < 3; ++purpose)
        {
            if (!(active_mask & (1U << purpose))) continue;
            const auto item = static_cast<ReticulumAnnounceState>((snapshot >> (3 + purpose * 3)) & 7U);
            pending = pending || item == ReticulumAnnounceState::Pending;
            if (item > result) result = item;
        }
        return pending && result == ReticulumAnnounceState::Ready ? ReticulumAnnounceState::Pending : result;
    }

  private:
    mutable std::atomic<uint16_t> word_{0};
};
static_assert(sizeof(AnnounceBootstrapPermits) == 2, "Announce state must fit identity padding");
} // namespace chat::lxmf::runtime
