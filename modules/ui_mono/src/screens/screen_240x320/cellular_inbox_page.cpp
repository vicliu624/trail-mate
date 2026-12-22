#include "cellular_page_internal.h"

#include "ui/assets/fonts/font_utils.h"

#include <algorithm>
#include <cstring>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{
constexpr int kBodyHeight = 144;

// The list uses 27 cells on the fixed 8x16 / 16x16 grid. Keep UTF-8 units
// together and leave three cells for a single continuation mark.
void preview(char* text)
{
    char* end = text;
    unsigned cells = 0;
    for (char* next = text; *next;)
    {
        if (*next == '\n' || *next == '\r') *next = ' ';
        cells += static_cast<unsigned char>(*next++) < 0x80 ? 1 : 2;
        while ((static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
        if (cells <= 24) end = next;
        if (cells <= 27) continue;
        while (end > text && (end[-1] == '.' || end[-1] == ' ')) --end;
        std::memcpy(end, "...", 4);
        return;
    }
}

bool loadMessage(uint32_t offset)
{
    auto& current = state();
    auto& status = current.status;
    if (!current.port || offset >= status.received_sms_count) return false;
    // Reuse snapshot storage as scratch. Each label keeps its own text.
    if (current.port->readSms(offset, status.last_sms_sender, sizeof(status.last_sms_sender),
                              status.last_sms_body, sizeof(status.last_sms_body))) return true;
    if (offset) return false;
    current.port->readStatus(status);
    return true;
}

bool selectMessage(uint32_t offset)
{
    auto& current = state();
    if (!loadMessage(offset)) return false;
    const auto& status = current.status;
    current.inbox_sequence = status.received_sms_count - offset;
    copyText(current.inbox_sender, sizeof(current.inbox_sender), status.last_sms_sender);
    setText(current.inbox_text, status.last_sms_body);
    ::ui::fonts::apply_content_font(current.inbox_text, status.last_sms_body, LV_FONT_DEFAULT);
    lv_obj_update_layout(current.inbox_text);
    current.inbox_page = 0;
    current.inbox_pages = std::max(1, (lv_obj_get_height(current.inbox_text) + kBodyHeight - 1) / kBodyHeight);
    return true;
}

void reply()
{
    auto& current = state();
    const char* number = current.inbox_sender;
    if (*number == '+') ++number;
    const size_t digits = std::strspn(number, "0123456789");
    if (!digits || digits > 20 || number[digits])
    {
        setNotice("No reply number");
        return;
    }
    if (current.sms_body[0] && !current.confirm_reply)
    {
        current.confirm_reply = true;
        setNotice("Reply again to clear draft");
        return;
    }
    copyText(current.sms_recipient, sizeof(current.sms_recipient), current.inbox_sender);
    current.sms_body[0] = '\0';
    current.focus_reply = true;
    navigateTo(Page::Sms);
}
} // namespace

void buildMessagesPage()
{
    auto& current = state();
    lineAt(0, 36);
    rule(55);
    for (size_t index = 0; index < kHistoryRows; ++index)
    {
        const int top = 57 + 40 * index;
        addRow("", ButtonAction::GoInbox, top, 39, index, true);
    }
    current.empty_label = createText(current.root, kContentWidth, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(current.empty_label, kMargin, 142);
    setText(current.empty_label, "No messages yet");
    addSoftkey("New", ButtonAction::GoSms);
    addSoftkey("Back", ButtonAction::Back);
    current.rendered_count = UINT32_MAX;
}

void renderMessagesStatus()
{
    auto& current = state();
    auto& status = current.status;
    if (current.rendered_count == status.received_sms_count) return;
    current.rendered_count = status.received_sms_count;
    size_t visible = 0;
    for (size_t index = 0; index < kHistoryRows; ++index)
    {
        auto& row = current.buttons[index];
        const bool stored = loadMessage(index);
        showRow(row, stored);
        if (!stored) continue;
        ++visible;
        setText(row.label, status.last_sms_sender);
        preview(status.last_sms_body);
        setText(row.secondary, status.last_sms_body);
        ::ui::fonts::apply_content_font(row.secondary, status.last_sms_body, LV_FONT_DEFAULT);
    }
    if (!visible) lv_obj_remove_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
    setLine(0, "Inbox (%u)%s", static_cast<unsigned>(visible), current.sms_body[0] ? "       Draft saved" : "");
}

void buildInboxPage()
{
    auto& current = state();
    lineAt(0, 38);
    rule(61);
    auto* viewport = lv_obj_create(current.root);
    stylePaper(viewport);
    lv_obj_set_pos(viewport, kMargin, 70);
    lv_obj_set_size(viewport, kContentWidth, kBodyHeight);
    current.inbox_text = createText(viewport, kContentWidth);
    lv_label_set_long_mode(current.inbox_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(current.inbox_text, LV_SIZE_CONTENT);
    lineAt(1, 217);
    addSoftkey("Reply", ButtonAction::ReplySms);
    addSoftkey("Back", ButtonAction::Back);
    current.inbox_sequence = 0;
    current.inbox_sender[0] = '\0';
    current.confirm_reply = false;
}

void renderInboxStatus()
{
    auto& current = state();
    const uint32_t count = current.status.received_sms_count;
    if (!current.inbox_sequence && !selectMessage(count - current.selected_sequence))
    {
        setLine(0, "Message no longer available");
        return;
    }
    setLine(0, "From %s", current.inbox_sender);
    if (current.inbox_pages > 1) setLine(1, "Page %d of %d    N Next", current.inbox_page + 1, current.inbox_pages);
}

void runInboxAction(ButtonAction action)
{
    auto& current = state();
    if (!current.inbox_sequence) return;
    if (action == ButtonAction::ReplySms)
    {
        reply();
        return;
    }
    current.confirm_reply = false;
    current.inbox_page = (current.inbox_page + 1) % current.inbox_pages;
    lv_obj_set_y(current.inbox_text, -current.inbox_page * kBodyHeight);
    setNotice(current.inbox_pages == 1 ? "End of message" : "");
    renderInboxStatus();
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
