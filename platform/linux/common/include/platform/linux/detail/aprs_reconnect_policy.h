#pragma once

#include "radio_aprs/radio_packet_port.h"

namespace platform::linux_runtime::detail
{
// Worker-owned policy. A manual disconnect suppresses retries until an explicit
// connect, settings replacement or process restart. No transport work lives here.
class ReconnectPolicy
{
  public:
    void configure(bool enabled)
    {
        enabled_ = enabled;
        suppressed_ = pending_ = false;
        delay_ = 2000;
    }
    void manualDisconnect()
    {
        suppressed_ = true;
        pending_ = false;
    }
    void connecting() { suppressed_ = pending_ = false; }
    bool due(std::uint32_t now, radio_link::Phase phase, radio_link::Error error)
    {
        using namespace radio_link;
        if (!enabled_ || suppressed_) return false;
        if (error == Error::Unsupported || error == Error::UnsupportedFirmware ||
            error == Error::AuthenticationRequired || error == Error::InvalidInput ||
            error == Error::ProtocolError)
        {
            pending_ = false;
            return false;
        }
        if (phase == Phase::Receiving)
        {
            delay_ = 2000;
            pending_ = false;
            return false;
        }
        if (phase != Phase::Idle && phase != Phase::Disabled && phase != Phase::Fault && phase != Phase::Unavailable)
        {
            pending_ = false;
            return false;
        }
        if (error != Error::None && error != Error::Disconnected && error != Error::BackendUnavailable && error != Error::Busy)
        {
            pending_ = false;
            return false;
        }
        if (!pending_)
        {
            deadline_ = now + delay_;
            pending_ = true;
            return false;
        }
        if (static_cast<std::int32_t>(now - deadline_) < 0) return false;
        pending_ = false;
        delay_ = delay_ < 30000 ? delay_ * 2 : 60000;
        return true;
    }

  private:
    bool enabled_ = false, suppressed_ = false, pending_ = false;
    std::uint32_t delay_ = 2000, deadline_ = 0;
};
} // namespace platform::linux_runtime::detail
