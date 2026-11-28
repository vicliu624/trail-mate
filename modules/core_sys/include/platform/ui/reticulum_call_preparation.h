#pragma once

#include <cstdint>
#include <limits>

namespace platform::ui::reticulum_call
{
// An operation identity, never a Link ID. No token bytes enter a session,
// transport binding or Peer::link_id. The protocol owner retains its own token.
struct PreparationToken
{
    uint64_t value = 0;
    explicit operator bool() const { return value != 0; }
};

// Protected by the call runtime mutex; it owns no key or retained pointer.
// Pending is shown as Outgoing + preparing with an EMPTY real Link ID. Hangup
// cancels this token. Incoming/configuration admission is BUSY while preparing
// or finalizing. The protocol owner explicitly cancels its own token/job before
// configuration/identity/transport retirement or shutdown, then retries admission.
// It observes current()==false and wipes private state before any later emission.
// Pending acquires no media/exclusive/F12 wake lease; real publication retains
// the existing call ownership and wake rules.
//
// Finalization requires a complete final64/67-byte LR and its real Link ID.
// claim() reserves one finalizer; after the existing external hook runs OUTSIDE
// the mutex, commit() must recheck the same token. Owner cancellation/hangup can
// win while that hook runs. A losing finalizer releases its external hook and cannot
// publish a session/UI binding. Failure/cancel for an old token never modifies a
// newer preparation or call. Tokens never wrap or get reused.
class CallPreparation
{
  public:
    PreparationToken begin()
    {
        if (active_ || sequence_ == std::numeric_limits<uint64_t>::max()) return {};
        active_ = ++sequence_;
        finalizing_ = false;
        return {active_};
    }
    bool current(PreparationToken token) const { return token.value && token.value == active_; }
    bool active() const { return active_ != 0; }
    bool claim(PreparationToken token)
    {
        if (!current(token) || finalizing_) return false;
        finalizing_ = true;
        return true;
    }
    bool commit(PreparationToken token)
    {
        if (!current(token) || !finalizing_) return false;
        invalidate();
        return true;
    }
    bool cancel(PreparationToken token)
    {
        if (!current(token)) return false;
        invalidate();
        return true;
    }
    void invalidate()
    {
        active_ = 0;
        finalizing_ = false;
    }

  private:
    uint64_t sequence_ = 0, active_ = 0;
    bool finalizing_ = false;
};
static_assert(sizeof(CallPreparation) <= 24, "Call preparation is a bounded control owner");
} // namespace platform::ui::reticulum_call
