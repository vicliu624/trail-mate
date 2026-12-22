#include "cellular_page_internal.h"

#include <cstdio>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{

namespace
{
void selectionBar()
{
    bottom_controls::add(state().bar, bottom_controls::Slot::Primary, "Select", [](lv_event_t*)
                         {
        auto* selected = app_g ? lv_group_get_focused(app_g) : nullptr;
        if (selected && lv_obj_get_parent(selected) == state().root)
            lv_obj_send_event(selected, LV_EVENT_CLICKED, nullptr); });
    addSoftkey("Back", ButtonAction::Back);
}
} // namespace

void buildWirelessPage()
{
    lineAt(0, 32);
    rule(51);
    addRow("Mobile network", ButtonAction::ToggleCellular, 52, 26);
    addRow("Mobile data", ButtonAction::ToggleData, 79, 26);
    addRow("Airplane mode", ButtonAction::GoAirplane, 106, 26);
    rule(132);
    addRow("Sync time", ButtonAction::SyncTime, 133, 26);
    addRow("Voicemail", ButtonAction::GoVoicemail, 160, 26);
    addRow("Audio gain", ButtonAction::CycleAudioGain, 187, 26);
    addRow("Advanced", ButtonAction::GoRadioSettings, 214, 26);
    lv_obj_set_y(state().notice, 243);
    selectionBar();
}

void renderWirelessStatus()
{
    auto& current = state();
    const auto& status = current.status;
    const auto& config = current.settings;
    const char* network = status.airplane_mode ? "All radios off" : !status.supported        ? "Mobile service unavailable"
                                                                : !config.enabled            ? "Mobile service off"
                                                                : !status.modem_ready        ? status.last_event
                                                                : !status.sim_ready          ? "Waiting for SIM"
                                                                : !status.network_registered ? "Searching for a network"
                                                                : status.operator_name[0]    ? status.operator_name
                                                                                             : "Connected";
    setLine(0, "%s", network);
    setText(current.buttons[0].secondary, !status.airplane_mode && config.enabled ? "4G on" : "4G off");
    const bool online = config.enabled && !status.airplane_mode;
    setText(current.buttons[1].secondary, !online || !status.data_enabled ? "Off" : status.data_ready ? "Connected"
                                                                                                      : "On");
    setText(current.buttons[2].secondary, status.airplane_mode ? "On" : "Off");
    setText(current.buttons[3].secondary, status.clock_synced ? "Synced" : online ? "Waiting"
                                                                                  : "--");
    setText(current.buttons[4].secondary, status.voicemail_enabled ? "On  >" : "Off  >");
    std::snprintf(current.scratch, sizeof(current.scratch), "%u / 7", static_cast<unsigned>(config.speaker_gain));
    setText(current.buttons[5].secondary, current.scratch);
    setText(current.buttons[6].secondary, ">");
}

void buildVoicemailPage()
{
    lineAt(0, 42);
    rule(68);
    addRow("Enable", ButtonAction::ToggleVoicemail, 69, 42);
    rule(111);
    addRow("Answer after", ButtonAction::SetAnswerDelay, 112, 42);
    rule(154);
    lineAt(1, 174, "Unanswered calls can leave");
    lineAt(2, 195, "a message up to 1 minute.");
    selectionBar();
}

void buildCallSettingsPage()
{
    lineAt(0, 39, "Calls");
    rule(63);
    addRow("Voicemail", ButtonAction::GoVoicemail, 64, 42);
    rule(106);
    addRow("Audio gain", ButtonAction::CycleAudioGain, 107, 42);
    rule(149);
    addRow("Blocked numbers", ButtonAction::GoBlocked, 150, 42);
    rule(192);
    selectionBar();
}

void renderCallSettingsStatus()
{
    auto& current = state();
    const auto& status = current.status;
    std::snprintf(current.scratch, sizeof(current.scratch), "%u sec  >", static_cast<unsigned>(status.voicemail_delay_seconds));
    setText(current.buttons[0].secondary, status.voicemail_enabled ? current.scratch : "Off  >");
    std::snprintf(current.scratch, sizeof(current.scratch), "%u / 7", static_cast<unsigned>(current.settings.speaker_gain));
    setText(current.buttons[1].secondary, current.scratch);
    setText(current.buttons[2].secondary, ">");
}

void renderVoicemailStatus()
{
    auto& current = state();
    const auto& status = current.status;
    const char* readiness = !status.voicemail_enabled ? "Voicemail off" : !status.enabled      ? "Enable 4G in Wireless"
                                                                      : status.voicemail_ready ? "Ready"
                                                                                               : "Preparing...";
    setLine(0, "%s", readiness);
    setText(current.buttons[0].secondary, status.voicemail_enabled ? "On" : "Off");
    std::snprintf(current.scratch, sizeof(current.scratch), "%u sec", static_cast<unsigned>(status.voicemail_delay_seconds));
    setText(current.buttons[1].secondary, current.scratch);
}

void buildAirplanePage()
{
    const bool disabling = state().status.airplane_mode;
    lineAt(0, 60, disabling ? "Turn airplane mode off?" : "Turn airplane mode on?");
    rule(90);
    lineAt(1, 112, disabling ? "Restart to restore your" : "Restart to turn off 4G,");
    lineAt(2, 134, disabling ? "saved wireless settings." : "Wi-Fi, Bluetooth, LoRa");
    lineAt(3, 156, disabling ? "" : "and GPS.");
    addSoftkey("Cancel", ButtonAction::Back);
    addSoftkey("Restart", ButtonAction::ConfirmAirplane);
}

void buildRadioSettingsPage()
{
    auto& settings = state().settings;
    lineAt(0, 37, "Data connection");
    addField("APN", settings.apn, sizeof(settings.apn), 61, 63);
    addField("Username", settings.apn_user, sizeof(settings.apn_user), 95, 47);
    addField("Password", settings.apn_password, sizeof(settings.apn_password), 129, 63, true);
    rule(167);
    addRow("Mobile data", ButtonAction::ToggleData, 168, 31);
    addRow("Sync time", ButtonAction::SyncTime, 200, 31);
    addSoftkey("Save", ButtonAction::SaveSettings);
    addSoftkey("Back", ButtonAction::Back);
}

void renderRadioSettingsStatus()
{
    auto& current = state();
    const auto& status = current.status;
    const bool online = status.enabled && !status.airplane_mode;
    setText(current.buttons[0].secondary, !online || !status.data_enabled ? "Off" : status.data_ready ? "Connected"
                                                                                                      : "On");
    setText(current.buttons[1].secondary, status.clock_synced ? "Synced" : online ? "Waiting"
                                                                                  : "--");
    if (!current.notice_text[0]) setText(current.notice, "Leave blank for defaults");
}

void buildSmsSettingsPage()
{
    auto& settings = state().settings;
    lineAt(0, 43, "Message center");
    rule(66);
    lineAt(1, 81, "SMSC");
    addField("", settings.smsc, sizeof(settings.smsc), 105, 31, false, "+0123456789");
    lineAt(2, 154, "Use your carrier's number");
    lineAt(3, 175, "or leave blank for default.");
    addSoftkey("Save", ButtonAction::SaveSettings);
    addSoftkey("Back", ButtonAction::Back);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
