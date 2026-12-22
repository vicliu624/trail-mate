#include "cellular_page_internal.h"

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{

void buildSmsPage()
{
    auto& current = state();
    lineAt(0, 36, "To");
    addField("", current.sms_recipient, sizeof(current.sms_recipient), 57, 39, false, "+0123456789");
    lineAt(1, 94, "Text");
    addField("", current.sms_body, sizeof(current.sms_body), 116, 161, false, nullptr, 106);
    lineAt(2, 237);
    addSoftkey("Send", ButtonAction::SendSms);
    addSoftkey("Back", ButtonAction::Back);
}

void renderSmsStatus()
{
    auto& current = state();
    const auto& status = current.status;
    const char* feedback = status.sms_event[0] ? status.sms_event : status.sms_ready ? "160 GSM units or 70 UCS-2"
                                                                                     : "Waiting for SMS service";
    setLine(2, "%s", current.notice_text[0] ? "" : feedback);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
