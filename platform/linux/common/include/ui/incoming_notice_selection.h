#pragma once

#include "app/linux_app_services.h"

namespace trailmate::linux_ui
{
// UI-thread ownership. Retain just the latest preview. Only an opaque ticket
// travels through the feedback queue, so delayed clicks cannot select a
// replacement notification or a newly created shell.
class IncomingNoticeSelection
{
  public:
    void replace(const linux_app::IncomingNotice& notice)
    {
        current_ = notice;
        static uint32_t sequence = 0;
        if (++sequence == 0) ++sequence;
        ticket_ = sequence;
        requested_ = false;
    }

    const linux_app::IncomingNotice& current() const { return current_; }
    uint32_t ticket() const { return ticket_; }
    void request(uint32_t ticket)
    {
        if (ticket && ticket == ticket_ && current_.target.isValid() && !current_.report)
            requested_ = true;
    }
    bool takeRequest()
    {
        if (!requested_) return false;
        requested_ = false;
        ticket_ = 0;
        return true;
    }

  private:
    linux_app::IncomingNotice current_;
    uint32_t ticket_ = 0;
    bool requested_ = false;
};
} // namespace trailmate::linux_ui
