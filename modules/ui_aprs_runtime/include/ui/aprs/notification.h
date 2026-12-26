#pragma once
#include "radio_aprs/aprs_service.h"

namespace ui::aprs
{
// UI-owner thread only. New arrivals coalesce into one bounded pending notice.
// Dismissing a notice never changes the message journal or unread state.
void queue_message_notice(const ::aprs::MessageView&, std::uint16_t seconds);
void queue_report_notice(const ::aprs::ReportReceived&, std::uint16_t seconds);
void tick_message_notice();
void close_message_notice();
bool message_notice_visible();
} // namespace ui::aprs
