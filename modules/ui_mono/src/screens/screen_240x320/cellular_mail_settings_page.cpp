#include "cellular_page_internal.h"

#include <cstdio>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{

void buildMailSettingsPage()
{
    auto& mail = state().settings;
    addField("Server", mail.smtp_host, sizeof(mail.smtp_host), 38, 95);
    addField("Username", mail.smtp_user, sizeof(mail.smtp_user), 70, 95);
    addField("Password", mail.smtp_password, sizeof(mail.smtp_password), 102, 95, true);
    addField("From", mail.smtp_from, sizeof(mail.smtp_from), 134, 95);
    addField("Default", mail.smtp_default_recipient, sizeof(mail.smtp_default_recipient), 166, 95);
    addButton("Port", ButtonAction::CycleSmtpPort, 8, 202, 108);
    addButton("TLS", ButtonAction::CycleSmtpSecurity, 124, 202, 108);
    addSoftkey("Save", ButtonAction::SaveSettings);
    addSoftkey("Back", ButtonAction::Back);
}

void renderMailSettingsStatus()
{
    auto& current = state();
    std::snprintf(current.scratch, sizeof(current.scratch), "Port %u", static_cast<unsigned>(current.settings.smtp_port));
    setText(current.buttons[0].label, current.scratch);
    std::snprintf(current.scratch, sizeof(current.scratch), "TLS %u", static_cast<unsigned>(current.settings.smtp_security));
    setText(current.buttons[1].label, current.scratch);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
