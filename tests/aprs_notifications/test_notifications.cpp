#include "platform/linux/aprs_notification.h"
#include <cassert>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif
using namespace platform::linux_runtime;
void reportPolicyTests()
{
    aprs::Settings config;
    config.enabled = true;
    config.presentation.station_category_mask = 0;
    config.presentation.destination_filter.bytes = {'T', 'E', 'S', 'T'};
    config.presentation.destination_filter.size = 4;
    config.notifications.wake_screen = true;
    config.notifications.alert_seconds = 17;
    aprs::ReportReceived report;
    report.station.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
    report.station.callsign.size = 6;
    report.station.ssid = 15;
    report.destination.bytes = {'A', 'P', 'R', 'S'};
    report.destination.size = 4;
    AprsNotification notice;
    for (unsigned category = 0; category < 7; ++category)
        for (unsigned mode = 0; mode < 4; ++mode)
        {
            AprsNotificationQueue queue;
            report.category = static_cast<std::uint8_t>(category);
            config.notifications.report_popup_mask = mode & 1 ? 1u << category : 0;
            config.notifications.report_sound_mask = mode & 2 ? 1u << category : 0;
            queue.observeReport(report, config, nullptr, 0);
            assert(queue.poll(notice) == bool(mode));
            if (mode)
            {
                assert(notice.is_report && notice.report.category == category);
                assert(notice.popup == bool(mode & 1) && notice.sound == bool(mode & 2));
                assert(notice.wake_screen && notice.alert_seconds == 17);
                assert(!queue.poll(notice));
            }
        }
    // Display filters never silently replace the independent notification policy.
    AprsNotificationQueue queue;
    config.notifications.report_popup_mask = config.notifications.report_sound_mask = 127;
    report.category = 1;
    communication::ContactView contact;
    contact.address = {communication::Protocol::Aprs, report.station};
    contact.ignored = true;
    queue.observeReport(report, config, &contact, 1);
    assert(!queue.poll(notice));
    std::get<communication::AprsStationId>(contact.address.value).ssid = 14;
    queue.observeReport(report, config, &contact, 1);
    assert(queue.poll(notice));
    auto& other = std::get<communication::AprsStationId>(contact.address.value);
    other.ssid = 15;
    other.callsign.bytes[5] = 'Y';
    queue.observeReport(report, config, &contact, 1);
    assert(queue.poll(notice));
    config.enabled = false;
    queue.observeReport(report, config, nullptr, 0);
    assert(!queue.poll(notice));
    config.enabled = true;
    for (const auto invalid : {7, 255})
    {
        report.category = static_cast<std::uint8_t>(invalid);
        queue.observeReport(report, config, nullptr, 0);
        assert(!queue.poll(notice));
    }
    for (unsigned i = 0; i < 40; ++i)
    {
        report.category = static_cast<std::uint8_t>(i % 7);
        queue.observeReport(report, config, nullptr, 0);
    }
    assert(queue.dropped() == 8);
    for (unsigned i = 0; i < 32; ++i)
    {
        assert(queue.poll(notice));
        assert(notice.report.category == i % 7);
    }
    assert(!queue.poll(notice));
}
int main()
{
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    reportPolicyTests();
    AprsNotificationQueue queue;
    aprs::Settings config;
    config.enabled = true;
    communication::AprsStationId sender;
    sender.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
    sender.callsign.size = 6;
    sender.ssid = 15;
    aprs::MessageView message;
    message.local_id = 1;
    message.sender = {communication::Protocol::Aprs, sender};
    message.conversation.peer = message.sender;
    message.state = aprs::MessageState::Incoming;
    message.unread = true;
    AprsNotification notice;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(!queue.poll(notice)); // Historical unread is not a new arrival.
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(queue.poll(notice) && notice.popup && !notice.sound && !notice.wake_screen);
    assert(notice.message.local_id == 2);
    queue.observe(&message, 1, config, nullptr, 0);
    assert(!queue.poll(notice)); // Repeated publications do not repeat alerts.
    config.notifications.private_messages = false;
    config.notifications.sound_mask = 1;
    config.notifications.wake_screen = true;
    config.notifications.alert_seconds = 12;
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(queue.poll(notice) && !notice.popup && notice.sound && notice.wake_screen && notice.alert_seconds == 12);
    communication::ContactView contact;
    contact.address = message.sender;
    contact.ignored = true;
    ++message.local_id;
    queue.observe(&message, 1, config, &contact, 1);
    assert(!queue.poll(notice));
    std::get<communication::AprsStationId>(contact.address.value).ssid = 1;
    ++message.local_id;
    queue.observe(&message, 1, config, &contact, 1);
    assert(queue.poll(notice)); // Ignore is specific to the exact callsign/SSID.
    communication::AprsGroupAddress group;
    group.addressee.bytes = {'T', 'E', 'A', 'M'};
    group.addressee.size = 4;
    message.conversation.peer = {communication::Protocol::Aprs, group};
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(!queue.poll(notice));
    config.notifications.groups = true;
    config.notifications.sound_mask = 2;
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(queue.poll(notice) && notice.popup && notice.sound);
    group.addressee.bytes = {'B', 'L', 'N', '1'};
    message.conversation.peer.value = group;
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(!queue.poll(notice));
    config.notifications.bulletins = true;
    config.notifications.sound_mask = 4;
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(queue.poll(notice) && notice.popup && notice.sound);
    config.enabled = false;
    ++message.local_id;
    queue.observe(&message, 1, config, nullptr, 0);
    assert(!queue.poll(notice));
    config.enabled = true;
    for (unsigned i = 0; i < 40; ++i)
    {
        ++message.local_id;
        queue.observe(&message, 1, config, nullptr, 0);
    }
    assert(queue.dropped() == 8);
    unsigned count = 0;
    while (queue.poll(notice)) ++count;
    assert(count == 32);
    aprs::ReportReceived report;
    report.station = sender;
    config.notifications.report_popup_mask = 0x55;
    config.notifications.report_sound_mask = 0x2a;
    for (unsigned category = 0; category < 7; ++category)
    {
        report.category = static_cast<std::uint8_t>(category);
        queue.observeReport(report, config, nullptr, 0);
        assert(queue.poll(notice) && notice.is_report);
        assert(notice.report.category == category);
        assert(notice.popup == bool(0x55 & (1u << category)));
        assert(notice.sound == bool(0x2a & (1u << category)));
    }
    contact.address = {communication::Protocol::Aprs, sender};
    queue.observeReport(report, config, &contact, 1);
    assert(!queue.poll(notice));
    config.notifications.report_popup_mask = config.notifications.report_sound_mask = 0;
    queue.observeReport(report, config, nullptr, 0);
    assert(!queue.poll(notice));
}
