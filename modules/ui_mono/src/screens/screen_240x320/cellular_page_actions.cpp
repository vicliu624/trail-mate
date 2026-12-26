#include "cellular_page_internal.h"

#include "ui/app_runtime.h"

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{

bool saveSettings()
{
    auto& current = state();
    if (!current.port || !current.port->saveSettings(current.settings))
    {
        if (current.port) current.port->readSettings(current.settings);
        setNotice("Could not save settings");
        return false;
    }
    setNotice("Saved");
    return true;
}

bool hasPort()
{
    if (state().port) return true;
    setNotice("Mobile service unavailable");
    return false;
}

} // namespace

void runAction(ButtonAction action)
{
    auto& current = state();
    if (pageTransitionPending()) return;
    storeFieldValues();
    switch (action)
    {
    case ButtonAction::GoRecents:
        navigateTo(Page::Recents);
        return;
    case ButtonAction::GoCallSettings:
        if (current.page == Page::Recording && current.port) current.port->stopPlayback();
        navigateTo(Page::CallSettings);
        return;
    case ButtonAction::GoSmsSettings:
        navigateTo(Page::SmsSettings);
        return;
    case ButtonAction::ClearNumber:
        editNumber(0);
        return;
    case ButtonAction::GoBlockNumber:
    case ButtonAction::ConfirmBlock:
    case ButtonAction::GoBlocked:
    case ButtonAction::Unblock:
    case ButtonAction::GoRecordings:
    case ButtonAction::OpenRecording:
    case ButtonAction::CallSender:
    case ButtonAction::TogglePlayback:
    case ButtonAction::AskDelete:
    case ButtonAction::ConfirmDelete:
    case ButtonAction::PreviousPage:
    case ButtonAction::NextPage:
        if (hasPort()) runLibraryAction(action);
        return;
    case ButtonAction::Dial:
        if (hasPort())
        {
            if (!current.phone_number[0]) setNotice("Enter a phone number");
            else setNotice(current.port->dial(current.phone_number) ? "" : "Call unavailable");
        }
        break;
    case ButtonAction::Recall:
        recall();
        break;
    case ButtonAction::GoSms:
        navigateTo(Page::Sms);
        return;
    case ButtonAction::GoInbox:
        current.selected_sequence = current.status.received_sms_count - current.selected_offset;
        navigateTo(Page::Inbox);
        return;
    case ButtonAction::MoreSms:
    case ButtonAction::ReplySms:
        runInboxAction(action);
        return;
    case ButtonAction::GoWireless:
        navigateTo(Page::Wireless);
        return;
    case ButtonAction::GoAirplane:
        navigateTo(Page::Airplane);
        return;
    case ButtonAction::ConfirmAirplane:
        if (hasPort())
            setNotice(current.port->setAirplaneMode(!current.status.airplane_mode) ? "Restarting..." : "Could not change mode");
        break;
    case ButtonAction::GoRadioSettings:
        navigateTo(Page::RadioSettings);
        return;
    case ButtonAction::GoMailSettings:
        navigateTo(Page::MailSettings);
        return;
    case ButtonAction::SaveSettings:
        saveSettings();
        break;
    case ButtonAction::ToggleCellular:
        if (current.status.airplane_mode)
        {
            setNotice("Turn off airplane mode first");
            break;
        }
        if (hasPort())
        {
            const bool saved = current.port->setCellularEnabled(!current.settings.enabled);
            current.port->readSettings(current.settings);
            setNotice(saved ? "Saved" : "Could not save settings");
        }
        break;
    case ButtonAction::ToggleData:
        if (!current.status.enabled || current.status.airplane_mode) setNotice("Enable 4G first");
        else if (hasPort())
            setNotice(current.port->setMobileData(!current.status.data_enabled) ? "Saved" : "Could not save setting");
        break;
    case ButtonAction::SyncTime:
        if (hasPort()) setNotice(current.port->syncTime() ? "" : "Connect to 4G first");
        break;
    case ButtonAction::GoVoicemail:
        navigateTo(Page::Voicemail);
        return;
    case ButtonAction::ToggleVoicemail:
        if (hasPort()) setNotice(current.port->setVoicemailEnabled(!current.status.voicemail_enabled) ? "Saved" : "Could not change voicemail");
        break;
    case ButtonAction::SetAnswerDelay:
    {
        constexpr uint8_t choices[] = {5, 10, 15, 20, 25, 30, 45, 60};
        uint8_t next = choices[0];
        for (const uint8_t seconds : choices)
        {
            if (seconds <= current.status.voicemail_delay_seconds) continue;
            next = seconds;
            break;
        }
        if (hasPort()) setNotice(current.port->setVoicemailDelay(next) ? "Saved" : "Could not save delay");
        break;
    }
    case ButtonAction::CycleAudioGain:
        current.settings.speaker_gain = (current.settings.speaker_gain + 1U) % 8U;
        current.settings.microphone_gain = (current.settings.microphone_gain + 1U) % 8U;
        saveSettings();
        break;
    case ButtonAction::CycleSmtpPort:
        current.settings.smtp_port = current.settings.smtp_port == 465 ? 587 : current.settings.smtp_port == 587 ? 25
                                                                                                                 : 465;
        saveSettings();
        break;
    case ButtonAction::CycleSmtpSecurity:
        current.settings.smtp_security = (current.settings.smtp_security + 1U) % 3U;
        saveSettings();
        break;
    case ButtonAction::SendSms:
        if (hasPort())
        {
            const bool sent = current.port->sendSms(current.sms_recipient, current.sms_body);
            current.port->readStatus(current.status);
            setNotice("%s", sent || current.status.sms_event[0] ? "" : "Message not sent");
        }
        break;
    case ButtonAction::SendEmail:
        if (hasPort())
        {
            setNotice(current.port->sendEmail(current.email_recipient, current.email_subject, current.email_body)
                          ? ""
                          : "Mail unavailable");
        }
        break;
    case ButtonAction::Back:
        // A play request can still be awaiting the modem's acknowledgement.
        if (current.page == Page::Recording && current.port) current.port->stopPlayback();
        if (!navigateBack()) ui_request_exit_to_menu();
        return;
    }
    renderStatus();
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
