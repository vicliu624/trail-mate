#include "display_fixture.h"
#include "ui/app_runtime.h"
#include "ui/mono/screens/screen_240x320/cellular_page.h"
#include "ui/mono/screens/screen_240x320/cellular_port.h"
#include "ui/mono/screens/screen_240x320/page_layout.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace ui::mono::screens::screen_240x320;

#if defined(TRAIL_MATE_LAYOUT_TEST)
namespace ui::skin
{
bool console() { return true; }
bool visited[static_cast<unsigned>(Route::Count)]{};
Layout layout(Route route)
{
    CHECK(route >= Route::CellularPhone && route <= Route::CellularStatus);
    visited[static_cast<unsigned>(route)] = true;
    return Layout::flow(3, true);
}
} // namespace ui::skin
constexpr int kBarY = 28;
constexpr int kContentY = 60;
#else
constexpr int kBarY = 288;
constexpr int kContentY = 0;
#endif

lv_group_t* app_g = nullptr;
lv_group_t* menu_g = nullptr;
static bool overlay = false;
static bool exiting = false;
bool ui_is_interruption_app_active() { return false; }
bool ui_is_transition_pending() { return false; }
bool ui_is_overlay_active() { return overlay; }
void ui_set_overlay_active(bool active) { overlay = active; }
void ui_request_exit_to_menu() { exiting = true; }
void set_default_group(lv_group_t* group)
{
    lv_group_set_default(group);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
        lv_indev_set_group(input, group);
}

namespace
{
struct TestPort final : CellularPort
{
    CellularStatus status{};
    CellularSettings settings{};
    std::string number, recipient, text;
    std::string latest = "Meet at Cedar Pass at 8. Bring a rain jacket and extra water. "
                         "The north bridge is closed, so take the trail past the old ranger station.";
    int answers = 0, hangups = 0, submissions = 0, dials = 0, flight_requests = 0;
    int data_requests = 0, time_requests = 0;
    std::vector<std::string> blocked;
    std::vector<std::string> recordings{"20261217-185320.amr"};
    std::string pending_delete;
    bool pending_play = false;
    bool requested_mode = false;
    void readSettings(CellularSettings& out) const override { out = settings; }
    void readStatus(CellularStatus& out) const override { out = status; }
    bool saveSettings(const CellularSettings& next) override
    {
        settings = next;
        status.enabled = settings.enabled && !status.airplane_mode;
        if (!status.enabled) status.data_ready = false;
        return true;
    }
    bool setCellularEnabled(bool enabled) override
    {
        settings.enabled = enabled;
        status.enabled = enabled && !status.airplane_mode;
        if (!status.enabled) status.data_ready = false;
        return true;
    }
    bool setMobileData(bool enabled) override
    {
        ++data_requests;
        status.data_enabled = enabled;
        if (!enabled) status.data_ready = false;
        return true;
    }
    bool syncTime() override
    {
        ++time_requests;
        return status.enabled && status.network_registered && !status.airplane_mode;
    }
    bool setMuted(bool value) override
    {
        status.muted = value;
        return true;
    }
    bool setVoicemailEnabled(bool enabled) override
    {
        status.voicemail_enabled = enabled;
        return true;
    }
    bool setVoicemailDelay(uint8_t seconds) override
    {
        status.voicemail_delay_seconds = seconds;
        return true;
    }
    bool isBlocked(const char* value) const override
    {
        return std::find(blocked.begin(), blocked.end(), value) != blocked.end();
    }
    bool setBlocked(const char* value, bool block) override
    {
        if (block) blocked.emplace_back(value);
        else blocked.erase(std::remove(blocked.begin(), blocked.end(), value), blocked.end());
        ++status.library_revision;
        return true;
    }
    bool readBlocked(size_t offset, char* out, size_t size) const override
    {
        if (offset >= blocked.size()) return false;
        std::snprintf(out, size, "%s", blocked[offset].c_str());
        return true;
    }
    bool readRecording(size_t offset, char* out, size_t size) const override
    {
        if (offset >= recordings.size()) return false;
        std::snprintf(out, size, "%s", recordings[offset].c_str());
        return true;
    }
    bool readVoiceSender(size_t offset, char* out, size_t size) const override
    {
        if (offset >= recordings.size()) return false;
        const auto& file = recordings[offset];
        const char* caller = file == "20261218-094100.amr" ? "+12025550173" : file == "20261217-185320.amr" ? "+12025550174"
                                                                                                            : "+12025550175";
        std::snprintf(out, size, "%s", caller);
        return true;
    }
    bool readVoiceTime(size_t offset, uint32_t& utc) const override
    {
        if (offset >= recordings.size()) return false;
        utc = recordings[offset] == "20261218-094100.amr" ? 1797586860U : 1797533600U;
        return true;
    }
    bool playRecording(size_t offset) override
    {
        if (!readRecording(offset, status.recording_name, sizeof(status.recording_name))) return false;
        pending_play = true;
        return true;
    }
    bool stopPlayback() override
    {
        pending_play = status.playing = false;
        return true;
    }
    bool deleteRecording(size_t offset) override
    {
        if (offset >= recordings.size() || status.playing) return false;
        pending_delete = recordings[offset];
        return true;
    }
    bool setAirplaneMode(bool enabled) override
    {
        ++flight_requests;
        requested_mode = enabled;
        return true;
    }
    bool readCall(size_t offset, char* out, size_t size, CellularCallKind& kind) const override
    {
        static constexpr CellularCallKind kinds[] = {CellularCallKind::Missed, CellularCallKind::Outgoing,
                                                     CellularCallKind::Incoming, CellularCallKind::Rejected};
        if (offset >= status.call_count || offset >= 4) return false;
        kind = kinds[offset];
        std::snprintf(out, size, "+1202555014%u", static_cast<unsigned>(offset));
        return true;
    }
    bool dial(const char* value) override
    {
        ++dials;
        number = value;
        return true;
    }
    bool answer() override
    {
        ++answers;
        return true;
    }
    bool hangUp() override
    {
        ++hangups;
        return true;
    }
    bool sendSms(const char* to, const char* message) override
    {
        ++submissions;
        recipient = to;
        text = message;
        return true;
    }
    bool readSms(size_t offset, char* from, size_t from_size, char* body, size_t capacity) const override
    {
        const char* senders[] = {"+12025550142", "+12025550155", "TRAIL INFO", "+12025550184"};
        const char* messages[] = {latest.c_str(), "I have the spare map.", "North bridge closed.", "See you tomorrow!"};
        if (offset >= status.received_sms_count || offset >= 4) return false;
        std::snprintf(from, from_size, "%s", senders[offset]);
        std::snprintf(body, capacity, "%s", messages[offset]);
        return true;
    }
    bool sendEmail(const char*, const char*, const char*) override { return false; }
} port;

lv_indev_t* keypad;
lv_indev_data_t sample{};

void advance(uint32_t ms)
{
    lv_tick_inc(ms);
    lv_timer_handler();
    cellular_page::serviceAlerts();
}

void press(uint32_t key)
{
    sample.key = key;
    sample.state = LV_INDEV_STATE_PRESSED;
    lv_indev_read(keypad);
    sample.state = LV_INDEV_STATE_RELEASED;
    lv_indev_read(keypad);
    advance(20);
}

void refresh()
{
    cellular_page::refresh();
    cellular_page::serviceAlerts();
    advance(40);
}

lv_obj_t* focused()
{
    auto* object = lv_group_get_focused(lv_indev_get_group(keypad));
    CHECK(object != nullptr);
    return object;
}

void select(const char* name)
{
    for (int i = 0; i < 14 && !label(focused(), name); ++i) press('s');
    if (!label(focused(), name))
    {
        std::fprintf(stderr, "Missing control '%s'\n", name);
        capture("failed");
    }
    CHECK(label(focused(), name) != nullptr);
    press(LV_KEY_ENTER);
}

void type(const char* text)
{
    CHECK(lv_obj_check_type(focused(), &lv_textarea_class));
    press(LV_KEY_ENTER);
    while (*text) press(*text++);
    press(LV_KEY_ENTER);
}

void check_bar(const char* primary, bool confirmation = false)
{
    auto* screen = lv_screen_active();
    lv_obj_update_layout(screen);
    auto covers = [&](const char* caption, int x)
    {
        lv_point_t point{x, kBarY};
        auto* target = lv_indev_search_obj(screen, &point);
        if (!target || !label(target, caption))
            std::fprintf(stderr, "Expected '%s' at (%d, %d)\n", caption, x, kBarY);
        CHECK(target && label(target, caption));
        CHECK(lv_obj_get_height(target) == 44);
        auto* bar = lv_obj_get_parent(target);
        CHECK(lv_obj_get_height(bar) == (kContentY ? 57 : 60));
    };
    covers(confirmation ? "Cancel" : "Back", 40);
    covers(primary, 120);
    if (confirmation) CHECK(!label(screen, "Menu"));
    else covers("Menu", 200);
}

void menu_action(const char* name)
{
    touch(200, kBarY);
    CHECK(lv_group_get_default() != app_g);
    select(name);
    CHECK(lv_group_get_default() == app_g);
}

void call_over_draft()
{
    CHECK(lv_obj_check_type(focused(), &lv_textarea_class));
    auto* draft = focused();
    press(LV_KEY_ENTER);
    for (char key : std::string("We saw two owls")) press(key);
    capture("compose");
    port.status.call_state = CellularCallState::Incoming;
    std::snprintf(port.status.incoming_number, sizeof(port.status.incoming_number), "+12025550144");
    std::snprintf(port.status.last_event, sizeof(port.status.last_event), "Incoming call");
    refresh();
    CHECK(overlay && lv_indev_get_group(keypad) != app_g);
    CHECK(label(lv_layer_top(), "+12025550144"));
    capture("incoming");
    auto* answer = lv_obj_get_parent(label(lv_layer_top(), "Answer"));
    auto* decoration = lv_label_create(answer);
    lv_label_set_text(decoration, "badge");
    lv_obj_add_flag(decoration, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_to_index(decoration, 0);
    press(LV_KEY_ENTER);
    CHECK(port.answers == 0);
    advance(500);
    select("Block");
    CHECK(label(focused(), "Cancel"));
    CHECK(!std::strcmp(lv_label_get_text(decoration), "badge"));
    capture("block-incoming");
    advance(500);
    select("Cancel");
    CHECK(port.blocked.empty() && !port.hangups && !port.answers);
    advance(500);
    select("Answer");
    CHECK(port.answers == 1);
    port.status.call_state = CellularCallState::Active;
    std::snprintf(port.status.last_event, sizeof(port.status.last_event), "Call active");
    refresh();
    advance(500);
    capture("active");
    CHECK(!label(lv_layer_top(), "Record") && !label(lv_layer_top(), "Stop"));
    select("Mute");
    refresh();
    CHECK(port.status.muted && label(lv_layer_top(), "Unmute"));
    capture("muted");
    advance(500);
    select("Unmute");
    refresh();
    CHECK(!port.status.muted);
    advance(500);
    select("Hang up");
    CHECK(port.hangups == 1);
    port.status.call_state = CellularCallState::Idle;
    port.status.incoming_number[0] = '\0';
    std::snprintf(port.status.last_event, sizeof(port.status.last_event), "Call ended");
    refresh();
    CHECK(!overlay && focused() == draft);
    press('!');
    CHECK(std::strcmp(lv_textarea_get_text(draft), "We saw two owls!") == 0);
    press(LV_KEY_ENTER);
}

void check_number(const std::string& expected)
{
    CHECK(lv_obj_check_type(focused(), &lv_textarea_class));
    const char* value = lv_textarea_get_text(focused());
    if (expected != value) std::fprintf(stderr, "Expected number '%s', got '%s'\n", expected.c_str(), value);
    CHECK(expected == value);
}

void phone_menu()
{
    auto* number = focused();
    touch(200, kBarY);
    CHECK(label(focused(), "Recents"));
    capture("phone-menu");
    // A tap on the keypad outside the open panel must only dismiss it.
    touch(42, kContentY + 107);
    CHECK(focused() == number);
    check_number("+12025550147");
    // A tap on Back while the menu is open only dismisses the modal.
    touch(200, kBarY);
    touch(40, kBarY);
    CHECK(focused() == number && !exiting);
    for (uint32_t cancel : {LV_KEY_BACKSPACE, LV_KEY_ESC})
    {
        press('M');
        CHECK(label(focused(), "Recents"));
        press('s');
        CHECK(label(focused(), "Wireless"));
        press('w');
        CHECK(label(focused(), "Recents"));
        press(cancel);
        CHECK(!exiting && focused() == number);
    }
    press('m');
    select("Wireless");
    CHECK(label(lv_screen_active(), "Airplane mode"));
    select("Back");
    check_number("+12025550147");
    touch(200, kBarY);
    auto* recent = label(focused(), "Recents");
    CHECK(recent);
    lv_obj_update_layout(recent);
    lv_area_t area{};
    lv_obj_get_coords(recent, &area);
    touch((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
    CHECK(label(lv_screen_active(), "No recent calls"));
    select("Back");
    check_number("+12025550147");
    CHECK(!port.dials);
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "Call settings"));
    CHECK(label(lv_screen_active(), "Blocked numbers"));
    check_bar("Select");
    capture("call-settings");
    select("Voicemail");
    CHECK(label(lv_screen_active(), "10 sec"));
    select("Back");
    select("Back");
    check_number("+12025550147");
}

void phone()
{
    cellular_page::enter(lv_screen_active());
    refresh();
    check_number("");
    check_bar("Call");
    capture("phone-empty");
    press('w');
    check_number("1");
    press(LV_KEY_BACKSPACE);
    check_number("");
    for (char key : std::string("owersdfzxca0q")) press(key);
    check_number("+123456789*0#");
    press(LV_KEY_BACKSPACE);
    check_number("+123456789*0");
    press('$');
    CHECK(label(focused(), "Recents"));
    press('K');
    check_number("");
    press('2');
    touch(209, kContentY + 52, true);
    check_number("");
    for (char key : std::string("OWERSDFZXCA0Q")) press(key);
    check_number("+123456789*0#");
    touch(209, kContentY + 52, true);
    check_number("");

    // Exercise LVGL hit testing at each cell center, including the bottom row.
    std::string expected;
    const std::string matrix = "123456789*0#";
    for (int cell = 0; cell < 12; ++cell)
    {
        touch(42 + cell % 3 * 78, kContentY + 107 + cell / 3 * 42);
        expected += matrix[cell];
        check_number(expected);
    }
    touch(209, kContentY + 52);
    check_number("123456789*0");
    touch(209, kContentY + 52, true);
    check_number("");
    touch(120, kContentY + 233, true);
    check_number("+");
    for (char key : std::string("12025550147")) press(key);
    check_number("+12025550147");
    CHECK(!port.dials && !exiting);
    capture("phone");
    phone_menu();
    touch(120, kBarY);
    CHECK(port.dials == 1 && port.number == "+12025550147");
    port.status.call_count = 4;
    refresh();
    press('H');
    CHECK(!label(lv_screen_active(), "No recent calls"));
    CHECK(label(lv_screen_active(), "Missed"));
    check_bar("Wireless");
    capture("recents");
    press('G');
    CHECK(label(lv_screen_active(), "Call settings"));
    select("Back");
    select("Missed");
    CHECK(port.dials == 1);
    check_number("+12025550140");
    CHECK(label(lv_screen_active(), "Check number, then Call"));
    capture("callback");
    press(LV_KEY_ENTER);
    CHECK(port.dials == 2 && port.number == "+12025550140");
    port.status.call_state = CellularCallState::Dialing;
    std::snprintf(port.status.incoming_number, sizeof(port.status.incoming_number), "%s", port.number.c_str());
    std::snprintf(port.status.last_event, sizeof(port.status.last_event), "Dialing");
    refresh();
    CHECK(overlay && label(lv_layer_top(), port.number));
    capture("dialing");
    port.status.call_state = CellularCallState::Idle;
    port.status.incoming_number[0] = '\0';
    std::snprintf(port.status.last_event, sizeof(port.status.last_event), "BUSY");
    refresh();
    CHECK(!overlay && label(lv_screen_active(), "BUSY"));
    press('h');
    select("Wireless");
    CHECK(label(lv_screen_active(), "Airplane mode"));
    select("Back");
    CHECK(label(lv_screen_active(), "Recent calls"));
    select("Back");
    CHECK(!exiting);
    touch(40, kBarY);
    CHECK(exiting && port.dials == 2);
    exiting = false;
    cellular_page::exit(lv_screen_active());
}

void compose_and_reply()
{
    cellular_page::enterMessages(lv_screen_active());
    refresh();
    CHECK(label(focused(), "New"));
    check_bar("New");
    capture("messages-empty");
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "SMS settings") && label(lv_screen_active(), "SMSC"));
    check_bar("Save");
    capture("sms-settings");
    type("+wer");
    select("Save");
    CHECK(!std::strcmp(port.settings.smsc, "+123"));
    select("Back");
    touch(120, kBarY);
    check_bar("Send");
    type("+w2025550147");
    check_number("+12025550147");
    press('G');
    check_number("+123");
    select("Back");
    check_number("+12025550147");
    press('s');
    call_over_draft();
    select("Send");
    CHECK(port.submissions == 1 && port.recipient == "+12025550147" && port.text == "We saw two owls!");
    std::snprintf(port.status.sms_event, sizeof(port.status.sms_event), "SMS submitted");
    refresh();
    CHECK(label(lv_screen_active(), "SMS submitted"));
    capture("submitted");

    port.status.received_sms_count = 4;
    refresh();
    CHECK(label(lv_layer_top(), "New text in Messages"));
    capture("notification");
    advance(5000);
    CHECK(!label(lv_layer_top(), "New text in Messages"));
    select("Back");
    CHECK(label(focused(), "+12025550142"));
    capture("messages");
    cellular_page::exit(lv_screen_active());
    cellular_page::enterMessages(lv_screen_active());
    select("New");
    CHECK(std::strcmp(lv_textarea_get_text(focused()), "+12025550147") == 0);
    press('s');
    CHECK(std::strcmp(lv_textarea_get_text(focused()), "We saw two owls!") == 0);
    select("Back");
    select("+12025550155");
    CHECK(label(lv_screen_active(), "I have the spare map."));
    select("Back");
    select("TRAIL INFO");
    select("Reply");
    CHECK(label(lv_screen_active(), "No reply number"));
    select("Back");
    select("+12025550142");
    CHECK(label(lv_screen_active(), port.latest));
    check_bar("Reply");
    capture("message");
    menu_action("Settings");
    check_number("+123");
    select("Back");
    CHECK(label(lv_screen_active(), port.latest));
    select("Back");
    // Force a multi-page message even with the full 8x16 ASCII grid.
    port.latest = "Packing list\nMap\nCompass\nLamp\nWater\nFilter\nPoles\nRope\nTent\nGloves\nRaincoat\nFood\nFirst aid";
    select("+12025550142");
    auto* message = label(lv_screen_active(), port.latest);
    CHECK(message != nullptr && lv_obj_get_y(message) == 0);
    menu_action("Next page");
    lv_obj_update_layout(message);
    CHECK(lv_obj_get_y(message) < 0);
    select("Reply");
    CHECK(label(lv_screen_active(), "Reply again to clear draft"));
    select("Reply");
    type("yes");
    select("Send");
    CHECK(port.submissions == 2 && port.recipient == "+12025550142" && port.text == "yes");
    CHECK(!exiting);
    cellular_page::exit(lv_screen_active());
}

void call_library()
{
    cellular_page::enter(lv_screen_active());
    refresh();
    for (char key : std::string("+12025550158")) press(key);
    touch(30, kContentY + 12);
    CHECK(label(focused(), "Recents"));
    select("Block number");
    CHECK(label(focused(), "Cancel"));
    check_bar("Block", true);
    capture("block-number");
    select("Cancel");
    CHECK(!port.isBlocked("+12025550158"));
    check_number("+12025550158");
    press('N');
    select("Block");
    CHECK(port.isBlocked("+12025550158"));

    // Supply more entries than fit on one screen and verify removal by number.
    for (int i = 0; i < 5; ++i) port.blocked.push_back("+1202555016" + std::to_string(i));
    ++port.status.library_revision;
    refresh();
    press('U');
    CHECK(label(lv_screen_active(), "+12025550158"));
    check_bar("Next");
    capture("blocked");
    touch(120, kBarY);
    CHECK(label(lv_screen_active(), "+12025550164"));
    menu_action("Prev");
    select("+12025550158");
    CHECK(!port.isBlocked("+12025550158") && port.isBlocked("+12025550160"));
    select("Back");

    press('T');
    const auto file = port.recordings.front();
    CHECK(label(lv_screen_active(), "Voice messages"));
    CHECK(label(lv_screen_active(), "+12025550173"));
    CHECK(label(lv_screen_active(), "2026-12-18 09:41"));
    capture("voice-messages");
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "Call settings"));
    select("Back");
    select("+12025550173");
    CHECK(label(lv_screen_active(), "Voice message"));
    check_bar("Play");
    capture("voice-message");
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "Call settings"));
    select("Back");
    CHECK(label(lv_screen_active(), "Voice message"));
    menu_action("Call back");
    check_number("+12025550173");
    CHECK(label(lv_screen_active(), "Check number, then Call"));
    CHECK(port.dials == 2);
    capture("voice-callback");
    press('T');
    select("+12025550173");
    select("Play");
    CHECK(port.pending_play && !port.status.playing);
    select("Back");
    CHECK(!port.pending_play && !port.status.playing);
    select("+12025550173");
    select("Play");
    CHECK(port.pending_play);
    port.pending_play = false;
    port.status.playing = true;
    refresh();
    CHECK(port.status.playing && file == port.status.recording_name);
    check_bar("Stop");
    capture("playback");
    menu_action("Delete");
    CHECK(port.status.playing && port.recordings.size() == 2);
    CHECK(label(lv_screen_active(), "Stop playback first"));
    select("Stop");
    refresh();
    CHECK(!port.status.playing);
    menu_action("Delete");
    CHECK(label(focused(), "Cancel"));
    check_bar("Delete", true);
    capture("delete-voice-message");
    select("Cancel");
    CHECK(port.pending_delete.empty() && port.recordings.size() == 2 && port.recordings.front() == file);
    menu_action("Delete");
    // A newer recording can move the selected file while the prompt is open.
    port.recordings.insert(port.recordings.begin(), "20261218-110000.amr");
    ++port.status.library_revision;
    refresh();
    select("Delete");
    CHECK(port.pending_delete == file && label(lv_screen_active(), "Delete requested"));
    CHECK(!label(lv_screen_active(), "Voice message deleted"));
    const auto selected = std::find(port.recordings.begin(), port.recordings.end(), port.pending_delete);
    CHECK(selected != port.recordings.end());
    port.recordings.erase(selected);
    port.pending_delete.clear();
    ++port.status.library_revision;
    refresh();
    CHECK(label(lv_screen_active(), "Voice message deleted"));
    CHECK(port.recordings.size() == 2 && port.recordings.front() == "20261218-110000.amr");
    CHECK(std::find(port.recordings.begin(), port.recordings.end(), file) == port.recordings.end());
    CHECK(port.dials == 2 && !exiting);
    cellular_page::exit(lv_screen_active());
}

void wireless()
{
    CHECK(port.status.data_enabled);
    port.status.data_ready = true;
    cellular_page::enterWireless(lv_screen_active());
    refresh();
    CHECK(label(lv_screen_active(), "Connected") && label(lv_screen_active(), "Waiting"));
    capture("wireless");
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "Mobile settings"));
    CHECK(label(lv_screen_active(), "Mobile data") && label(lv_screen_active(), "Sync time"));
    CHECK(!label(lv_screen_active(), "SMSC"));
    capture("mobile-settings");
    select("Back");
    select("Mobile data");
    CHECK(port.data_requests == 1 && !port.status.data_enabled && !port.status.data_ready);
    CHECK(port.settings.enabled && port.status.sms_ready);
    CHECK(label(focused(), "Off"));
    capture("data-off");
    select("Mobile data");
    CHECK(port.data_requests == 2 && port.status.data_enabled && !port.status.data_ready);
    CHECK(label(focused(), "On"));
    capture("data-wait");
    port.status.data_ready = true;
    refresh();
    CHECK(label(focused(), "Connected"));
    select("Sync time");
    CHECK(port.time_requests == 1 && !port.status.clock_synced);
    port.status.clock_synced = true;
    refresh();
    CHECK(label(focused(), "Synced"));
    capture("time-synced");
    // Simulate a separate settings writer after the page captured its draft.
    const auto previous_port = port.settings.smtp_port;
    port.settings.smtp_port = 2525;
    select("Mobile network");
    CHECK(port.settings.smtp_port == 2525);
    port.settings.smtp_port = previous_port;
    CHECK(!port.settings.enabled && !port.flight_requests && port.status.data_enabled);
    capture("wireless-off");
    select("Mobile network");
    CHECK(port.settings.enabled);
    select("Voicemail");
    CHECK(port.status.voicemail_delay_seconds == 10 && label(lv_screen_active(), "10 sec"));
    capture("voicemail-default");
    select("Enable");
    CHECK(port.status.voicemail_enabled);
    port.status.voicemail_ready = true;
    refresh();
    select("Answer after");
    CHECK(port.status.voicemail_delay_seconds == 15 && label(lv_screen_active(), "15 sec"));
    capture("voicemail");
    select("Back");
    select("Audio gain");
    CHECK(port.settings.speaker_gain == 6 && port.settings.microphone_gain == 6);
    select("Advanced");
    check_bar("Save");
    capture("advanced");
    select("Back");
    select("Airplane mode");
    CHECK(label(focused(), "Cancel"));
    check_bar("Restart", true);
    capture("airplane");
    select("Cancel");
    CHECK(!port.flight_requests);
    select("Airplane mode");
    select("Restart");
    CHECK(port.flight_requests == 1 && port.requested_mode && port.settings.enabled);
    cellular_page::exit(lv_screen_active());
    port.status.airplane_mode = true;
    port.status.enabled = false;
    port.status.clock_synced = false;
    cellular_page::enterWireless(lv_screen_active());
    refresh();
    CHECK(label(lv_screen_active(), "All radios off") && label(lv_screen_active(), "--"));
    capture("wireless-airplane");
    select("Mobile network");
    CHECK(port.settings.enabled && !port.status.enabled);
    select("Sync time");
    CHECK(label(lv_screen_active(), "Connect to 4G first"));
    select("Airplane mode");
    capture("airplane-restore");
    select("Restart");
    CHECK(port.flight_requests == 2 && !port.requested_mode && port.settings.enabled);
    cellular_page::exit(lv_screen_active());
    port.status.airplane_mode = false;
    port.status.enabled = true;
}

void take_message()
{
    CHECK(port.status.voicemail_enabled && port.status.voicemail_ready);
    port.status.call_state = CellularCallState::Incoming;
    std::snprintf(port.status.incoming_number, sizeof(port.status.incoming_number), "+12025550173");
    refresh();
    CHECK(label(lv_layer_top(), "Answer"));
    // The modem reports the pickup and saved message asynchronously.
    port.status.call_state = CellularCallState::Active;
    port.status.taking_message = true;
    refresh();
    advance(500);
    CHECK(label(lv_layer_top(), "Taking message...") && label(focused(), "End"));
    CHECK(!label(lv_layer_top(), "Mute") && !label(lv_layer_top(), "Record"));
    capture("taking-message");
    select("End");
    CHECK(port.hangups == 4);
    port.status.call_state = CellularCallState::Idle;
    port.status.incoming_number[0] = '\0';
    port.status.taking_message = false;
    port.recordings.insert(port.recordings.begin(), "20261218-094100.amr");
    ++port.status.library_revision;
    refresh();
    CHECK(!overlay && lv_indev_get_group(keypad) == app_g);
}

void mail()
{
    cellular_page::enterMail(lv_screen_active());
    refresh();
    CHECK(lv_obj_check_type(focused(), &lv_textarea_class));
    check_bar("Send");
    capture("mail");
    menu_action("Settings");
    CHECK(label(lv_screen_active(), "Mail account"));
    select("Back");
    menu_action("Account");
    check_bar("Save");
    capture("mail-account");
    select("Back");
    touch(200, kBarY);
    CHECK(label(lv_screen_active(), "Account"));
    press(LV_KEY_ESC);
    CHECK(!exiting);
    cellular_page::exit(lv_screen_active());
}
} // namespace

int main(int argc, char** argv)
{
    auto* display = init_display(argc, argv);
    keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(keypad, display);
    lv_indev_set_read_cb(keypad, [](lv_indev_t*, lv_indev_data_t* out)
                         { *out = sample; });
    app_g = lv_group_create();
    set_default_group(app_g);
    port.status.supported = port.status.enabled = port.status.modem_ready = true;
    port.status.sim_ready = port.status.network_registered = port.status.sms_ready = true;
    port.status.ims_registered = port.settings.enabled = true;
    port.status.rssi = 21;
    std::snprintf(port.status.operator_name, sizeof(port.status.operator_name), "Trail Mobile");
    std::snprintf(port.status.service_state, sizeof(port.status.service_state), "READY");
    installCellularPort(&port);
    phone();
    compose_and_reply();
    mail();
    wireless();
    refresh();

    // An incoming call must remain actionable outside the cellular application.
    port.status.call_state = CellularCallState::Incoming;
    refresh();
    advance(500);
    select("Reject");
    CHECK(port.hangups == 2);
    // The shell can restore its own input group before the modem reports idle.
    set_default_group(app_g);
    port.status.call_state = CellularCallState::Idle;
    refresh();
    CHECK(!overlay && lv_indev_get_group(keypad) == app_g);

    // An updated caller ID invalidates a pending block confirmation.
    port.status.call_state = CellularCallState::Incoming;
    std::snprintf(port.status.incoming_number, sizeof(port.status.incoming_number), "+12025550191");
    refresh();
    advance(500);
    select("Block");
    CHECK(label(focused(), "Cancel"));
    std::snprintf(port.status.incoming_number, sizeof(port.status.incoming_number), "+12025550192");
    refresh();
    CHECK(!port.isBlocked("+12025550191") && !port.isBlocked("+12025550192"));
    CHECK(!label(lv_layer_top(), "Cancel"));
    advance(500);
    select("Block");
    advance(500);
    select("Block");
    CHECK(port.isBlocked("+12025550192") && port.hangups == 3);
    port.status.call_state = CellularCallState::Idle;
    refresh();
    CHECK(!overlay && lv_indev_get_group(keypad) == app_g);
    take_message();
    call_library();

#if defined(TRAIL_MATE_LAYOUT_TEST)
    for (unsigned i = static_cast<unsigned>(ui::skin::Route::CellularPhone);
         i <= static_cast<unsigned>(ui::skin::Route::CellularStatus); ++i)
        CHECK(ui::skin::visited[i]);
#endif
    installCellularPort(nullptr);
    set_default_group(nullptr);
    lv_group_delete(app_g);
    lv_indev_delete(keypad);
    lv_indev_delete(pointer);
    lv_display_delete(display);
    lv_deinit();
}
