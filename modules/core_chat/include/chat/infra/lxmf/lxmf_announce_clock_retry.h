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
#include "platform/ui/reticulum_announce_clock_types.h"
#include <cstdint>

namespace chat::lxmf::runtime
{
// A deferred clock does not count as a carrier send failure. Time events may
// wake a clock waiting for provenance, but cannot flood an unavailable store.
class AnnounceClockRetry
{
  public:
    using Status = platform::ui::reticulum_announce_clock::NextStatus;
    static constexpr uint32_t kAwaitingRetryMs = 2000;
    static constexpr uint32_t kUnavailableRetryMs = 30000;
    bool waiting() const { return status_ == Status::AwaitingTime; }
    bool sourceChanged(uint32_t revision) const { return waiting() && revision != revision_; }
    bool due(uint32_t now, uint32_t revision) const
    {
        return status_ == Status::Ready || sourceChanged(revision) ||
               uint32_t(now - last_) >= (waiting() ? kAwaitingRetryMs : kUnavailableRetryMs);
    }
    void record(uint32_t now, uint32_t revision, Status status)
    {
        last_ = now;
        revision_ = revision;
        status_ = status;
    }

  private:
    uint32_t last_ = 0, revision_ = 0;
    Status status_ = Status::Ready;
};
} // namespace chat::lxmf::runtime
