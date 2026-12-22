#pragma once

#include "ui/mono/screens/screen_240x320/action_menu.h"
#include "ui/mono/screens/screen_240x320/bottom_controls.h"
#include "ui/mono/screens/screen_240x320/cellular_port.h"

#include "lvgl.h"

#include <cstddef>
#include <cstdint>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{

constexpr lv_coord_t kScreenWidth = 240;
constexpr lv_coord_t kScreenHeight = 320;
constexpr lv_coord_t kMargin = 8;
constexpr lv_coord_t kContentWidth = kScreenWidth - (kMargin * 2);
constexpr lv_coord_t kFieldHeight = 26;
constexpr size_t kHistoryRows = 5;
constexpr size_t kMaxLines = 4;
constexpr size_t kMaxFields = 5;
constexpr size_t kMaxButtons = 9;
constexpr size_t kMaxPageHistory = 6;

enum class Page : uint8_t
{
    Phone,
    CallSettings,
    Recents,
    BlockNumber,
    Blocked,
    Recordings,
    Recording,
    DeleteRecording,
    Messages,
    SmsSettings,
    Sms,
    Inbox,
    Email,
    Wireless,
    Voicemail,
    Airplane,
    RadioSettings,
    MailSettings,
};

enum class ButtonAction : uint8_t
{
    Dial,
    GoCallSettings,
    GoSmsSettings,
    GoRecents,
    ClearNumber,
    GoBlockNumber,
    ConfirmBlock,
    GoBlocked,
    Unblock,
    GoRecordings,
    OpenRecording,
    CallSender,
    TogglePlayback,
    AskDelete,
    ConfirmDelete,
    PreviousPage,
    NextPage,
    Recall,
    GoSms,
    GoInbox,
    MoreSms,
    ReplySms,
    GoWireless,
    GoAirplane,
    ConfirmAirplane,
    GoRadioSettings,
    GoMailSettings,
    SaveSettings,
    ToggleCellular,
    ToggleData,
    SyncTime,
    GoVoicemail,
    ToggleVoicemail,
    SetAnswerDelay,
    CycleAudioGain,
    CycleSmtpPort,
    CycleSmtpSecurity,
    SendSms,
    SendEmail,
    Back,
};

struct Field
{
    lv_obj_t* textarea = nullptr;
    char* value = nullptr;
    size_t capacity = 0;
};

struct Button
{
    lv_obj_t* object = nullptr;
    lv_obj_t* label = nullptr;
    lv_obj_t* secondary = nullptr;
    ButtonAction action = ButtonAction::Back;
    size_t offset = 0;
};

struct State
{
    ActionMenu menu;
    lv_obj_t* parent = nullptr;
    lv_obj_t* root = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* page_label = nullptr;
    lv_obj_t* lines[kMaxLines]{};
    lv_obj_t* notice = nullptr;
    lv_obj_t* bar = nullptr;
    Field fields[kMaxFields]{};
    Button buttons[kMaxButtons]{};
    size_t field_count = 0;
    size_t button_count = 0;
    Page page_history[kMaxPageHistory]{};
    size_t page_history_count = 0;
    bool editing_field = false;
    size_t selected_offset = 0;
    uint32_t selected_sequence = 0;
    uint32_t rendered_count = 0;
    lv_obj_t* empty_label = nullptr;
    Page page = Page::Phone;
    lv_timer_t* rebuild_timer = nullptr;
    CellularPort* port = nullptr;
    CellularSettings settings{};
    CellularStatus status{};
    char phone_number[40]{};
    size_t library_start = 0;
    char list_values[kHistoryRows][40]{};
    char selected_recording[40]{};
    char selected_sender[40]{};
    char selected_time[32]{};
    uint32_t library_revision = 0;
    bool library_dirty = true;
    bool delete_requested = false;
    bool playback_requested = false;
    char previous_event[80]{};
    char sms_recipient[40]{};
    // Keep one extra character so an overlong paste fails validation instead
    // of sending its first 160 characters. LVGL counts characters, not bytes.
    char sms_body[4 * 161 + 1]{};
    lv_obj_t* inbox_text = nullptr;
    char inbox_sender[40]{};
    uint32_t inbox_sequence = 0;
    int inbox_page = 0;
    int inbox_pages = 1;
    bool confirm_reply = false;
    bool focus_reply = false;
    char email_recipient[96]{};
    char email_subject[96]{};
    char email_body[256]{};
    char notice_text[96]{};
    char scratch[256]{};
};

State& state();

bool valid(const lv_obj_t* object);
void copyText(char* destination, size_t capacity, const char* source);
void stylePaper(lv_obj_t* object);
lv_obj_t* titleTab(lv_obj_t* parent, const char* text, bool menu);
lv_obj_t* createText(lv_obj_t* parent, lv_coord_t width, lv_text_align_t alignment = LV_TEXT_ALIGN_LEFT);
void setText(lv_obj_t* label, const char* text);
void setLine(size_t index, const char* format, ...);
void lineAt(size_t index, int top, const char* text = "");
void rule(int top);
void footerHint();
void addSoftkey(const char* label, ButtonAction action);
void addRow(const char* label, ButtonAction action, int top, int height, size_t offset = 0, bool stacked = false);
void showRow(Button& row, bool visible);
void clearLinesFrom(size_t first);
void setNotice(const char* format, ...);
void renderStatus();
void refreshOpenPage();
bool pageTransitionPending();
void storeFieldValues();
void restoreApplicationGroup();
void addField(const char* label,
              char* value,
              size_t capacity,
              lv_coord_t top,
              size_t max_length,
              bool password = false,
              const char* accepted_chars = nullptr,
              lv_coord_t height = kFieldHeight);
void addButton(const char* label, ButtonAction action, lv_coord_t x, lv_coord_t y, lv_coord_t width);
void scheduleRebuild(Page page);
void navigateTo(Page page);
bool navigateBack();
void rebuildPage(Page page);
void destroyPage();
void runAction(ButtonAction action);

void buildPhonePage();
void buildRecentsPage();
void renderRecentsStatus();
void buildLibraryPage();
void renderLibraryStatus();
void runLibraryAction(ButtonAction action);
void buildActionMenu();
void editNumber(uint32_t key);
bool handleNumberKey(uint32_t key);
void recall();
void buildMessagesPage();
void renderMessagesStatus();
void buildSmsPage();
void buildInboxPage();
void renderInboxStatus();
void runInboxAction(ButtonAction action);
void buildEmailPage();
void buildRadioSettingsPage();
void buildCallSettingsPage();
void renderCallSettingsStatus();
void buildSmsSettingsPage();
void buildWirelessPage();
void renderWirelessStatus();
void buildVoicemailPage();
void renderVoicemailStatus();
void buildAirplanePage();
void buildMailSettingsPage();
void renderPhoneStatus();
void renderSmsStatus();
void renderEmailStatus();
void renderRadioSettingsStatus();
void renderMailSettingsStatus();

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
