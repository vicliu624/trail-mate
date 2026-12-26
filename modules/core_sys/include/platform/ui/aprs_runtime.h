#pragma once

// Radio/APRS product composition is Linux-only. Shared ESP pages must not
// acquire a dependency on the optional contracts or expose these entrypoints.
#if defined(TRAIL_MATE_LINUX_APRS)
#include "radio_aprs/aprs_service.h"

namespace platform::ui::aprs
{
class IRadioControl
{
  public:
    virtual ~IRadioControl() = default;
    virtual void snapshot(radio_link::Snapshot&) const = 0;
    virtual void settings(radio_link::RadioLinkSettings&, std::uint64_t&) const = 0;
    virtual radio_link::SubmitResult replaceSettings(radio_link::RequestId, std::uint64_t, const radio_link::RadioLinkSettings&) = 0;
    virtual radio_link::SubmitResult scan(radio_link::RequestId, std::uint32_t) = 0;
    virtual void discoverySnapshot(radio_link::DiscoverySnapshot&) const = 0;
    virtual std::size_t peers(radio_link::PeerObservation*, std::size_t) const = 0;
    virtual radio_link::SubmitResult connect(radio_link::RequestId) = 0;
    virtual radio_link::SubmitResult disconnect(radio_link::RequestId) = 0;
    virtual void diagnosticPath(communication::Text<256>&) const = 0;
};
bool available();
::aprs::IAprsService* service();
IRadioControl* radio();
using NotificationPresenter = void (*)(const ::aprs::MessageView&, std::uint16_t);
void setNotificationPresenter(NotificationPresenter);
void presentNotification(const ::aprs::MessageView&, std::uint16_t);
using ReportPresenter = void (*)(const ::aprs::ReportReceived&, std::uint16_t);
void setReportPresenter(ReportPresenter);
void presentReport(const ::aprs::ReportReceived&, std::uint16_t);
} // namespace platform::ui::aprs
#else
namespace platform::ui::aprs
{
inline bool available() { return false; }
} // namespace platform::ui::aprs
#endif
