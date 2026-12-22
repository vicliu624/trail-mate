#include "cellular_page_internal.h"

#include <cstring>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{
const char* signalText(const CellularStatus& status)
{
    if (status.airplane_mode) return "Airplane";
    if (!status.supported) return "Unavailable";
    if (!status.enabled) return "4G off";
    if (!status.modem_ready) return std::strcmp(status.service_state, "FAULT") == 0 ? "4G error" : "Starting";
    if (!status.sim_ready) return "SIM waiting";
    if (!status.network_registered) return "No service";
    return status.ims_registered ? "4G  VoLTE" : "4G";
}
} // namespace

void footerHint()
{
    auto& current = state();
    setText(current.page_label, current.editing_field ? "Editing" : signalText(current.status));
}

void renderStatus()
{
    auto& current = state();
    if (current.port) current.port->readStatus(current.status);
    footerHint();
    switch (current.page)
    {
    case Page::Phone:
        renderPhoneStatus();
        break;
    case Page::CallSettings:
        renderCallSettingsStatus();
        break;
    case Page::SmsSettings:
        break;
    case Page::Recents:
        renderRecentsStatus();
        break;
    case Page::BlockNumber:
    case Page::Blocked:
    case Page::Recordings:
    case Page::Recording:
    case Page::DeleteRecording:
        renderLibraryStatus();
        break;
    case Page::Messages:
        renderMessagesStatus();
        break;
    case Page::Sms:
        renderSmsStatus();
        break;
    case Page::Inbox:
        renderInboxStatus();
        break;
    case Page::Email:
        renderEmailStatus();
        break;
    case Page::Wireless:
        renderWirelessStatus();
        break;
    case Page::Voicemail:
        renderVoicemailStatus();
        break;
    case Page::Airplane:
        break;
    case Page::RadioSettings:
        renderRadioSettingsStatus();
        break;
    case Page::MailSettings:
        renderMailSettingsStatus();
        break;
    }
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
