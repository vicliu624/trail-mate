#pragma once

#include "platform/linux/aprs_runtime.h"
#include <chrono>
#include <thread>

namespace platform::linux_runtime::detail
{
// UI-side configuration transactions are serialized by their existing mutation
// gates. Only those transactions own the Maintenance source. No settings change
// or storage commit is performed by this guard.
class AprsMaintenanceLease
{
  public:
    explicit AprsMaintenanceLease(std::shared_ptr<LinuxAprsRuntime> runtime,
                                  std::chrono::milliseconds timeout = std::chrono::milliseconds(6000))
        : runtime_(std::move(runtime))
    {
        if (!runtime_)
        {
            ready_ = true;
            return;
        }
        if (runtime_->setSuspended(AprsSuspendSource::Maintenance, true) != radio_link::Error::None) return;
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        do
        {
            radio_link::Snapshot state;
            runtime_->snapshotRadio(state);
            // A store-open fault before any radio session is also quiescent;
            // repair/reset must remain possible for that failure state.
            if (state.phase == radio_link::Phase::Suspended ||
                (state.phase == radio_link::Phase::Fault && !state.session))
            {
                ready_ = true;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        } while (std::chrono::steady_clock::now() < deadline);
    }
    ~AprsMaintenanceLease()
    {
        if (runtime_ && !retained_) runtime_->setSuspended(AprsSuspendSource::Maintenance, false);
    }
    explicit operator bool() const { return ready_; }
    void retainUntilShutdown()
    {
        if (ready_) retained_ = true;
    }
    AprsMaintenanceLease(const AprsMaintenanceLease&) = delete;
    AprsMaintenanceLease& operator=(const AprsMaintenanceLease&) = delete;

  private:
    std::shared_ptr<LinuxAprsRuntime> runtime_;
    bool ready_ = false, retained_ = false;
};
} // namespace platform::linux_runtime::detail
