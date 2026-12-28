#pragma once
#include "radio_aprs/aprs_service.h"
#include <algorithm>
#include <array>

namespace platform::linux_runtime
{
struct AprsNotification
{
    aprs::MessageView message;
    bool popup = false, sound = false, wake_screen = false;
    std::uint16_t alert_seconds = 0;
    bool is_report = false;
    aprs::ReportReceived report;
};

// Worker-owned; callers provide synchronization. The journal remains the source
// of truth even if the bounded presentation queue overflows.
class AprsNotificationQueue
{
  public:
    void observeReport(const aprs::ReportReceived& report, const aprs::Settings& config,
                       const communication::ContactView* contacts, std::size_t contact_count)
    {
        if (!config.enabled || report.category > 6 || ignored(report.station, contacts, contact_count)) return;
        AprsNotification notice;
        notice.is_report = true;
        notice.report = report;
        notice.popup = config.notifications.report_popup_mask & (1u << report.category);
        notice.sound = config.notifications.report_sound_mask & (1u << report.category);
        notice.wake_screen = config.notifications.wake_screen;
        notice.alert_seconds = config.notifications.alert_seconds;
        push(notice);
    }
    // The service supplies live committed arrivals only. Reading a journal
    // page, changing settings or acknowledging a thread cannot enqueue one.
    void observe(const aprs::MessageView& message, const aprs::Settings& config,
                 const communication::ContactView* contacts, std::size_t contact_count)
    {
        if (!message.local_id || message.outgoing || message.state != aprs::MessageState::Incoming || !config.enabled) return;
        const auto* sender = std::get_if<communication::AprsStationId>(&message.sender.value);
        if (!sender || ignored(*sender, contacts, contact_count)) return;
        unsigned category = 0;
        if (const auto* group = std::get_if<communication::AprsGroupAddress>(&message.conversation.peer.value))
            category = group->addressee.size >= 3 && group->addressee.bytes[0] == 'B' && group->addressee.bytes[1] == 'L' && group->addressee.bytes[2] == 'N' ? 2 : 1;
        const auto& policy = config.notifications;
        AprsNotification notice;
        notice.popup = category == 0 ? policy.private_messages : category == 1 ? policy.groups
                                                                               : policy.bulletins;
        notice.sound = policy.sound_mask & (1u << category);
        if (!notice.popup && !notice.sound) return;
        notice.message = message;
        notice.wake_screen = policy.wake_screen;
        notice.alert_seconds = policy.alert_seconds;
        push(notice);
    }
    bool poll(AprsNotification& out)
    {
        if (!count_) return false;
        out = slots_[head_];
        head_ = (head_ + 1) % slots_.size();
        --count_;
        return true;
    }
    std::uint64_t dropped() const { return dropped_; }

  private:
    static bool ignored(const communication::AprsStationId& sender, const communication::ContactView* contacts, std::size_t count)
    {
        if (!sender.callsign.size || sender.callsign.size > sender.callsign.bytes.size()) return true;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (!contacts[i].ignored || contacts[i].address.protocol != communication::Protocol::Aprs) continue;
            const auto* peer = std::get_if<communication::AprsStationId>(&contacts[i].address.value);
            if (peer && peer->ssid == sender.ssid && peer->callsign.size == sender.callsign.size &&
                std::equal(sender.callsign.bytes.begin(), sender.callsign.bytes.begin() + sender.callsign.size, peer->callsign.bytes.begin())) return true;
        }
        return false;
    }
    void push(const AprsNotification& notice)
    {
        if (!notice.popup && !notice.sound) return;
        if (count_ == slots_.size())
        {
            ++dropped_;
            return;
        }
        slots_[(head_ + count_) % slots_.size()] = notice;
        ++count_;
    }
    std::array<AprsNotification, 32> slots_{};
    std::size_t head_ = 0, count_ = 0;
    std::uint64_t dropped_ = 0;
};
} // namespace platform::linux_runtime
