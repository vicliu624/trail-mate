#pragma once

#include <memory>

namespace platform::linux_runtime::detail
{
// Owned and pumped by the APRS worker. Display blanking is not system sleep.
// Uses logind's delay inhibitor, never a block/idle inhibitor or a sleep request.
class AprsSleepMonitor
{
  public:
    AprsSleepMonitor();
    ~AprsSleepMonitor();
    AprsSleepMonitor(const AprsSleepMonitor&) = delete;
    AprsSleepMonitor& operator=(const AprsSleepMonitor&) = delete;
    void poll();
    bool preparing() const;
    bool protectedByInhibitor() const;
    // Call after transport stop and durable service/capture work have run.
    void complete(bool quiescent);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace platform::linux_runtime::detail
