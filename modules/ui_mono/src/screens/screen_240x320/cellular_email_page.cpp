#include "cellular_page_internal.h"

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{

void buildEmailPage()
{
    auto& current = state();
    addField("To", current.email_recipient, sizeof(current.email_recipient), 40, 95);
    addField("Subject", current.email_subject, sizeof(current.email_subject), 76, 95);
    lineAt(0, 114, "Message");
    addField("", current.email_body, sizeof(current.email_body), 135, 255, false, nullptr, 90);
    lineAt(1, 238);
    addSoftkey("Send", ButtonAction::SendEmail);
    addSoftkey("Back", ButtonAction::Back);
}

void renderEmailStatus()
{
    auto& current = state();
    const char* status = current.settings.smtp_host[0] ? current.status.last_event : "Set up your mail account";
    setLine(1, "%s", current.notice_text[0] ? "" : status);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
