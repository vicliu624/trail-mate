#include "cellular_page_internal.h"

#include "ui/app_runtime.h"
#include <cstring>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{
const char* kindLabel(CellularCallKind kind)
{
    switch (kind)
    {
    case CellularCallKind::Incoming:
        return "Incoming";
    case CellularCallKind::Outgoing:
        return "Outgoing";
    case CellularCallKind::Missed:
        return "Missed";
    case CellularCallKind::Rejected:
        return "Rejected";
    }
    return "";
}
} // namespace

namespace
{
// Native two-colour digits. Use the same stroke weight on every font pack.
struct DialGlyph
{
    alignas(4) uint8_t pixels[8 + 3 * 21]{255, 255, 255, 255, 0, 0, 0, 255};

    constexpr DialGlyph(const uint8_t (&rows)[7])
    {
        for (unsigned y = 0; y < 21; ++y)
            for (unsigned x = 0; x < 15; ++x)
                if (rows[y / 3] & (16U >> (x / 3)))
                    pixels[8 + y * 3 + x / 8] |= 0x80U >> (x % 8);
    }
};

constexpr DialGlyph digits[] = {
    {{4, 12, 4, 4, 4, 4, 14}},
    {{14, 17, 1, 2, 4, 8, 31}},
    {{30, 1, 1, 14, 1, 1, 30}},
    {{2, 6, 10, 18, 31, 2, 2}},
    {{31, 16, 16, 30, 1, 1, 30}},
    {{6, 8, 16, 30, 17, 17, 14}},
    {{31, 1, 2, 4, 8, 8, 8}},
    {{14, 17, 17, 14, 17, 17, 14}},
    {{14, 17, 17, 15, 1, 2, 12}},
    {{0, 4, 21, 14, 21, 4, 0}},
    {{14, 17, 17, 17, 17, 17, 14}},
    {{10, 10, 31, 10, 31, 10, 10}},
};

constexpr const char keys[] = "123456789*0#";
constexpr const char keycaps[] = "WERSDFZXCA0Q";
lv_image_dsc_t key_images[12]{};

lv_obj_t* touchButton(int x, int y, int width, int height, const char* text, bool inverse = false)
{
    auto* button = lv_button_create(state().root);
    // A touch must never steal the number editor's keyboard focus.
    lv_group_remove_obj(button);
    lv_obj_remove_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_remove_style_all(button);
    stylePaper(button);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_radius(button, text ? 8 : 4, LV_PART_MAIN);
    if (inverse) lv_obj_set_style_bg_color(button, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 3, LV_STATE_PRESSED);
    if (text)
    {
        auto* label = createText(button, width - 4, LV_TEXT_ALIGN_CENTER);
        setText(label, text);
        if (inverse) lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
        lv_obj_center(label);
    }
    return button;
}

void tapKey(lv_event_t* event)
{
    const uint32_t key = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    const auto code = lv_event_get_code(event);
    if (pageTransitionPending()) return;
    if (key == '0' || key == LV_KEY_BACKSPACE)
    {
        if (code == LV_EVENT_LONG_PRESSED) editNumber(key == '0' ? '+' : 0);
        else if (code == LV_EVENT_SHORT_CLICKED) editNumber(key);
    }
    else if (code == LV_EVENT_CLICKED) editNumber(key);
}

void addDialKey(unsigned i)
{
    auto* key = touchButton(5 + 78 * (i % 3), 87 + 42 * (i / 3), 74, 39, nullptr);
    auto& image = key_images[i];
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_I1;
    image.header.w = 16;
    image.header.h = 21;
    image.header.stride = 3;
    image.data_size = sizeof(digits[i].pixels);
    image.data = digits[i].pixels;
    auto* glyph = lv_image_create(key);
    lv_image_set_src(glyph, &image);
    lv_obj_center(glyph);

    char hint[2]{keys[i] == '0' ? '+' : keycaps[i], 0};
    auto* letter = createText(key, 10, LV_TEXT_ALIGN_RIGHT);
    setText(letter, hint);
    lv_obj_align(letter, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_add_event_cb(key, tapKey, LV_EVENT_ALL, reinterpret_cast<void*>(static_cast<uintptr_t>(keys[i])));
}

template <ButtonAction action>
void menuAction(void*)
{
    runAction(action);
}
} // namespace

void editNumber(uint32_t key)
{
    auto& current = state();
    auto* number = current.fields[0].textarea;
    if (!key) lv_textarea_set_text(number, "");
    else if (key == LV_KEY_BACKSPACE) lv_textarea_delete_char(number);
    else lv_textarea_add_char(number, key);
    setNotice("");
    if (current.page == Page::Phone) setLine(0, "");
}

bool handleNumberKey(uint32_t key)
{
    if (!key || key > 127) return false;
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    if (const char* cap = std::strchr(keycaps, static_cast<int>(key))) key = keys[cap - keycaps];
    if (key == 'O') key = '+';
    if (!std::strchr("1234567890*#+", static_cast<int>(key))) return false;
    auto& current = state();
    if (current.page == Page::Phone) editNumber(key);
    else lv_textarea_add_char(lv_group_get_focused(app_g), key);
    return true;
}

void buildPhonePage()
{
    auto& current = state();
    addField("", current.phone_number, sizeof(current.phone_number), 36, 39, false, "+0123456789*#");
    auto* number = current.fields[0].textarea;
    lv_obj_set_width(number, 172);
    lv_textarea_set_placeholder_text(number, "Phone number");
    lv_obj_set_style_text_color(number, lv_color_black(), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_opa(number, LV_OPA_COVER, LV_PART_TEXTAREA_PLACEHOLDER);
    auto* erase = touchButton(187, 32, 48, 34, "Del");
    lv_obj_add_event_cb(erase, tapKey, LV_EVENT_ALL, reinterpret_cast<void*>(static_cast<uintptr_t>(LV_KEY_BACKSPACE)));
    lineAt(0, 68);
    lv_obj_set_y(current.notice, 68);
    for (unsigned i = 0; i < 12; ++i) addDialKey(i);

    bottom_controls::add(current.bar, bottom_controls::Slot::Back, "Back", [](lv_event_t*)
                         { runAction(ButtonAction::Back); });
    bottom_controls::add(current.bar, bottom_controls::Slot::Primary, "Call", [](lv_event_t*)
                         { runAction(ButtonAction::Dial); });
}

void renderPhoneStatus()
{
    auto& current = state();
    const auto& status = current.status;
    const char* event = status.last_event;
    if (status.airplane_mode) event = "Airplane mode is on";
    else if (!status.enabled) event = "Enable 4G in Wireless";
    else if (!event[0] || !std::strcmp(event, "4G ready")) event = "Hold 0 for +";
    setLine(0, "%s", current.notice_text[0] ? "" : event);
}

void buildRecentsPage()
{
    State& current = state();
    for (size_t index = 0; index < kHistoryRows; ++index)
        addRow("", ButtonAction::Recall, 35 + index * 39, 38, index);
    current.empty_label = createText(current.root, kContentWidth, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(current.empty_label, kMargin, 134);
    setText(current.empty_label, "No recent calls");
    addSoftkey("Wireless", ButtonAction::GoWireless);
    addSoftkey("Back", ButtonAction::Back);
}

void renderRecentsStatus()
{
    auto& current = state();
    if (!current.status.call_count) lv_obj_remove_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
    for (size_t index = 0; index < kHistoryRows; ++index)
    {
        auto& row = current.buttons[index];
        CellularCallKind kind{};
        const bool stored = current.port && index < current.status.call_count &&
                            current.port->readCall(index, current.scratch, sizeof(current.scratch), kind);
        showRow(row, stored);
        if (!stored) continue;
        setText(row.label, kindLabel(kind));
        setText(row.secondary, current.scratch[0] ? current.scratch : "Private");
    }
}

void recall()
{
    auto& current = state();
    CellularCallKind kind{};
    if (!current.port || !current.port->readCall(current.selected_offset, current.scratch, sizeof(current.scratch), kind) || !current.scratch[0])
    {
        setNotice("No callback number");
        return;
    }
    copyText(current.phone_number, sizeof(current.phone_number), current.scratch);
    navigateBack();
    setNotice("Check number, then Call");
}

void buildActionMenu()
{
    auto& current = state();
    if (current.page == Page::Airplane || current.page == Page::BlockNumber || current.page == Page::DeleteRecording) return;
    auto* anchor = bottom_controls::add(current.bar, bottom_controls::Slot::Menu, "Menu");
    auto& menu = current.menu;
    menu.init(current.root, anchor);
    switch (current.page)
    {
    case Page::Phone:
        menu.add("Recents", 'H', menuAction<ButtonAction::GoRecents>, nullptr);
        menu.add("Wireless", 'L', menuAction<ButtonAction::GoWireless>, nullptr);
        menu.add("Clear number", 'K', menuAction<ButtonAction::ClearNumber>, nullptr);
        menu.add("Block number", 'N', menuAction<ButtonAction::GoBlockNumber>, nullptr);
        menu.add("Blocked", 'U', menuAction<ButtonAction::GoBlocked>, nullptr);
        menu.add("Voice messages", 'T', menuAction<ButtonAction::GoRecordings>, nullptr);
        break;
    case Page::Recents:
        menu.add("Wireless", 'L', menuAction<ButtonAction::GoWireless>, nullptr);
        break;
    case Page::CallSettings:
        menu.add("Voicemail", 'V', menuAction<ButtonAction::GoVoicemail>, nullptr);
        menu.add("Audio gain", 'A', menuAction<ButtonAction::CycleAudioGain>, nullptr);
        menu.add("Blocked numbers", 'U', menuAction<ButtonAction::GoBlocked>, nullptr);
        break;
    case Page::Blocked:
        menu.add("Prev", 'P', menuAction<ButtonAction::PreviousPage>, nullptr);
        menu.add("Next", 'N', menuAction<ButtonAction::NextPage>, nullptr);
        menu.add("Voice messages", 'T', menuAction<ButtonAction::GoRecordings>, nullptr);
        break;
    case Page::Recordings:
        menu.add("Prev", 'P', menuAction<ButtonAction::PreviousPage>, nullptr);
        menu.add("Next", 'N', menuAction<ButtonAction::NextPage>, nullptr);
        menu.add("Blocked", 'U', menuAction<ButtonAction::GoBlocked>, nullptr);
        break;
    case Page::Recording:
        menu.add("Play / Stop", 'P', menuAction<ButtonAction::TogglePlayback>, nullptr);
        menu.add("Call back", 'C', menuAction<ButtonAction::CallSender>, nullptr);
        menu.add("Delete", 'D', menuAction<ButtonAction::AskDelete>, nullptr);
        break;
    case Page::BlockNumber:
    case Page::DeleteRecording:
        break;
    case Page::Messages:
        menu.add("New message", 'N', menuAction<ButtonAction::GoSms>, nullptr);
        break;
    case Page::Inbox:
        menu.add("Reply", 'R', menuAction<ButtonAction::ReplySms>, nullptr);
        if (current.inbox_pages > 1) menu.add("Next page", 'N', menuAction<ButtonAction::MoreSms>, nullptr);
        break;
    case Page::Sms:
        menu.add("Send", 0, menuAction<ButtonAction::SendSms>, nullptr);
        break;
    case Page::Email:
        menu.add("Account", 'A', menuAction<ButtonAction::GoMailSettings>, nullptr);
        menu.add("Send", 0, menuAction<ButtonAction::SendEmail>, nullptr);
        break;
    case Page::RadioSettings:
    case Page::SmsSettings:
    case Page::MailSettings:
        menu.add("Save", 'V', menuAction<ButtonAction::SaveSettings>, nullptr);
        break;
    case Page::Wireless:
        menu.add("Sync time", 'T', menuAction<ButtonAction::SyncTime>, nullptr);
        menu.add("Airplane mode", 'F', menuAction<ButtonAction::GoAirplane>, nullptr);
        menu.add("Advanced", 'A', menuAction<ButtonAction::GoRadioSettings>, nullptr);
        menu.add("Voicemail", 'V', menuAction<ButtonAction::GoVoicemail>, nullptr);
        break;
    case Page::Voicemail:
        menu.add("Enable / Disable", 'E', menuAction<ButtonAction::ToggleVoicemail>, nullptr);
        menu.add("Answer after", 'A', menuAction<ButtonAction::SetAnswerDelay>, nullptr);
        break;
    case Page::Airplane:
        break;
    }
    switch (current.page)
    {
    case Page::Phone:
    case Page::Recents:
    case Page::Blocked:
    case Page::Recordings:
    case Page::Recording:
        menu.add("Settings", 'G', menuAction<ButtonAction::GoCallSettings>, nullptr);
        break;
    case Page::Messages:
    case Page::Inbox:
    case Page::Sms:
        menu.add("Settings", 'G', menuAction<ButtonAction::GoSmsSettings>, nullptr);
        break;
    case Page::Email:
        menu.add("Settings", 'G', menuAction<ButtonAction::GoMailSettings>, nullptr);
        break;
    case Page::Wireless:
        menu.add("Settings", 'G', menuAction<ButtonAction::GoRadioSettings>, nullptr);
        break;
    default:
        break;
    }
    menu.add("Back", 'B', menuAction<ButtonAction::Back>, nullptr);
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
