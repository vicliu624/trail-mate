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
        if (!config.enabled || report.category > 6 || report.station.callsign.size > 6) return;
        for (std::size_t i = 0; i < contact_count; ++i)
            if (const auto* peer = std::get_if<communication::AprsStationId>(&contacts[i].address.value))
                if (contacts[i].ignored && peer->ssid == report.station.ssid && peer->callsign.size == report.station.callsign.size &&
                    std::equal(peer->callsign.bytes.begin(), peer->callsign.bytes.begin() + peer->callsign.size, report.station.callsign.bytes.begin())) return;
        AprsNotification notice;
        notice.is_report = true;
        notice.report = report;
        notice.popup = config.notifications.report_popup_mask & (1u << report.category);
        notice.sound = config.notifications.report_sound_mask & (1u << report.category);
        notice.wake_screen = config.notifications.wake_screen;
        notice.alert_seconds = config.notifications.alert_seconds;
        if (!notice.popup && !notice.sound) return;
        if (count_ == slots_.size())
        {
            ++dropped_;
            return;
        }
        slots_[(head_ + count_) % slots_.size()] = notice;
        ++count_;
    }
    void observe(const aprs::MessageView* messages, std::size_t count,
                 const aprs::Settings& config, const communication::ContactView* contacts,
                 std::size_t contact_count)
    {
        auto newest = seen_;
        for (std::size_t i = 0; i < count; ++i) newest = std::max(newest, messages[i].local_id);
        if (!initialized_)
        {
            seen_ = newest;
            initialized_ = true;
            return;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& message = messages[i];
            if (message.local_id <= seen_ || message.outgoing || !message.unread || message.state != aprs::MessageState::Incoming || !config.enabled) continue;
            const auto* sender = std::get_if<communication::AprsStationId>(&message.sender.value);
            if (!sender || sender->callsign.size > 6) continue;
            bool ignored = false;
            for (std::size_t c = 0; c < contact_count; ++c)
            {
                const auto* peer = std::get_if<communication::AprsStationId>(&contacts[c].address.value);
                if (peer && peer->ssid == sender->ssid && peer->callsign.size == sender->callsign.size &&
                    std::equal(sender->callsign.bytes.begin(), sender->callsign.bytes.begin() + sender->callsign.size, peer->callsign.bytes.begin()))
                    ignored = contacts[c].ignored;
            }
            if (ignored) continue;
            unsigned category = 0;
            if (const auto* group = std::get_if<communication::AprsGroupAddress>(&message.conversation.peer.value))
                category = group->addressee.size >= 3 && group->addressee.bytes[0] == 'B' && group->addressee.bytes[1] == 'L' && group->addressee.bytes[2] == 'N' ? 2 : 1;
            const auto& policy = config.notifications;
            AprsNotification notice{message,
                                    category == 0 ? policy.private_messages : category == 1 ? policy.groups
                                                                                            : policy.bulletins,
                                    bool(policy.sound_mask & (1u << category)), policy.wake_screen, policy.alert_seconds};
            if (!notice.popup && !notice.sound) continue;
            if (count_ == slots_.size())
            {
                ++dropped_;
                continue;
            }
            slots_[(head_ + count_) % slots_.size()] = notice;
            ++count_;
        }
        seen_ = newest;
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
    std::array<AprsNotification, 32> slots_{};
    std::size_t head_ = 0, count_ = 0;
    aprs::LocalMessageId seen_ = 0;
    std::uint64_t dropped_ = 0;
    bool initialized_ = false;
};
} // namespace platform::linux_runtime
