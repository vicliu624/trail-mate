#include "a7682e_greeting.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/ui/a7682e_cellular_runtime.h"
#include "platform/ui/a7682e_cellular_screen_port.h"
#include "platform/ui/airplane_mode.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/time_runtime.h"
#include "sys/epoch_observation.h"
#include "ui/mono/screens/screen_240x320/cellular_port.h"
#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>

// Each process starts with an empty store or the supplied cold-boot choices.
namespace stored
{
std::optional<bool> cellular, airplane, data;
std::optional<bool> voicemail_enabled;
std::optional<uint32_t> voicemail_delay;
std::optional<int> timezone_profile, timezone_offset;
std::map<std::string, std::string> strings;
std::optional<bool> auto_answer;
std::map<std::string, uint32_t> numbers;
bool fail_recipient = false;
bool fail_write = false;

std::optional<bool>* setting(const char* ns, const char* key)
{
    if (!std::strcmp(ns, "settings") && !std::strcmp(key, "airplane_mode")) return &airplane;
    if (!std::strcmp(ns, "a7682e") && !std::strcmp(key, "auto_answer")) return &auto_answer;
    if (!std::strcmp(ns, "a7682e") && !std::strcmp(key, "enabled")) return &cellular;
    if (!std::strcmp(ns, "a7682e") && !std::strcmp(key, "data_enabled")) return &data;
    if (!std::strcmp(ns, "a7682e") && !std::strcmp(key, "voicemail")) return &voicemail_enabled;
    return nullptr;
}
} // namespace stored

namespace board_clock
{
uint32_t epoch = 0;
unsigned writes = 0;
bool reject_write = false;
sys::EpochSource source = sys::EpochSource::None;
std::optional<int> applied_offset;
} // namespace board_clock

namespace sys
{
uint32_t epoch_seconds_now() { return board_clock::epoch; }
} // namespace sys

namespace platform::esp::boards
{
bool applySystemTimeAndSyncBoardRtc(std::time_t seconds, const char*, sys::EpochSource provenance)
{
    ++board_clock::writes;
    if (board_clock::reject_write) return false;
    board_clock::epoch = static_cast<uint32_t>(seconds);
    board_clock::source = provenance;
    (void)sys::observe_system_epoch(provenance, board_clock::epoch);
    return true;
}
} // namespace platform::esp::boards

namespace platform::ui::time
{
void set_timezone_offset_min(int minutes) { board_clock::applied_offset = minutes; }
} // namespace platform::ui::time

namespace platform::ui::settings_store
{
void begin_change_batch() {}
void end_change_batch() {}
void put_bool(const char* ns, const char* key, bool value)
{
    if (stored::fail_write) return;
    if (auto* field = stored::setting(ns, key)) *field = value;
}
void put_uint(const char* ns, const char* key, uint32_t value)
{
    if (!stored::fail_write && !std::strcmp(ns, "a7682e") && !std::strcmp(key, "vm_delay"))
        stored::voicemail_delay = value;
    else if (!stored::fail_write && !std::strcmp(ns, "a7682e"))
        stored::numbers[key] = value;
}
bool put_string(const char* ns, const char* key, const char* value)
{
    if (stored::fail_write || std::strlen(key) > 15 ||
        (stored::fail_recipient && !std::strcmp(key, "smtp_recipient")))
        return false;
    stored::strings[std::string(ns) + "/" + key] = value;
    return true;
}
bool get_bool(const char* ns, const char* key, bool fallback)
{
    if (const auto* field = stored::setting(ns, key)) return field->value_or(fallback);
    return fallback;
}
uint32_t get_uint(const char* ns, const char* key, uint32_t fallback)
{
    if (!std::strcmp(ns, "a7682e") && !std::strcmp(key, "vm_delay"))
        return stored::voicemail_delay.value_or(fallback);
    if (!std::strcmp(ns, "a7682e") && stored::numbers.count(key)) return stored::numbers.at(key);
    return fallback;
}
int get_int(const char* ns, const char* key, int fallback)
{
    if (std::strcmp(ns, "settings")) return fallback;
    if (!std::strcmp(key, "timezone_profile")) return stored::timezone_profile.value_or(fallback);
    if (!std::strcmp(key, "timezone_offset")) return stored::timezone_offset.value_or(fallback);
    return fallback;
}
bool get_string(const char* ns, const char* key, std::string& value)
{
    const auto found = stored::strings.find(std::string(ns) + "/" + key);
    if (found == stored::strings.end()) return false;
    value = found->second;
    return true;
}
} // namespace platform::ui::settings_store

using namespace platform::ui::a7682e;
namespace flight = platform::ui::airplane_mode;

namespace
{
void check(bool ok, int line, const char* expression)
{
    if (ok) return;
    std::fprintf(stderr, "Line %d failed: %s (state %s, event '%s', pending TX '%s')\n",
                 line, expression, service_state_label(service_state()), status().last_event, modem::tx.c_str());
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__, #expr)

void advance(uint32_t ms)
{
    modem::now += ms;
    tick();
}

void receive(const std::string& bytes)
{
    modem::rx += bytes;
    while (!modem::rx.empty())
    {
        const size_t before = modem::rx.size();
        tick();
        CHECK(modem::rx.size() < before);
    }
}

std::string take_command()
{
    CHECK(!modem::tx.empty());
    CHECK(modem::tx.find('\r') == modem::tx.size() - 1);
    modem::tx.pop_back();
    return std::exchange(modem::tx, std::string{});
}

void wait_for_command()
{
    for (int i = 0; modem::tx.empty() && i < 400; ++i) advance(100);
    CHECK(!modem::tx.empty());
}

constexpr uint32_t kNetworkEpoch = 1797597600U; // 2026-12-18 12:40:00 UTC
constexpr char kClockReply[] = "+CCLK: \"26/12/18,20:40:00+32\"\r\n";
constexpr char kTimeReport[] = "+CTZV: 32,26/12/18,12:40:00\r\n";

void respond(const std::string& cmd, bool registered)
{
    if (cmd == "AT+CPIN?") receive("+CPIN: READY\r\n");
    if (cmd == "AT+CSQ") receive("+CSQ: 17,99\r\n");
    if (cmd == "AT+CIREG?") receive(registered ? "+CIREG: 1,1,15\r\n" : "+CIREG: 1,0,0\r\n");
    if (cmd == "AT+CREG?") receive(registered ? "+CREG: 0,1\r\n" : "+CREG: 0,2\r\n");
    if (cmd == "AT+CGREG?") receive(registered ? "+CGREG: 0,1\r\n" : "+CGREG: 0,2\r\n");
    if (cmd == "AT+CEREG?") receive(registered ? "+CEREG: 0,1\r\n" : "+CEREG: 0,2\r\n");
    if (cmd == "AT+CCLK?") receive(kClockReply);
    if (cmd == "AT+CGACT?") receive(registered ? "+CGACT: 1,1\r\n" : "+CGACT: 1,0\r\n");
    receive("OK\r\n");
}

// Only idle status queries may be completed automatically. Activation and
// every user-initiated command must be explicitly checked by its scenario.
void respond_to_poll(const std::string& cmd, bool registered = true)
{
    CHECK(cmd == "AT+CPIN?" || cmd == "AT+CREG?" || cmd == "AT+CEREG?" ||
          cmd == "AT+CGREG?" || cmd == "AT+CSQ" || cmd == "AT+CIREG?" ||
          cmd == "AT+COPS?" || cmd == "AT+CCLK?" || cmd == "AT+CGACT?");
    respond(cmd, registered);
}

void finish_polls()
{
    for (unsigned i = 0; i < 12 && !modem::tx.empty(); ++i) respond_to_poll(take_command());
    CHECK(modem::tx.empty());
}

void expect_idle_command(const char* expected)
{
    for (unsigned i = 0; i < 15; ++i)
    {
        wait_for_command();
        const auto cmd = take_command();
        if (cmd == expected) return;
        respond_to_poll(cmd);
    }
    CHECK(false);
}

void boot(bool registered = true, unsigned recording_paths = 0)
{
    tick();
    CHECK(!flight::active());
    CHECK(service_state() == ServiceState::Starting);
    CHECK(config().enabled && status().enabled && status().powered);
    CHECK(modem::open && modem::uart_starts == 1 && modem::power_requests > 0);
    wait_for_command();
    CHECK(take_command() == "AT");
    receive("OK\r\n");
    bool pdu = false, direct = false, automatic_zone = false, zone_reports = false;
    bool recording_probe = false;
    for (int i = 0; i < 40 && service_state() != ServiceState::Ready; ++i)
    {
        wait_for_command();
        const auto cmd = take_command();
        if (cmd == "AT+CMGF=0") pdu = true;
        if (cmd == "AT+CNMI=2,2,0,0,0") direct = true;
        if (cmd == "AT+CTZU=1") automatic_zone = true;
        if (cmd == "AT+CTZR=1") zone_reports = true;
        if (cmd == "AT+CREC=?")
        {
            recording_probe = true;
            if (recording_paths)
                receive("+CREC: (0-" + std::to_string(recording_paths) + "),\"FILEPATH\"\r\n");
        }
        CHECK(cmd != "AT+CGACT=1,1" && cmd != "AT+CGACT=0,1");
        respond(cmd, registered);
    }
    CHECK(service_state() == ServiceState::Ready);
    CHECK(status().modem_ready && status().sim_ready);
    CHECK(pdu && direct);
    CHECK(automatic_zone && zone_reports);
    CHECK(recording_probe);
    if (registered) CHECK(status().sms_ready);
    CHECK(status().network_registered == registered);
}

constexpr char kIncomingPdu[] = "000405912143F500006221812143650005C8329BFD06";
constexpr char kSubmitPdu[] = "00010005912143F5000005C8329BFD06";

void late_registration()
{
    boot(false);
    CHECK(!dial("+12345"));
    CHECK(!send_sms("+12345", "Hello"));
    CHECK(modem::tx.empty());
    // An LTE-only registration on the device must permit calls and SMS even
    // if circuit-switched registration is unavailable.
    receive("+CREG: 0,0\r\n+CEREG: 0,1\r\n+CIREG: 1,1,15\r\n");
    CHECK(status().ims_registered);
    CHECK(status().network_registered && status().sms_ready);
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("BUSY\r\n");
    receive("+CEREG: 5,\"1A2B\",\"FCAB0001\",7\r\n");
    CHECK(status().network_registered);
    receive("+CEREG: 2\r\n");
    CHECK(!status().network_registered);
    CHECK(!status().ims_registered);
    receive("+CREG: 2,1,\"1A2B\",\"0001\",7\r\n");
    CHECK(status().network_registered);
    receive("+CPIN: NOT READY\r\n");
    CHECK(!status().sim_ready);
    CHECK(!dial("+12345"));
    CHECK(!send_sms("+12345", "Hello"));
}

void outgoing()
{
    boot();
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Dialing);
    CHECK(!dial("+67890"));
    receive("VOICE CALL: BEGIN\r\n");
    CHECK(status().call_state == CallState::Active);
    receive("VOICE CALL: END: 000012\r\n");
    CHECK(status().call_state == CallState::Idle);
    CHECK(dial("12345"));
    CHECK(take_command() == "ATD12345;");
    receive("BUSY\r\n");
    CHECK(status().call_state == CallState::Idle);
}

void incoming()
{
    boot();
    receive("RI");
    receive("NG\r\n+CLIP: \"+12345\",145\r\n");
    CHECK(status().call_state == CallState::Incoming);
    CHECK(std::strcmp(status().incoming_number, "+12345") == 0);
    CHECK(answer());
    CHECK(take_command() == "ATA");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Active);
    CHECK(hang_up());
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Idle);
    CHECK(!status().incoming_number[0]);
    receive("RING\r\n");
    CHECK(hang_up());
    CHECK(take_command() == "AT+CHUP");
    receive("NO CARRIER\r\nOK\r\n");
    CHECK(status().call_state == CallState::Idle);
    CHECK(!answer());
}

void auto_answer()
{
    boot();
    static Config settings = config();
    settings.auto_answer = true;
    CHECK(save_config(settings));
    receive("RING\r\n");
    CHECK(take_command() == "ATA");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Active);
    receive("NO CARRIER\r\n");
    CHECK(status().call_state == CallState::Idle);
}

void connect_call()
{
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("OK\r\nVOICE CALL: BEGIN\r\n");
    CHECK(status().call_state == CallState::Active);
}

void mute_controls()
{
    boot();
    CHECK(!status().muted && !set_muted(true));
    connect_call();
    CHECK(set_muted(true));
    CHECK(take_command() == "AT+CMUT=1");
    CHECK(!status().muted);
    receive("ERROR\r\n");
    CHECK(!status().muted);
    CHECK(set_muted(true));
    CHECK(take_command() == "AT+CMUT=1");
    receive("OK\r\n");
    CHECK(status().muted);
    CHECK(set_muted(false));
    CHECK(take_command() == "AT+CMUT=0");
    receive("OK\r\n");
    CHECK(!status().muted);
    CHECK(set_muted(true));
    CHECK(take_command() == "AT+CMUT=1");
    receive("OK\r\nNO CARRIER\r\n");
    CHECK(status().call_state == CallState::Idle);
    wait_for_command();
    CHECK(take_command() == "AT+CMUT=0");
    receive("OK\r\n");
    CHECK(!status().muted);
    connect_call();
    CHECK(!status().muted);
}

constexpr char kDomestic[] = "13800000000";
constexpr char kInternational[] = "+8613800000000";
constexpr char kBlockedClip[] = "+CLIP: \"+8613800000000\",145\r\n";

void blocked_numbers()
{
    boot();
    CHECK(!set_blocked("", true) && !set_blocked("12\rAT", true));
    CHECK(!is_blocked(kInternational));
    CHECK(set_blocked(kDomestic, true));
    CHECK(is_blocked(kInternational) && is_blocked(kDomestic));
    CHECK(!is_blocked("800000000") && !is_blocked("+9913800000000"));
    CHECK(!is_blocked("13800000001"));
    CHECK(!stored::strings.at("a7682e/blocked").empty());
    char value[40]{};
    CHECK(read_blocked(0, value, sizeof(value)) && is_blocked(value));
    CHECK(!read_blocked(1, value, sizeof(value)));
    CHECK(!read_blocked(0, value, 3));
    stored::fail_write = true;
    CHECK(!set_blocked(kInternational, false));
    CHECK(is_blocked(kDomestic));
    stored::fail_write = false;
    CHECK(set_blocked(kInternational, false));
    CHECK(!is_blocked(kDomestic) && !read_blocked(0, value, sizeof(value)));
    CHECK(modem::tx.empty());
}

void blocked_auto()
{
    boot();
    static Config settings = config();
    settings.auto_answer = true;
    CHECK(save_config(settings));
    CHECK(set_blocked(kDomestic, true));
    receive("RING\r\n");
    CHECK(modem::tx.empty());
    receive(kBlockedClip);
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\nNO CARRIER\r\n");
    CHECK(status().call_state == CallState::Idle && modem::tx.empty());
    // A different country code with the same trailing digits is allowed.
    receive("RING\r\n");
    CHECK(modem::tx.empty());
    receive("+CLIP: \"+9913800000000\",145\r\n");
    CHECK(take_command() == "ATA");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Active);
    receive("NO CARRIER\r\n");
    CHECK(set_blocked(kDomestic, false));
    receive("RING\r\n");
    CHECK(take_command() == "ATA");
}

void blocked_waiting()
{
    boot();
    CHECK(set_blocked(kDomestic, true));
    CHECK(send_sms("+12345", "Hello"));
    CHECK(take_command() == "AT+CMGS=15");
    receive("> ");
    CHECK(modem::tx == std::string(kSubmitPdu) + '\x1a');
    modem::tx.clear();
    receive("\r\nRING\r\n");
    receive(kBlockedClip);
    CHECK(modem::tx.empty());
    receive("+CMGS: 1\r\nOK\r\n");
    CHECK(take_command() == "AT+CHUP");
    CHECK(!std::strcmp(status().sms_event, "SMS submitted"));
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Idle);
}

constexpr char kCaller[] = "RING\r\n+CLIP: \"+12345\",145\r\n";
constexpr char kGreetingQuery[] = "AT+FSATTRI=\"C:/TMHELLO.amr\"";
constexpr char kGreetingPlay[] = "AT+CCMXPLAY=\"C:/TMHELLO.amr\",1,0";
constexpr size_t kGreetingSize = sizeof(voicemail::greeting);

void prepare_voicemail(bool upload = false)
{
    if (!status().voicemail_enabled) CHECK(set_voicemail_enabled(true));
    CHECK(status().voicemail_enabled && stored::voicemail_enabled == true);
    expect_idle_command(kGreetingQuery);
    CHECK(!status().voicemail_ready);
    if (upload)
    {
        receive("ERROR\r\n");
        const auto transfer = "AT+CFTRANRX=\"C:/TMHELLO.amr\"," + std::to_string(kGreetingSize);
        expect_idle_command(transfer.c_str());
        receive("> ");
        CHECK(modem::tx.size() <= 64);
        for (size_t i = 0; i < kGreetingSize && modem::tx.size() < kGreetingSize; ++i)
        {
            const auto before = modem::tx.size();
            advance(1);
            CHECK(modem::tx.size() <= before + 64);
        }
        CHECK(modem::tx.size() == kGreetingSize);
        CHECK(!std::memcmp(modem::tx.data(), voicemail::greeting, kGreetingSize));
        CHECK(!status().voicemail_ready);
        modem::tx.clear();
        receive("\r\nOK\r\n");
    }
    else
    {
        receive("+FSATTRI: " + std::to_string(kGreetingSize) + "\r\nOK\r\n");
    }
    CHECK(status().voicemail_ready);
}

// Keep CLCC polls realistic without allowing an early answer or recording.
void wait_ringing(unsigned ms)
{
    while (ms)
    {
        const unsigned step = ms < 100 ? ms : 100;
        advance(step);
        ms -= step;
        if (!modem::tx.empty())
        {
            CHECK(take_command() == "AT+CLCC");
            receive("+CLCC: 1,1,4,0,0,\"+12345\",145\r\nOK\r\n");
        }
        CHECK(status().call_state == CallState::Incoming && !status().taking_message);
    }
}

void start_greeting()
{
    receive(kCaller);
    wait_ringing(status().voicemail_delay_seconds * 1000U - 1);
    advance(1);
    CHECK(take_command() == "AT+CMUT=1");
    receive("OK\r\n");
    CHECK(status().muted && take_command() == "ATA");
    receive("OK\r\n");
    CHECK(status().taking_message && !status().recording);
    CHECK(take_command() == kGreetingPlay);
}

std::string start_message(bool acknowledge = true)
{
    start_greeting();
    receive("OK\r\n+AUDIOSTATE: audio play\r\n");
    CHECK(!status().recording && modem::tx.empty());
    receive("+AUDIOSTATE: audio play stop\r\n");
    const auto cmd = take_command();
    const std::string prefix = "AT+CREC=2,\"C:/";
    CHECK(cmd.find(prefix + "TM") == 0 && cmd.back() == '"');
    const auto name = cmd.substr(prefix.size(), cmd.size() - prefix.size() - 1);
    CHECK(name.size() == 14 && name.substr(10) == ".amr");
    CHECK(name.find_first_not_of("0123456789ABCDEF", 2) == 10);
    if (acknowledge)
    {
        receive("+CREC: 2\r\n");
        CHECK(!status().recording);
        receive("OK\r\n");
        CHECK(status().recording && status().taking_message);
    }
    return name;
}

void finish_message(bool limit = false)
{
    if (limit)
    {
        for (int i = 0; i < 59; ++i)
        {
            advance(1000);
            if (!modem::tx.empty())
            {
                CHECK(take_command() == "AT+CLCC");
                receive("+CLCC: 1,1,0,0,0,\"+12345\",145\r\nOK\r\n");
            }
            CHECK(status().recording);
        }
        advance(1000);
    }
    else receive("NO CARRIER\r\n");
    CHECK(take_command() == "AT+CREC=0");
    receive("+CREC: 0\r\nOK\r\n");
    if (limit)
    {
        CHECK(take_command() == "AT+CHUP");
        receive("OK\r\n");
    }
    CHECK(take_command() == "AT+CMUT=0");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Idle && !status().muted && !status().recording);
    CHECK(!status().taking_message);
    finish_polls();
}

void voicemail_unsupported()
{
    boot();
    CHECK(!status().voicemail_enabled && !status().recording_supported);
    CHECK(set_voicemail_enabled(true));
    tick();
    CHECK(!status().voicemail_ready && modem::tx.empty());
    receive(kCaller);
    wait_ringing(11000);
    CHECK(answer() && take_command() == "ATA");
    receive("OK\r\n");
    CHECK(!status().taking_message && !status().recording);
}

void voicemail_delay()
{
    boot(true, 3);
    CHECK(status().voicemail_delay_seconds == 10);
    CHECK(!set_voicemail_delay(0) && !set_voicemail_delay(9) && !set_voicemail_delay(61));
    stored::fail_write = true;
    CHECK(!set_voicemail_enabled(true) && !set_voicemail_delay(20));
    CHECK(!status().voicemail_enabled && status().voicemail_delay_seconds == 10);
    stored::fail_write = false;
    for (const auto seconds : {5, 10, 15, 20, 25, 30, 45, 60})
    {
        CHECK(set_voicemail_delay(seconds));
        CHECK(stored::voicemail_delay == seconds && status().voicemail_delay_seconds == seconds);
    }
    CHECK(set_voicemail_delay(15));
    prepare_voicemail();
    start_message();
    finish_message();
    CHECK(set_voicemail_enabled(false));
    CHECK(!status().voicemail_enabled && stored::voicemail_enabled == false);
}

void voicemail_upload()
{
    boot(true, 2);
    CHECK(modem::tx.empty() && !status().voicemail_enabled);
    prepare_voicemail(true);
}

void voicemail_greeting_failure()
{
    boot(true, 2);
    prepare_voicemail();
    start_greeting();
    receive("ERROR\r\n");
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\n");
    CHECK(take_command() == "AT+CMUT=0");
    receive("OK\r\n");
    char file[40]{};
    CHECK(!status().muted && !status().taking_message && !read_recording(0, file, sizeof(file)));
}

void voicemail_manual()
{
    boot(true, 3);
    static Config settings = config();
    settings.auto_answer = true;
    CHECK(save_config(settings));
    prepare_voicemail();
    receive(kCaller);
    wait_ringing(3900);
    CHECK(answer() && take_command() == "ATA");
    receive("OK\r\n");
    advance(11000);
    CHECK(take_command() == "AT+CLCC");
    receive("+CLCC: 1,1,0,0,0,\"+12345\",145\r\nOK\r\n");
    CHECK(!status().taking_message && !status().recording && !status().muted && modem::tx.empty());
}

void voicemail_reject()
{
    boot(true, 2);
    prepare_voicemail();
    receive(kCaller);
    CHECK(hang_up() && take_command() == "AT+CHUP");
    receive("OK\r\n");
    advance(11000);
    finish_polls();
    CHECK(status().call_state == CallState::Idle && modem::tx.empty());
}

void voicemail_blocked()
{
    boot(true, 2);
    prepare_voicemail();
    CHECK(set_blocked("+12345", true));
    receive(kCaller);
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\n");
    advance(11000);
    finish_polls();
    CHECK(status().call_state == CallState::Idle && modem::tx.empty());
}

void voicemail_short()
{
    boot(true, 2);
    prepare_voicemail();
    receive(kCaller);
    wait_ringing(9999);
    receive("NO CARRIER\r\n");
    advance(1000);
    finish_polls();
    CHECK(!status().taking_message && modem::tx.empty());
}

void voicemail_mute_failure()
{
    boot(true, 2);
    prepare_voicemail();
    receive(kCaller);
    wait_ringing(9999);
    advance(1);
    CHECK(take_command() == "AT+CMUT=1");
    receive("ERROR\r\n");
    wait_ringing(3000);
    CHECK(!status().muted && !status().voicemail_ready);
    CHECK(status().call_state == CallState::Incoming && !status().taking_message);
}

void voicemail_upload_rejected()
{
    boot(true, 2);
    CHECK(set_voicemail_enabled(true));
    expect_idle_command(kGreetingQuery);
    receive("ERROR\r\n");
    const auto transfer = "AT+CFTRANRX=\"C:/TMHELLO.amr\"," + std::to_string(kGreetingSize);
    expect_idle_command(transfer.c_str());
    receive("ERROR\r\n");
    CHECK(!status().voicemail_ready);
    receive(kCaller);
    wait_ringing(11000);
    CHECK(!status().taking_message);
}

void voicemail_saved()
{
    stored::strings["a7682e/recordings"] = "TM00000004.amr";
    stored::strings["a7682e/TM00000004.amr"] = "1797597600,+12345";
    boot(true, 2);
    char number[40]{};
    uint32_t utc = 0;
    CHECK(!status().voicemail_enabled);
    CHECK(read_voice_sender(0, number, sizeof(number)) && !std::strcmp(number, "+12345"));
    CHECK(read_voice_time(0, utc) && utc == kNetworkEpoch);
    CHECK(play_recording(0));
    CHECK(take_command() == "AT+CCMXPLAY=\"C:/TM00000004.amr\",0,0");
    receive("OK\r\n+AUDIOSTATE: audio play stop\r\n");
    CHECK(!status().playing);
    CHECK(delete_recording(0) && take_command() == "AT+FSDEL=\"C:/TM00000004.amr\"");
    receive("OK\r\n");
    CHECK(!read_voice_time(0, utc) && !read_voice_sender(0, number, sizeof(number)));
    CHECK(stored::strings.at("a7682e/TM00000004.amr").empty());
}

void voicemail_remote()
{
    boot(true, 3);
    prepare_voicemail();
    board_clock::epoch = kNetworkEpoch;
    const auto first = start_message();
    CHECK(!play_recording(0) && !set_voicemail_enabled(false));
    finish_message();
    char file[40]{}, number[40]{};
    uint32_t sec = 0;
    CHECK(read_recording(0, file, sizeof(file)) && first == file);
    CHECK(read_voice_sender(0, number, sizeof(number)) && !std::strcmp(number, "+12345"));
    CHECK(read_voice_time(0, sec) && sec == kNetworkEpoch);
    CHECK(stored::strings.at("a7682e/" + first) == "1797597600,+12345");
    CHECK(!read_recording(0, file, 3) && !read_voice_sender(0, number, 3));
    const auto second = start_message();
    CHECK(first != second);
    finish_message();
    CHECK(read_recording(0, file, sizeof(file)) && second == file);
    CHECK(read_recording(1, file, sizeof(file)) && first == file);
    CHECK(!read_recording(2, file, sizeof(file)));
}

void voicemail_limit()
{
    boot(true, 2);
    prepare_voicemail();
    const auto name = start_message();
    finish_message(true);
    char file[40]{};
    CHECK(read_recording(0, file, sizeof(file)) && name == file);
}

void voicemail_error()
{
    boot(true, 2);
    prepare_voicemail();
    start_message(false);
    receive("+CREC: 2\r\nERROR\r\n");
    CHECK(!status().recording);
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\n");
    CHECK(take_command() == "AT+CMUT=0");
    receive("OK\r\n");
    char file[40]{};
    CHECK(!status().recording && !read_recording(0, file, sizeof(file)));
}

void saved_calls()
{
    stored::strings["a7682e/blocked"] = "+8613800000000\nunlisted\n+12345";
    stored::strings["a7682e/recordings"] = "other.amr\nTM00000009.amr\n../../old.amr\nTM11111111.wav";
    stored::strings["a7682e/rec_seq"] = "9";
    stored::voicemail_enabled = true;
    stored::voicemail_delay = 5;
    boot(true, 3);
    CHECK(status().voicemail_delay_seconds == 5);
    prepare_voicemail();
    CHECK(is_blocked(kDomestic) && is_blocked("008613800000000"));
    CHECK(is_blocked("+12345") && !is_blocked("1234"));
    char file[40]{};
    CHECK(read_recording(0, file, sizeof(file)) && !std::strcmp(file, "TM00000009.amr"));
    CHECK(!read_recording(1, file, sizeof(file)));
    CHECK(!play_recording(1) && !delete_recording(1) && modem::tx.empty());
    CHECK(set_blocked("+12345", false));
    uint32_t epoch = 0;
    CHECK(!read_voice_sender(0, file, sizeof(file)) && !read_voice_time(0, epoch));
    CHECK(start_message() == "TM0000000A.amr");
    finish_message();
    CHECK(stored::strings.at("a7682e/rec_seq") == "10");
    CHECK(stored::strings.at("a7682e/recordings") == "TM0000000A.amr\nTM00000009.amr");
}

void recording_library()
{
    boot(true, 3);
    CHECK(!play_recording(0) && !delete_recording(0));
    prepare_voicemail();
    const auto name = start_message();
    CHECK(!play_recording(0));
    finish_message();
    const auto play = "AT+CCMXPLAY=\"C:/" + name + "\",0,0";
    CHECK(play_recording(0) && take_command() == play);
    CHECK(!status().playing);
    receive("+CCMXPLAY:\r\nOK\r\n+AUDIOSTATE: audio play\r\n");
    CHECK(status().playing);
    receive("+AUDIOSTATE: audio play stop\r\n");
    CHECK(!status().playing);
    CHECK(play_recording(0) && take_command() == play);
    receive("OK\r\n");
    CHECK(status().playing && stop_playback());
    CHECK(take_command() == "AT+CCMXSTOP");
    receive("+CCMXSTOP:\r\nOK\r\n+AUDIOSTATE: audio play stop\r\n");
    CHECK(!status().playing);
    const auto remove = "AT+FSDEL=\"C:/" + name + "\"";
    CHECK(delete_recording(0) && take_command() == remove);
    receive("ERROR\r\n");
    char file[40]{};
    CHECK(read_recording(0, file, sizeof(file)) && name == file);
    CHECK(delete_recording(0) && take_command() == remove);
    receive("OK\r\n");
    CHECK(!read_recording(0, file, sizeof(file)));
    CHECK(!play_recording(0) && modem::tx.empty());
}

void check_call_list()
{
    boot();
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("OK\r\n");
    wait_for_command();
    CHECK(take_command() == "AT+CLCC");
    receive("+CLCC: 1,0,0,0,0,\"+12345\",145\r\nOK\r\n");
    CHECK(status().call_state == CallState::Active);
    wait_for_command();
    CHECK(take_command() == "AT+CLCC");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Idle);
}

void recents()
{
    namespace screen = ui::mono::screens::screen_240x320;
    using Kind = screen::CellularCallKind;
    boot();
    install_screen_240x320_port();
    auto* port = screen::cellularPort();
    char number[40]{};
    Kind kind{};
    CHECK(!port->readCall(0, number, sizeof(number), kind));
    CHECK(port->dial("+111"));
    CHECK(take_command() == "ATD+111;");
    receive("OK\r\nVOICE CALL: BEGIN\r\nNO CARRIER\r\n");
    receive("RING\r\n+CLIP: \"+222\",145\r\n");
    CHECK(port->answer());
    CHECK(take_command() == "ATA");
    receive("OK\r\nNO CARRIER\r\n");
    receive("RING\r\n+CLIP: \"+333\",145\r\nNO CARRIER\r\n");
    receive("RING\r\n+CLIP: \"+444\",145\r\n");
    CHECK(port->hangUp());
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\nNO CARRIER\r\n");

    static screen::CellularStatus view;
    port->readStatus(view);
    CHECK(view.call_count == 4);
    auto check_record = [&](size_t offset, const char* expected, Kind expected_kind)
    {
        CHECK(port->readCall(offset, number, sizeof(number), kind));
        CHECK(!std::strcmp(number, expected) && kind == expected_kind);
    };
    check_record(3, "+111", Kind::Outgoing);
    check_record(2, "+222", Kind::Incoming);
    check_record(1, "+333", Kind::Missed);
    CHECK(port->dial(number));
    CHECK(take_command() == "ATD+333;");
    receive("BUSY\r\n");
    check_record(1, "+444", Kind::Rejected);
    receive("RING\r\nNO CARRIER\r\n");
    check_record(0, "", Kind::Missed);
    check_record(1, "+333", Kind::Outgoing);
    check_record(4, "+222", Kind::Incoming);
    CHECK(!port->readCall(5, number, sizeof(number), kind));
    CHECK(!port->readCall(1, number, 3, kind));
}

void submit()
{
    CHECK(send_sms("+12345", "Hello"));
    CHECK(take_command() == "AT+CMGS=15");
    receive("\r\n");
    CHECK(modem::tx.empty());
    receive("> ");
    CHECK(modem::tx == std::string(kSubmitPdu) + '\x1a');
    modem::tx.clear();
}

void automatic_clock()
{
    boot();
    const auto start = modem::now;
    expect_idle_command("AT+CCLK?");
    CHECK(modem::now - start < 10000U);
    receive(kClockReply);
    CHECK(board_clock::writes == 0 && !status().clock_synced);
    receive("OK\r\n");
    CHECK(board_clock::writes == 1 && board_clock::epoch == kNetworkEpoch);
    CHECK(status().clock_synced);
    CHECK(board_clock::applied_offset == 480);
    // CCLK may only reflect the modem RTC. It can supply the display time
    // without manufacturing a fresh network observation.
    CHECK(board_clock::source == sys::EpochSource::None);
    CHECK(!sys::has_fresh_epoch_observation(kNetworkEpoch));
}

void manual_clock()
{
    stored::timezone_profile = 5;
    stored::timezone_offset = -300;
    boot();
    CHECK(request_time_sync());
    tick();
    CHECK(take_command() == "AT+CCLK?");
    receive(kClockReply);
    receive("ERROR\r\n");
    CHECK(board_clock::writes == 0 && !status().clock_synced);
    CHECK(!board_clock::applied_offset.has_value());

    CHECK(request_time_sync());
    tick();
    CHECK(take_command() == "AT+CCLK?");
    receive("+CCLK: \"26/02/30,20:40:00+32\"\r\nOK\r\n");
    CHECK(board_clock::writes == 0 && !status().clock_synced);
    CHECK(request_time_sync());
    tick();
    CHECK(take_command() == "AT+CCLK?");
    receive("+CCLK: \"70/01/01,00:00:00+00\"\r\nOK\r\n");
    CHECK(board_clock::writes == 0 && !status().clock_synced);
    CHECK(request_time_sync());
    tick();
    CHECK(take_command() == "AT+CCLK?");
    receive(kClockReply);
    receive("OK\r\n");
    CHECK(status().clock_synced && board_clock::epoch == kNetworkEpoch);
    CHECK(!board_clock::applied_offset.has_value());
}

void network_time()
{
    boot();
    submit();
    receive("\r\n+CTZV: 32,26/12/18,12:");
    CHECK(board_clock::writes == 0);
    receive("40:00\r\n");
    CHECK(board_clock::epoch == kNetworkEpoch && board_clock::source == sys::EpochSource::Network);
    CHECK(status().clock_synced && board_clock::applied_offset == 480);
    sys::EpochObservation observed;
    CHECK(sys::has_fresh_epoch_observation(kNetworkEpoch, &observed));
    CHECK(observed.source == sys::EpochSource::Network);
    receive("+CMGS: 10\r\nOK\r\n");
    CHECK(!std::strcmp(status().sms_event, "SMS submitted"));
}

void fresh_clock()
{
    board_clock::epoch = kNetworkEpoch - 60;
    CHECK(sys::observe_system_epoch(sys::EpochSource::Gnss, board_clock::epoch));
    boot();
    receive(kTimeReport);
    CHECK(board_clock::writes == 0 && board_clock::epoch == kNetworkEpoch - 60);
    sys::EpochObservation observed;
    CHECK(sys::has_fresh_epoch_observation(board_clock::epoch, &observed));
    CHECK(observed.source == sys::EpochSource::Gnss);
}

void clock_write_failure()
{
    board_clock::reject_write = true;
    boot();
    receive(kTimeReport);
    CHECK(board_clock::writes == 1 && board_clock::epoch == 0 && !status().clock_synced);
    CHECK(!board_clock::applied_offset.has_value());
    board_clock::reject_write = false;
    receive(kTimeReport);
    CHECK(board_clock::writes == 2 && status().clock_synced && board_clock::epoch == kNetworkEpoch);
}

void data_activation()
{
    boot();
    CHECK(status().data_enabled && !status().data_ready);
    const auto start = modem::now;
    expect_idle_command("AT+CGACT?");
    CHECK(modem::now - start < 10000U);
    receive("+CGACT: 1,0\r\n+CGACT: 2,1\r\n");
    CHECK(!status().data_ready && modem::tx.empty());
    receive("OK\r\n");
    expect_idle_command("AT+CGACT=1,1");
    receive("OK\r\n");
    CHECK(!status().data_ready);
    expect_idle_command("AT+CGACT?");
    receive("+CGACT: 1,1\r\n+CGACT: 2,0\r\nOK\r\n");
    CHECK(status().data_ready);
    finish_polls();
    // Turning off application data must leave the LTE voice/SMS bearer alone.
    stored::fail_write = true;
    CHECK(!set_data_enabled(false));
    CHECK(status().data_enabled && status().data_ready);
    stored::fail_write = false;
    CHECK(set_data_enabled(false));
    CHECK(!status().data_enabled && !status().data_ready && stored::data == false);
    CHECK(status().network_registered && status().sms_ready && modem::tx.empty());
    submit();
    receive("\r\n+CMGS: 0\r\nOK\r\n");
    CHECK(!std::strcmp(status().sms_event, "SMS submitted"));
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("BUSY\r\n");
}

void data_opt_out()
{
    stored::data = false;
    boot();
    CHECK(!status().data_enabled && !status().data_ready);
    static Config credentials = config();
    std::snprintf(credentials.smtp_host, sizeof(credentials.smtp_host), "example.test");
    std::snprintf(credentials.smtp_user, sizeof(credentials.smtp_user), "demo");
    std::snprintf(credentials.smtp_password, sizeof(credentials.smtp_password), "dummy");
    std::snprintf(credentials.smtp_from, sizeof(credentials.smtp_from), "demo@example.test");
    CHECK(save_config(credentials));
    CHECK(!send_email("test@example.test", "Subject", "Sample"));
    CHECK(modem::tx.empty());
    for (int i = 0; i < 35; ++i)
    {
        advance(1000);
        finish_polls();
        CHECK(!status().data_ready);
    }
    CHECK(set_data_enabled(true));
    CHECK(status().data_enabled && stored::data == true);
    expect_idle_command("AT+CGACT?");
    receive("+CGACT: 1,1\r\nOK\r\n");
    CHECK(status().data_ready);
}

void data_recovery()
{
    boot();
    expect_idle_command("AT+CGACT?");
    // Ignore unrelated contexts and failed queries, even if an incomplete
    // response contained an inactive context 1 before the error.
    receive("+CGACT: 2,0\r\nOK\r\n");
    CHECK(!status().data_ready);
    expect_idle_command("AT+CGACT?");
    receive("+CGACT: 1,0\r\nERROR\r\n");
    CHECK(!status().data_ready);
    const auto failed_at = modem::now;
    expect_idle_command("AT+CGACT?");
    CHECK(modem::now - failed_at >= 30000U);
    receive("+CGACT: 1,1\r\nOK\r\n");
    CHECK(status().data_ready);
    receive("+CPIN: NOT READY\r\n");
    CHECK(!status().data_ready && !status().network_registered);
}

void data_unregistered()
{
    boot(false);
    CHECK(!request_time_sync());
    for (int i = 0; i < 35; ++i)
    {
        advance(1000);
        for (unsigned j = 0; j < 10 && !modem::tx.empty(); ++j)
        {
            const auto cmd = take_command();
            CHECK(cmd != "AT+CCLK?" && cmd != "AT+CGACT?");
            respond_to_poll(cmd, false);
        }
        CHECK(!status().data_ready && !status().network_registered);
    }
    receive("+CEREG: 0,1\r\n");
    expect_idle_command("AT+CGACT?");
    receive("+CGACT: 1,1\r\nOK\r\n");
    CHECK(status().data_ready);
}

void sms_submit()
{
    boot();
    submit();
    receive("\r\nNO CARRIER\r\n+CMGS: 42\r\n");
    CHECK(!send_sms("+12345", "Hello"));
    receive("OK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS submitted") == 0);
    submit();
    receive("\r\nOK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS submitted") != 0);
    submit();
    receive("\r\n+CMS ERROR: 500\r\n");
    CHECK(std::strcmp(status().sms_event, "+CMS ERROR: 500") == 0);
}

void sms_timeout()
{
    boot();
    submit();
    advance(61000);
    CHECK(std::strcmp(status().sms_event, "SMS unconfirmed") == 0);
    CHECK(!send_sms("+12345", "Hello"));
    receive("\r\n+CMGS: 19\r\nOK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS unconfirmed") == 0);
    // A delayed network poll may become due while the modem has been busy.
    finish_polls();
    submit();
    receive("\r\n+CMGS: 0\r\nOK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS submitted") == 0);
}

void interleaved_calls()
{
    boot();
    submit();
    receive("\r\nRING\r\n");
    CHECK(answer() && modem::tx.empty());
    receive("+CMGS: 10\r\nOK\r\n");
    CHECK(take_command() == "ATA");
    CHECK(std::strcmp(status().sms_event, "SMS submitted") == 0);
    receive("OK\r\nNO CARRIER\r\n");
    CHECK(status().call_state == CallState::Idle);

    // A caller that left before the modem became available must not cause
    // the next unrelated call to be answered.
    submit();
    receive("\r\nRING\r\n");
    CHECK(answer());
    receive("NO CARRIER\r\n+CMGS: 11\r\nOK\r\nRING\r\n");
    CHECK(status().call_state == CallState::Incoming && modem::tx.empty());
    receive("NO CARRIER\r\n");
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    CHECK(hang_up() && modem::tx.empty());
    receive("OK\r\n");
    CHECK(take_command() == "AT+CHUP");
    receive("OK\r\n");
    CHECK(status().call_state == CallState::Idle);
}

void prompt_timeout()
{
    boot();
    CHECK(send_sms("+12345", "Hello"));
    CHECK(take_command() == "AT+CMGS=15");
    advance(15001);
    CHECK(modem::tx == "\x1b");
    modem::tx.clear();
    receive("\r\nOK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS prompt timeout") == 0);
    finish_polls();
    submit();
    receive("\r\n+CMGS: 21\r\nOK\r\n");
    CHECK(std::strcmp(status().sms_event, "SMS submitted") == 0);
}

void expect_inbox()
{
    CHECK(status().received_sms_count == 1);
    CHECK(std::strcmp(status().last_sms_sender, "+12345") == 0);
    CHECK(std::strcmp(status().last_sms_body, "Hello") == 0);
}

void sms_direct()
{
    boot();
    receive("+CMT: ,21\r\n");
    CHECK(status().received_sms_count == 0);
    receive(std::string(kIncomingPdu, 12));
    CHECK(status().received_sms_count == 0);
    receive(std::string(kIncomingPdu + 12) + "\r\n");
    expect_inbox();
    receive("+CMT: ,21\r\nABCD\r\n");
    expect_inbox();

    // Seventy UCS-2 characters span 314 wire bytes and 210 UTF-8 bytes.
    std::string frame = "+CMT: 156\r\n000405912143F50008622181214365008C";
    std::string expected;
    for (int i = 0; i < 70; ++i)
    {
        frame += "4E2D";
        expected += u8"\u4E2D";
    }
    receive(frame + "\r\n");
    CHECK(status().received_sms_count == 2);
    CHECK(expected == status().last_sms_body);
    receive("RING\r\n");
    CHECK(status().call_state == CallState::Incoming);
}

void sms_storage()
{
    boot();
    receive("+CMTI: \"SM\",7\r\n");
    wait_for_command();
    if (modem::tx.find("AT+CPMS=") == 0)
    {
        CHECK(take_command().find("AT+CPMS=\"SM\"") == 0);
        receive("+CPMS: 1,25,1,25,1,25\r\nOK\r\n");
        wait_for_command();
    }
    CHECK(take_command() == "AT+CMGR=7");
    receive(std::string("+CMGR: 0,,21\r\n") + kIncomingPdu + "\r\nOK\r\n");
    expect_inbox();
}

void inbox_reply()
{
    namespace screen = ui::mono::screens::screen_240x320;
    boot();
    install_screen_240x320_port();
    auto* port = screen::cellularPort();
    CHECK(port);
    static screen::CellularStatus view;
    for (char digit = '0'; digit <= '5'; ++digit)
    {
        std::string pdu = kIncomingPdu;
        pdu[13] = digit; // Low nibble of the last semi-octet pair in the sender.
        receive("+CMT: ,21\r\n" + pdu + "\r\n");
    }
    port->readStatus(view);
    CHECK(view.sms_ready && view.received_sms_count == 6);
    CHECK(std::strcmp(view.last_sms_sender, "+12345") == 0);
    auto read = [&](size_t offset)
    {
        return port->readSms(offset, view.last_sms_sender, sizeof(view.last_sms_sender),
                             view.last_sms_body, sizeof(view.last_sms_body));
    };
    CHECK(!read(5));
    CHECK(read(4) && std::strcmp(view.last_sms_sender, "+12341") == 0);
    CHECK(read(0) && std::strcmp(view.last_sms_sender, "+12345") == 0);
    CHECK(port->sendSms(view.last_sms_sender, view.last_sms_body));
    CHECK(take_command() == "AT+CMGS=15");
    receive("> ");
    CHECK(modem::tx == std::string(kSubmitPdu) + '\x1a');
    receive("\r\n+CMGS: 7\r\nOK\r\n");
    port->readStatus(view);
    CHECK(std::strcmp(view.sms_event, "SMS submitted") == 0);
}

void modem_loss()
{
    boot();
    CHECK(dial("+12345"));
    CHECK(take_command() == "ATD+12345;");
    receive("OK\r\nVOICE CALL: BEGIN\r\n");
    for (int retry = 0; retry < 3; ++retry)
    {
        wait_for_command();
        CHECK(take_command() == "AT+CLCC");
        advance(3100);
    }
    CHECK(service_state() == ServiceState::Fault);
    CHECK(status().call_state == CallState::Idle && !status().network_registered);
    CHECK(!status().sms_ready);
    wait_for_command();
    CHECK(take_command() == "AT");
    receive("OK\r\n");
    for (int i = 0; i < 30 && service_state() != ServiceState::Ready; ++i) respond(take_command(), true);
    CHECK(status().sms_ready && status().ims_registered);
}

void invalid_input()
{
    boot();
    CHECK(!dial("+"));
    CHECK(!dial("123;AT"));
    CHECK(!send_sms("123\r", "Hello"));
    CHECK(!send_sms("+12345", ""));
    CHECK(!send_sms("+12345", std::string(161, 'a').c_str()));
    CHECK(modem::tx.empty());
}

void power_down()
{
    boot();
    receive("RING\r\n+CLIP: \"+12345\",145\r\n");
    CHECK(set_enabled(false));
    for (int i = 0; i < 50; ++i) advance(100);
    CHECK(stored::cellular == false && !stored::airplane.has_value());
    CHECK(!config().enabled && !status().enabled);
    CHECK(service_state() == ServiceState::Off);
    CHECK(!modem::open);
    CHECK(!status().network_registered && !status().sim_ready);
    CHECK(status().call_state == CallState::Idle && !status().incoming_number[0]);
    CHECK(!dial("+12345"));
    CHECK(!send_sms("+12345", "Hello"));
}

void expect_cold_off()
{
    tick();
    advance(60000);
    CHECK(service_state() == ServiceState::Off);
    CHECK(!status().enabled && !status().powered && !status().network_registered);
    CHECK(!status().sms_ready && !status().modem_ready);
    CHECK(!dial("+12345") && !send_sms("+12345", "Hello"));
    CHECK(!modem::open && modem::tx.empty());
    CHECK(modem::uart_starts == 0 && modem::power_requests == 0);
}

void cellular_opt_out()
{
    stored::cellular = false;
    expect_cold_off();
    CHECK(!config().enabled && !flight::active());
    CHECK(set_enabled(true));
    tick();
    CHECK(stored::cellular == true && !stored::airplane.has_value());
    CHECK(status().enabled && modem::uart_starts == 1);
}

void airplane_boot(std::optional<bool> preference)
{
    stored::airplane = true;
    stored::cellular = preference;
    expect_cold_off();
    CHECK(flight::active() && !flight::pending());
    CHECK(config().enabled == preference.value_or(true));
    CHECK(stored::cellular == preference);

    // The UI projects the saved choice separately from the effective switch.
    install_screen_240x320_port();
    auto* port = ui::mono::screens::screen_240x320::cellularPort();
    static ui::mono::screens::screen_240x320::CellularSettings settings;
    static ui::mono::screens::screen_240x320::CellularStatus view;
    port->readSettings(settings);
    port->readStatus(view);
    CHECK(settings.enabled == config().enabled && !view.enabled);
    CHECK(!port->setCellularEnabled(!settings.enabled));

    CHECK(set_enabled(false));
    CHECK(stored::cellular == false && !config().enabled);
    CHECK(set_enabled(true));
    CHECK(stored::cellular == true && config().enabled);
    expect_cold_off();
    settings.enabled = false;
    CHECK(port->saveSettings(settings));
    CHECK(stored::cellular == false && !config().enabled);
    settings.enabled = true;
    CHECK(port->saveSettings(settings));
    CHECK(stored::cellular == true && config().enabled);
    expect_cold_off();
    CHECK(flight::request(false) && flight::pending() && flight::active());
    CHECK(stored::airplane == false && stored::cellular == true);
    expect_cold_off();
}

void airplane_request()
{
    stored::cellular = true;
    stored::airplane = false;
    boot();
    CHECK(flight::request(false) && !flight::pending());
    stored::fail_write = true;
    const auto before = service_state();
    CHECK(!set_enabled(false));
    CHECK(config().enabled && status().enabled && stored::cellular == true && service_state() == before);
    CHECK(!flight::request(true) && !flight::pending());
    auto next = config();
    next.enabled = false;
    next.smtp_port = 2525;
    std::strcpy(next.smtp_default_recipient, "test@example.org");
    CHECK(!save_config(next));
    stored::fail_write = false;
    stored::fail_recipient = true;
    CHECK(!save_config(next));
    CHECK(config().enabled && config().smtp_port != 2525 && service_state() == before);
    CHECK(stored::cellular == true);
    stored::fail_recipient = false;
    next.enabled = true;
    CHECK(save_config(next));
    CHECK(config().smtp_port == 2525 && stored::strings["a7682e/smtp_recipient"] == "test@example.org");
    CHECK(flight::request(true) && flight::pending());
    install_screen_240x320_port();
    CHECK(!ui::mono::screens::screen_240x320::cellularPort()->setCellularEnabled(false));
    CHECK(!flight::active() && stored::airplane == true);
    CHECK(!flight::request(false));
    CHECK(stored::airplane == true && stored::cellular == true);
}

void airplane_during_submit()
{
    stored::cellular = true;
    boot();
    submit();
    CHECK(flight::request(true));
    tick();
    CHECK(flight::pending() && !status().enabled && config().enabled);
    CHECK(std::strcmp(status().sms_event, "SMS unconfirmed") == 0);
    CHECK(!send_sms("+12345", "Hello"));
    for (int i = 0; i < 50; ++i) advance(100);
    advance(60000);
    CHECK(service_state() == ServiceState::Off);
    CHECK(!modem::open && modem::uart_starts == 1 && modem::tx.empty());
    CHECK(stored::cellular == true && stored::airplane == true);
}
} // namespace

int main(int argc, char** argv)
{
    CHECK(argc == 2);
    const std::string scenario = argv[1];
    if (scenario == "registration") late_registration();
    else if (scenario == "auto_clock") automatic_clock();
    else if (scenario == "manual_clock") manual_clock();
    else if (scenario == "network_time") network_time();
    else if (scenario == "fresh_clock") fresh_clock();
    else if (scenario == "clock_write_failure") clock_write_failure();
    else if (scenario == "data_activation") data_activation();
    else if (scenario == "data_opt_out") data_opt_out();
    else if (scenario == "data_recovery") data_recovery();
    else if (scenario == "data_unregistered") data_unregistered();
    else if (scenario == "mute") mute_controls();
    else if (scenario == "blocked_numbers") blocked_numbers();
    else if (scenario == "blocked_auto") blocked_auto();
    else if (scenario == "blocked_waiting") blocked_waiting();
    else if (scenario == "voicemail_unsupported") voicemail_unsupported();
    else if (scenario == "voicemail_delay") voicemail_delay();
    else if (scenario == "voicemail_upload") voicemail_upload();
    else if (scenario == "voicemail_upload_rejected") voicemail_upload_rejected();
    else if (scenario == "voicemail_mute_failure") voicemail_mute_failure();
    else if (scenario == "voicemail_saved") voicemail_saved();
    else if (scenario == "voicemail_greeting_failure") voicemail_greeting_failure();
    else if (scenario == "voicemail_manual") voicemail_manual();
    else if (scenario == "voicemail_reject") voicemail_reject();
    else if (scenario == "voicemail_blocked") voicemail_blocked();
    else if (scenario == "voicemail_short") voicemail_short();
    else if (scenario == "voicemail_remote") voicemail_remote();
    else if (scenario == "voicemail_limit") voicemail_limit();
    else if (scenario == "voicemail_error") voicemail_error();
    else if (scenario == "recording_library") recording_library();
    else if (scenario == "saved_calls") saved_calls();
    else if (scenario == "outgoing") outgoing();
    else if (scenario == "incoming") incoming();
    else if (scenario == "auto_answer") auto_answer();
    else if (scenario == "clcc") check_call_list();
    else if (scenario == "recents") recents();
    else if (scenario == "submit") sms_submit();
    else if (scenario == "timeout") sms_timeout();
    else if (scenario == "prompt") prompt_timeout();
    else if (scenario == "interleaved") interleaved_calls();
    else if (scenario == "direct") sms_direct();
    else if (scenario == "storage") sms_storage();
    else if (scenario == "inbox") inbox_reply();
    else if (scenario == "invalid") invalid_input();
    else if (scenario == "shutdown") power_down();
    else if (scenario == "modem_loss") modem_loss();
    else if (scenario == "cellular_off") cellular_opt_out();
    else if (scenario == "airplane_default") airplane_boot(std::nullopt);
    else if (scenario == "airplane_on") airplane_boot(true);
    else if (scenario == "airplane_off") airplane_boot(false);
    else if (scenario == "airplane_request") airplane_request();
    else if (scenario == "airplane_submit") airplane_during_submit();
    else return 2;
}
