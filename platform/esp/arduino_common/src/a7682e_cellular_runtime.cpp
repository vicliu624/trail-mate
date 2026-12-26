#include "platform/ui/a7682e_cellular_runtime.h"

#if defined(ARDUINO_T_DECK_PRO) && defined(TRAIL_MATE_TDECK_PRO_A7682E)

#include <Arduino.h>

#include "a7682e_call_library.h"
#include "a7682e_greeting.h"
#include "a7682e_network_clock.h"
#include "a7682e_sms_pdu.h"
#include "boards/tdeck_pro/board_profile.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/ui/airplane_mode.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/time_runtime.h"
#include "sys/epoch_observation.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>

namespace platform::ui::a7682e
{
namespace
{

constexpr const char* kSettingsNamespace = "a7682e";
constexpr uint32_t kPowerLowMs = 10;
constexpr uint32_t kPowerHighMs = 50;
constexpr uint32_t kPowerBootWaitMs = 1200;
constexpr uint32_t kPowerOffHighMs = 3000;
constexpr uint32_t kAtTimeoutMs = 5000;
constexpr uint32_t kSmsTimeoutMs = 60000;
constexpr uint32_t kEmailTimeoutMs = 90000;
constexpr size_t kLineCapacity = 400;
constexpr size_t kInboxDepth = 5;
constexpr size_t kEmailBodyCapacity = 512;

enum class PowerPhase : uint8_t
{
    Idle,
    StartLow,
    StartHigh,
    StartWait,
    StopHigh,
};

enum class CommandTag : uint8_t
{
    None,
    InitAt,
    InitEcho,
    InitErrors,
    InitTimeUpdate,
    InitTimeReport,
    InitRecording,
    InitUnmute,
    InitClip,
    InitCnmi,
    InitSmsService,
    InitMessageFormat,
    InitSpeakerGain,
    InitMicrophoneGain,
    InitSim,
    InitSignal,
    InitRegistration,
    InitPacketRegistration,
    InitLteRegistration,
    InitImsRegistration,
    InitVoiceReport,
    InitCsReport,
    InitLteReport,
    InitOperator,
    Drain,
    CheckGreeting,
    UploadPrompt,
    UploadGreeting,
    VoicemailMute,
    VoicemailAnswer,
    Greeting,
    Mute,
    Unmute,
    Record,
    StopRecord,
    Play,
    StopPlay,
    DeleteFile,
    ReadClock,
    ReadData,
    ActivateData,
    VerifyData,
    CheckCalls,
    SelectStorage,
    ReadSms,
    Dial,
    Answer,
    HangUp,
    SmsPrompt,
    SmsSubmit,
    EmailPdpContext,
    EmailPdpAuth,
    EmailActivate,
    EmailServer,
    EmailAuth,
    EmailFrom,
    EmailRecipient,
    EmailSubjectPrompt,
    EmailBodyPrompt,
    EmailSend,
};

struct SmsJob
{
    char hex[kLineCapacity]{};
    bool referenced = false;
};

struct Message
{
    char sender[40]{};
    char body[512]{};
};

struct Inbox
{
    Message messages[kInboxDepth]{};
    Message scratch{};
    size_t next = 0;
};

struct StoredSms
{
    bool sim;
    unsigned index;
};

struct EmailJob
{
    char recipient[96]{};
    char subject[96]{};
    char body[kEmailBodyCapacity]{};
};

struct Runtime
{
    enum class Mailbox : uint8_t
    {
        Idle,
        Muting,
        Answering,
        Greeting,
        Collecting,
        Ending
    };
    Mailbox mailbox = Mailbox::Idle;
    bool greeting_checked = false;
    bool greeting_ok = false;
    bool greeting_finished = false;
    bool upload_pending = false;
    size_t upload_offset = 0;
    uint32_t first_ring = 0;
    uint32_t mailbox_started = 0;
    uint32_t message_time = 0;
    char message_from[40]{};
    struct RecentCall
    {
        CallKind kind = CallKind::Outgoing;
        char number[40]{};
    };
    RecentCall calls[5]{};
    library::Catalog library{};
    uint8_t recording_paths = 0;
    uint8_t recording_ack = 0;
    uint8_t stop_failures = 0;
    bool ensure_unmuted = false;
    bool ensure_stopped = false;
    bool stop_playback_pending = false;
    bool blocking = false;
    size_t file_offset = 0;
    char pending_file[40]{};
    bool inbound = false;
    Config config{};
    Status status{};
    ServiceState service_state = ServiceState::Off;
    PowerPhase power_phase = PowerPhase::Idle;
    CommandTag command = CommandTag::None;
    uint32_t phase_started_at_ms = 0;
    uint32_t command_deadline_ms = 0;
    uint8_t init_step = 0;
    uint8_t email_step = 0;
    uint8_t at_failures = 0;
    bool loaded = false;
    uint8_t poll_step = 0;
    uint8_t missed_polls = 0;
    bool overflow = false;
    bool cs_registered = false;
    bool lte_registered = false;
    bool pdu_mode = false;
    bool notifications = false;
    bool call_seen = false;
    bool auto_answer_pending = false;
    bool hang_pending = false;
    bool reconfigure = false;
    uint32_t call_checked = 0;
    uint32_t network_checked = 0;
    uint32_t setup_checked = 0;
    uint32_t clock_checked = 0;
    uint32_t data_checked = 0;
    uint32_t clock_sample = 0;
    int clock_offset = 0;
    bool clock_requested = false;
    bool data_requested = false;
    bool seen_context = false;
    bool active_context = false;
    uint32_t header_started = 0;
    unsigned expected_tpdu = 0;
    StoredSms pending[5]{};
    size_t pending_count = 0;
    std::unique_ptr<Inbox> inbox;
    bool email_send_reported = false;
    char line[kLineCapacity]{};
    char command_buffer[256]{};
    size_t line_length = 0;
    SmsJob sms{};
    EmailJob email{};
};

Runtime s_runtime;
HardwareSerial s_modem_serial(1);

bool elapsed(uint32_t now_ms, uint32_t started_at_ms, uint32_t duration_ms)
{
    return static_cast<uint32_t>(now_ms - started_at_ms) >= duration_ms;
}

bool valid_pin(int pin)
{
    return pin >= 0;
}

const boards::tdeck_pro::BoardProfile::OptionalModulePins& pins()
{
    return boards::tdeck_pro::kBoardProfile.optional;
}

void copy_text(char* destination, size_t capacity, const char* source)
{
    if (destination == nullptr || capacity == 0)
    {
        return;
    }
    const char* safe = source != nullptr ? source : "";
    std::snprintf(destination, capacity, "%s", safe);
}

bool reached_deadline(uint32_t now_ms, uint32_t deadline_ms)
{
    return deadline_ms != 0 && static_cast<int32_t>(now_ms - deadline_ms) >= 0;
}

bool has_text(const char* text)
{
    return text != nullptr && text[0] != '\0';
}

bool is_safe_quoted_parameter(const char* text)
{
    if (!has_text(text))
    {
        return false;
    }
    for (const char* current = text; *current != '\0'; ++current)
    {
        if (*current == '"' || *current == '\r' || *current == '\n' ||
            static_cast<unsigned char>(*current) == 0x1AU)
        {
            return false;
        }
    }
    return true;
}

bool is_safe_phone_number(const char* number)
{
    if (!has_text(number) || std::strlen(number) >= sizeof(s_runtime.status.incoming_number))
    {
        return false;
    }
    bool digit = false;
    for (const char* current = number + (*number == '+'); *current != '\0'; ++current)
    {
        if (std::isdigit(static_cast<unsigned char>(*current)))
        {
            digit = true;
        }
        else if (*current != '*' && *current != '#')
        {
            return false;
        }
    }
    return digit;
}

bool is_safe_payload(const char* text)
{
    if (!has_text(text))
    {
        return false;
    }
    for (const char* current = text; *current != '\0'; ++current)
    {
        if (static_cast<unsigned char>(*current) == 0x1AU)
        {
            return false;
        }
    }
    return true;
}

void set_event(const char* event)
{
    copy_text(s_runtime.status.last_event, sizeof(s_runtime.status.last_event), event);
}

void clear_pending_command()
{
    s_runtime.command = CommandTag::None;
    s_runtime.command_deadline_ms = 0;
}

void send_command(const char* command, CommandTag tag, uint32_t timeout_ms = kAtTimeoutMs)
{
    if (command == nullptr || s_runtime.service_state == ServiceState::Off ||
        s_runtime.service_state == ServiceState::Stopping)
    {
        return;
    }

    s_modem_serial.print(command);
    s_modem_serial.print('\r');
    s_runtime.command = tag;
    s_runtime.command_deadline_ms = millis() + timeout_ms;
}

void modem_start_uart()
{
    s_modem_serial.setRxBufferSize(1024);
    // LilyGO's example intentionally passes the modem-labelled TXD/RXD values
    // in this order. Keep that wiring order rather than assuming UartPins are
    // MCU-direction labels.
    s_modem_serial.begin(pins().a7682e_uart.baud,
                         SERIAL_8N1,
                         pins().a7682e_uart.tx,
                         pins().a7682e_uart.rx);
    s_modem_serial.setTimeout(20);
}

void modem_stop_uart()
{
    s_modem_serial.flush();
    s_modem_serial.end();
}

void start_power_on()
{
    if (airplane_mode::radios_blocked() || !s_runtime.config.enabled ||
        !valid_pin(pins().a7682e_enable) ||
        !valid_pin(pins().a7682e_pwrkey))
    {
        return;
    }

    pinMode(pins().a7682e_enable, OUTPUT);
    pinMode(pins().a7682e_pwrkey, OUTPUT);
    digitalWrite(pins().a7682e_enable, HIGH);
    digitalWrite(pins().a7682e_pwrkey, LOW);
    modem_start_uart();
    s_runtime.status.enabled = true;
    s_runtime.status.powered = true;
    s_runtime.status.modem_ready = false;
    s_runtime.service_state = ServiceState::Starting;
    s_runtime.power_phase = PowerPhase::StartLow;
    s_runtime.phase_started_at_ms = millis();
    set_event("4G starting");
}

void ensure_powered_off()
{
    if (s_runtime.service_state != ServiceState::Off)
    {
        return;
    }
    if (valid_pin(pins().a7682e_pwrkey))
    {
        pinMode(pins().a7682e_pwrkey, OUTPUT);
        digitalWrite(pins().a7682e_pwrkey, LOW);
    }
    if (valid_pin(pins().a7682e_enable))
    {
        pinMode(pins().a7682e_enable, OUTPUT);
        digitalWrite(pins().a7682e_enable, LOW);
    }
    s_runtime.status.powered = false;
}

void begin_power_down()
{
    s_runtime.mailbox = Runtime::Mailbox::Idle;
    s_runtime.greeting_checked = s_runtime.greeting_ok = s_runtime.upload_pending = false;
    s_runtime.status.voicemail_ready = s_runtime.status.taking_message = false;
    s_runtime.status.recording = s_runtime.status.playing = s_runtime.status.muted = false;
    s_runtime.status.recording_supported = false;
    s_runtime.ensure_stopped = s_runtime.ensure_unmuted = s_runtime.stop_playback_pending = false;
    s_runtime.blocking = false;
    s_runtime.stop_failures = s_runtime.recording_paths = 0;
    if (s_runtime.command == CommandTag::SmsSubmit || s_runtime.command == CommandTag::SmsPrompt)
    {
        copy_text(s_runtime.status.sms_event, sizeof(s_runtime.status.sms_event),
                  s_runtime.command == CommandTag::SmsSubmit ? "SMS unconfirmed" : "SMS canceled");
    }
    clear_pending_command();
    s_runtime.cs_registered = s_runtime.lte_registered = false;
    s_runtime.pdu_mode = s_runtime.notifications = false;
    s_runtime.status.sim_ready = s_runtime.status.sms_ready = s_runtime.status.ims_registered = false;
    s_runtime.status.rssi = -1;
    s_runtime.status.operator_name[0] = '\0';
    s_runtime.line_length = s_runtime.pending_count = s_runtime.expected_tpdu = 0;
    s_runtime.overflow = s_runtime.auto_answer_pending = s_runtime.hang_pending = false;
    s_runtime.reconfigure = false;
    s_runtime.poll_step = 0;
    s_runtime.missed_polls = 0;
    s_runtime.sms.hex[0] = '\0';
    s_runtime.email.recipient[0] = '\0';
    s_runtime.status.call_state = CallState::Idle;
    s_runtime.status.incoming_number[0] = '\0';
    s_runtime.status.modem_ready = false;
    s_runtime.status.network_registered = false;
    s_runtime.status.data_ready = false;
    s_runtime.clock_requested = s_runtime.data_requested = false;
    s_runtime.clock_sample = 0;
    s_runtime.status.powered = false;
    s_runtime.status.enabled = false;
    s_runtime.service_state = ServiceState::Stopping;

    if (!valid_pin(pins().a7682e_pwrkey))
    {
        modem_stop_uart();
        s_runtime.service_state = ServiceState::Off;
        return;
    }

    digitalWrite(pins().a7682e_pwrkey, LOW);
    s_runtime.power_phase = PowerPhase::StopHigh;
    s_runtime.phase_started_at_ms = millis();
    set_event("4G stopping");
}

constexpr char kRecipientKey[] = "smtp_recipient";

bool persist_uint(const char* key, uint32_t value)
{
    settings_store::put_uint(kSettingsNamespace, key, value);
    return settings_store::get_uint(kSettingsNamespace, key, ~value) == value;
}

bool persist_bool(const char* key, bool value)
{
    settings_store::put_bool(kSettingsNamespace, key, value);
    return settings_store::get_bool(kSettingsNamespace, key, !value) == value;
}

template <size_t N>
bool persist_string(const char* key, const char (&value)[N])
{
    return std::memchr(value, 0, N) && settings_store::put_string(kSettingsNamespace, key, value);
}

void load_string(const char* key, char* output, size_t capacity)
{
    std::string stored;
    if (::platform::ui::settings_store::get_string(kSettingsNamespace, key, stored))
    {
        copy_text(output, capacity, stored.c_str());
    }
}

bool valid_delay(uint32_t seconds)
{
    return (seconds >= 5 && seconds <= 30 && seconds % 5 == 0) || seconds == 45 || seconds == 60;
}

void load_config_once()
{
    if (s_runtime.loaded)
    {
        return;
    }
    s_runtime.loaded = true;
    s_runtime.status.supported = true;
    s_runtime.library.blocked.load();
    s_runtime.library.recordings.load();
    s_runtime.status.voicemail_enabled = settings_store::get_bool(kSettingsNamespace, "voicemail", false);
    const auto delay = settings_store::get_uint(kSettingsNamespace, "vm_delay", 10);
    if (valid_delay(delay)) s_runtime.status.voicemail_delay_seconds = static_cast<uint8_t>(delay);

    Config& config = s_runtime.config;
    config.enabled = ::platform::ui::settings_store::get_bool(kSettingsNamespace, "enabled", true);
    config.auto_answer = ::platform::ui::settings_store::get_bool(kSettingsNamespace, "auto_answer", false);
    config.speaker_gain = static_cast<uint8_t>(::platform::ui::settings_store::get_uint(
        kSettingsNamespace, "speaker_gain", config.speaker_gain));
    config.microphone_gain = static_cast<uint8_t>(::platform::ui::settings_store::get_uint(
        kSettingsNamespace, "microphone_gain", config.microphone_gain));
    config.smtp_port = static_cast<uint16_t>(::platform::ui::settings_store::get_uint(
        kSettingsNamespace, "smtp_port", config.smtp_port));
    config.smtp_security = static_cast<uint8_t>(::platform::ui::settings_store::get_uint(
        kSettingsNamespace, "smtp_security", config.smtp_security));
    load_string("apn", config.apn, sizeof(config.apn));
    load_string("apn_user", config.apn_user, sizeof(config.apn_user));
    load_string("apn_password", config.apn_password, sizeof(config.apn_password));
    load_string("smsc", config.smsc, sizeof(config.smsc));
    load_string("smtp_host", config.smtp_host, sizeof(config.smtp_host));
    load_string("smtp_user", config.smtp_user, sizeof(config.smtp_user));
    load_string("smtp_password", config.smtp_password, sizeof(config.smtp_password));
    load_string("smtp_from", config.smtp_from, sizeof(config.smtp_from));
    load_string(kRecipientKey, config.smtp_default_recipient, sizeof(config.smtp_default_recipient));
    s_runtime.status.airplane_mode = airplane_mode::active();
    s_runtime.status.enabled = config.enabled && !airplane_mode::radios_blocked();
    s_runtime.status.data_enabled = ::platform::ui::settings_store::get_bool(kSettingsNamespace, "data_enabled", true);
}

void finish_email(bool success)
{
    clear_pending_command();
    if (success)
    {
        s_runtime.status.data_ready = s_runtime.status.data_enabled && s_runtime.status.network_registered;
        s_runtime.status.smtps_available = true;
        set_event("Email sent");
    }
    else
    {
        set_event("Email failed");
    }
    s_runtime.email = EmailJob{};
    s_runtime.email_send_reported = false;
}

void start_next_initialization_command();
void start_next_email_command();

void update_readiness()
{
    Status& status = s_runtime.status;
    status.network_registered = status.sim_ready && (s_runtime.cs_registered || s_runtime.lte_registered);
    if (!status.network_registered) status.ims_registered = status.data_ready = false;
    status.sms_ready = status.modem_ready && status.network_registered && s_runtime.pdu_mode && s_runtime.notifications;
}

void set_sms_event(const char* text)
{
    copy_text(s_runtime.status.sms_event, sizeof(s_runtime.status.sms_event), text);
    set_event(text);
}

void end_call(const char* reason, bool rejected = false)
{
    auto& status = s_runtime.status;
    if (status.call_state != CallState::Idle)
    {
        auto& entry = s_runtime.calls[status.call_count % 5];
        copy_text(entry.number, sizeof(entry.number), status.incoming_number);
        entry.kind = s_runtime.inbound ? CallKind::Incoming : CallKind::Outgoing;
        if (status.call_state == CallState::Incoming)
            entry.kind = rejected || s_runtime.hang_pending || s_runtime.command == CommandTag::HangUp
                             ? CallKind::Rejected
                             : CallKind::Missed;
        ++status.call_count;
        set_event(entry.kind == CallKind::Missed ? "Missed call" : reason);
    }
    if (status.taking_message)
    {
        if (s_runtime.mailbox == Runtime::Mailbox::Greeting && !s_runtime.greeting_finished)
            s_runtime.stop_playback_pending = true;
        s_runtime.ensure_unmuted = true;
        status.taking_message = false;
        s_runtime.mailbox = Runtime::Mailbox::Idle;
    }
    status.call_state = CallState::Idle;
    s_runtime.blocking = false;
    s_runtime.ensure_unmuted = status.muted || s_runtime.command == CommandTag::Mute || s_runtime.ensure_unmuted;
    s_runtime.ensure_stopped = status.recording || s_runtime.command == CommandTag::Record || s_runtime.ensure_stopped;
    status.incoming_number[0] = '\0';
    s_runtime.auto_answer_pending = s_runtime.hang_pending = false;
}

void set_call(CallState state)
{
    auto& status = s_runtime.status;
    if (state == status.call_state) return;
    if (status.call_state == CallState::Idle) s_runtime.inbound = state == CallState::Incoming;
    status.call_state = state;
    if (state == CallState::Incoming)
    {
        s_runtime.first_ring = millis();
        if (status.playing || s_runtime.command == CommandTag::Play) s_runtime.stop_playback_pending = true;
    }
    s_runtime.call_checked = millis();
    s_runtime.auto_answer_pending = state == CallState::Incoming && s_runtime.config.auto_answer &&
                                    !status.voicemail_enabled;
    set_event(state == CallState::Incoming ? "Incoming call" : state == CallState::Active ? "Call active"
                                                                                          : "Dialing");
}

void finish_setup_step(CommandTag tag, bool ok)
{
    auto& r = s_runtime;
    if (tag == CommandTag::InitMessageFormat) r.pdu_mode = ok;
    if (tag == CommandTag::InitCnmi) r.notifications = ok;
    if (tag == CommandTag::InitRecording)
    {
        r.status.recording_supported = ok && r.recording_paths >= 2;
    }
    if (tag == CommandTag::InitImsRegistration && !ok) r.status.ims_registered = false;
    if (tag == CommandTag::InitSim && !ok)
    {
        r.status.sim_ready = false;
        r.cs_registered = r.lte_registered = r.status.data_ready = false;
        r.status.operator_name[0] = '\0';
    }
    update_readiness();
    if (r.service_state == ServiceState::Initializing)
    {
        ++r.init_step;
        start_next_initialization_command();
    }
}

void remove_storage_request()
{
    auto& r = s_runtime;
    if (!r.pending_count) return;
    --r.pending_count;
    for (size_t i = 0; i < r.pending_count; ++i) r.pending[i] = r.pending[i + 1];
}

void apply_clock(uint32_t sample, int offset, bool network_report)
{
    // The A7682E reports 70/01/01 before it has a network time. A two
    // digit parser could otherwise turn this into 2070 on a 64-bit clock.
    if (!sample || sample >= 3155760000U) return;
    const uint32_t now = sys::epoch_seconds_now();
    const bool fresh = sys::has_fresh_epoch_observation(now);
    const bool usable = clock::plausible(sample, now, fresh, network_report);
    if (usable)
    {
        // CCLK can be the modem's retained RTC. Only NITZ is a live
        // network observation for consumers that require provenance.
        const auto source = network_report ? sys::EpochSource::Network : sys::EpochSource::None;
        if (!::platform::esp::boards::applySystemTimeAndSyncBoardRtc(
                static_cast<std::time_t>(sample), "a7682e", source)) return;
    }
    else if ((sample > now ? sample - now : now - sample) > 2U) return;
    // A saved city/DST profile or manual offset always wins.
    if (::platform::ui::settings_store::get_int("settings", "timezone_profile", -1) == -1 &&
        ::platform::ui::settings_store::get_int("settings", "timezone_offset", INT32_MIN) == INT32_MIN)
        ::platform::ui::time::set_timezone_offset_min(offset);
    s_runtime.status.clock_synced = true;
}

void query_data(bool verify)
{
    s_runtime.seen_context = s_runtime.active_context = false;
    s_runtime.data_checked = millis();
    send_command("AT+CGACT?", verify ? CommandTag::VerifyData : CommandTag::ReadData);
}

void finish_mailbox(const char* event)
{
    auto& r = s_runtime;
    set_event(event);
    if (!r.status.taking_message) return;
    r.mailbox = Runtime::Mailbox::Ending;
    r.hang_pending = r.status.call_state != CallState::Idle;
    if (r.status.recording) r.ensure_stopped = true;
}

bool commit_message()
{
    auto& r = s_runtime;
    // The module holds audio. NVS retains the file id, caller and UTC
    // metadata without letting a phone number become part of an AT path.
    char meta[56]{};
    std::snprintf(meta, sizeof(meta), "%lu,%s", static_cast<unsigned long>(r.message_time), r.message_from);
    const bool saved = settings_store::put_string(kSettingsNamespace, r.pending_file, meta) &&
                       r.library.recordings.change(r.pending_file, SIZE_MAX);
    if (saved)
    {
        ++r.status.library_revision;
        copy_text(r.status.recording_name, sizeof(r.status.recording_name), r.pending_file);
    }
    return saved;
}

void command_succeeded()
{
    auto& r = s_runtime;
    const CommandTag completed = r.command;
    clear_pending_command();
    if (completed != CommandTag::Drain && completed != CommandTag::None) r.missed_polls = 0;
    if (completed >= CommandTag::InitAt && completed <= CommandTag::InitOperator)
    {
        finish_setup_step(completed, true);
        return;
    }
    switch (completed)
    {
    case CommandTag::CheckGreeting:
        if (!r.greeting_ok) set_event("Invalid voicemail greeting");
        break;
    case CommandTag::UploadPrompt:
    case CommandTag::UploadGreeting:
        r.greeting_ok = completed == CommandTag::UploadGreeting && r.upload_offset == sizeof(voicemail::greeting);
        set_event(r.greeting_ok ? "Voicemail ready" : "Greeting upload failed");
        break;
    case CommandTag::VoicemailMute:
        r.status.muted = true;
        if (r.mailbox == Runtime::Mailbox::Muting && r.status.call_state == CallState::Incoming &&
            !r.hang_pending && !is_blocked(r.status.incoming_number))
        {
            r.mailbox = Runtime::Mailbox::Answering;
            send_command("ATA", CommandTag::VoicemailAnswer, 10000);
        }
        else
        {
            r.ensure_unmuted = true;
            finish_mailbox("Voicemail canceled");
        }
        break;
    case CommandTag::VoicemailAnswer:
        if (r.mailbox == Runtime::Mailbox::Answering && !r.hang_pending &&
            (r.status.call_state == CallState::Incoming || r.status.call_state == CallState::Active))
        {
            set_call(CallState::Active);
            r.mailbox = Runtime::Mailbox::Greeting;
            r.mailbox_started = millis();
            r.greeting_finished = false;
            send_command("AT+CCMXPLAY=\"C:/TMHELLO.amr\",1,0", CommandTag::Greeting);
            set_event("Playing greeting");
        }
        break;
    case CommandTag::Greeting:
        // The final OK starts playback. Only the audio stop URC opens
        // the caller-only message path.
        break;
    case CommandTag::Mute:
    case CommandTag::Unmute:
        r.status.muted = completed == CommandTag::Mute;
        r.ensure_unmuted = r.status.muted && r.status.call_state != CallState::Active;
        if (!r.status.muted) r.stop_failures = 0;
        if (r.status.call_state == CallState::Active) set_event(r.status.muted ? "Microphone muted" : "Call active");
        break;
    case CommandTag::Record:
        if (r.recording_ack != 2 || r.mailbox != Runtime::Mailbox::Collecting)
        {
            finish_mailbox("Message not started");
            r.ensure_stopped = true;
            break;
        }
        r.status.recording = true;
        r.mailbox_started = millis();
        set_event("Taking a message");
        break;
    case CommandTag::StopRecord:
        if (r.status.recording)
            finish_mailbox(commit_message() ? "New voice message" : "Message save failed");
        r.ensure_stopped = r.status.recording = false;
        r.stop_failures = 0;
        break;
    case CommandTag::Play:
        r.status.playing = true;
        copy_text(r.status.recording_name, sizeof(r.status.recording_name), r.pending_file);
        set_event("Playing");
        break;
    case CommandTag::StopPlay:
        r.status.playing = r.stop_playback_pending = false;
        r.stop_failures = 0;
        set_event("Playback stopped");
        break;
    case CommandTag::DeleteFile:
        if (r.library.recordings.change(nullptr, r.file_offset))
        {
            (void)settings_store::put_string(kSettingsNamespace, r.pending_file, "");
            ++r.status.library_revision;
            set_event("Message deleted");
        }
        else set_event("Index update failed");
        break;
    case CommandTag::ReadClock:
        if (r.status.network_registered) apply_clock(r.clock_sample, r.clock_offset, false);
        break;
    case CommandTag::ReadData:
    case CommandTag::VerifyData:
        r.status.data_ready = r.status.data_enabled && r.status.network_registered && r.active_context;
        if (completed == CommandTag::ReadData && r.status.data_enabled && r.status.network_registered &&
            r.seen_context && !r.active_context && r.status.call_state == CallState::Idle)
            send_command("AT+CGACT=1,1", CommandTag::ActivateData, 15000);
        break;
    case CommandTag::ActivateData:
        if (r.status.data_enabled && r.status.network_registered) query_data(true);
        break;
    case CommandTag::CheckCalls:
        if (!r.call_seen) end_call("Call ended");
        break;
    case CommandTag::Dial:
        // A voice BEGIN or END report may arrive before the ATD result.
        break;
    case CommandTag::Answer:
        if (r.status.call_state == CallState::Incoming) set_call(CallState::Active);
        break;
    case CommandTag::HangUp:
        end_call("Call ended", true);
        break;
    case CommandTag::SelectStorage:
        if (r.pending_count)
        {
            std::snprintf(r.command_buffer, sizeof(r.command_buffer), "AT+CMGR=%u", r.pending[0].index);
            send_command(r.command_buffer, CommandTag::ReadSms);
        }
        break;
    case CommandTag::ReadSms:
        remove_storage_request();
        break;
    case CommandTag::SmsPrompt:
    case CommandTag::SmsSubmit:
        set_sms_event(completed == CommandTag::SmsSubmit && r.sms.referenced ? "SMS submitted" : "SMS unconfirmed");
        r.sms.hex[0] = '\0';
        break;
    case CommandTag::EmailPdpContext:
    case CommandTag::EmailPdpAuth:
    case CommandTag::EmailActivate:
    case CommandTag::EmailServer:
    case CommandTag::EmailAuth:
    case CommandTag::EmailFrom:
    case CommandTag::EmailRecipient:
    case CommandTag::EmailSubjectPrompt:
    case CommandTag::EmailBodyPrompt:
        ++r.email_step;
        start_next_email_command();
        break;
    case CommandTag::EmailSend:
        finish_email(r.email_send_reported);
        break;
    default:
        break;
    }
}

void command_failed(const char* reason)
{
    auto& r = s_runtime;
    const CommandTag failed = r.command;
    if (failed == CommandTag::None) return;
    clear_pending_command();
    const bool timeout = std::strcmp(reason, "AT timeout") == 0;
    if (failed == CommandTag::Drain) return;
    if (failed == CommandTag::CheckGreeting)
    {
        r.upload_pending = !timeout && r.status.voicemail_enabled;
        if (timeout) r.greeting_checked = false;
        return;
    }
    if (failed == CommandTag::UploadPrompt || failed == CommandTag::UploadGreeting)
    {
        r.greeting_ok = false;
        set_event("Greeting upload failed");
        return;
    }
    if (failed == CommandTag::VoicemailMute || failed == CommandTag::VoicemailAnswer || failed == CommandTag::Greeting)
    {
        if (failed == CommandTag::VoicemailMute && !timeout)
        {
            r.status.taking_message = false;
            r.mailbox = Runtime::Mailbox::Idle;
            r.greeting_ok = false;
            set_event("Voicemail mute failed");
        }
        else finish_mailbox("Voicemail canceled");
        return;
    }
    if (failed >= CommandTag::Mute && failed <= CommandTag::DeleteFile)
    {
        if (failed == CommandTag::Record)
        {
            r.ensure_stopped = timeout;
            finish_mailbox("Cannot take message");
        }
        else if (failed == CommandTag::StopRecord || failed == CommandTag::StopPlay ||
                 (failed == CommandTag::Unmute && r.ensure_unmuted))
        {
            // Never leave the microphone or recorder active across calls
            // when the module cannot acknowledge cleanup.
            if (failed == CommandTag::StopRecord) r.ensure_stopped = true;
            if (failed == CommandTag::StopPlay) r.stop_playback_pending = true;
            if (++r.stop_failures >= 3)
            {
                begin_power_down();
                r.status.enabled = r.config.enabled && !airplane_mode::radios_blocked();
                set_event("Audio reset");
            }
        }
        else if (failed == CommandTag::DeleteFile) set_event("Delete failed");
        else if (failed == CommandTag::Play)
        {
            r.stop_playback_pending = timeout;
            set_event("Playback failed");
        }
        else
        {
            if (timeout && failed == CommandTag::Mute) r.ensure_unmuted = true;
            set_event("Microphone change failed");
        }
        return;
    }
    if (failed == CommandTag::ReadData || failed == CommandTag::ActivateData || failed == CommandTag::VerifyData)
    {
        r.status.data_ready = false;
        r.data_checked = millis();
    }
    if (timeout && r.service_state == ServiceState::Ready)
    {
        // Let an ESC acknowledgement or a late result terminate the old
        // transaction before accepting a new user command.
        r.command = CommandTag::Drain;
        r.command_deadline_ms = millis() + 1000;
        if ((failed == CommandTag::CheckCalls || failed <= CommandTag::InitOperator) && ++r.missed_polls >= 3)
        {
            r.status.modem_ready = false;
            r.cs_registered = r.lte_registered = r.status.data_ready = false;
            r.service_state = ServiceState::Fault;
            r.network_checked = millis();
            r.poll_step = 0;
            end_call("Modem not responding");
            set_event("Modem not responding");
            update_readiness();
            return;
        }
    }
    if (failed == CommandTag::InitAt)
    {
        if (++r.at_failures < 4)
        {
            r.command_deadline_ms = millis() + 1000;
            return;
        }
        r.service_state = ServiceState::Fault;
        r.network_checked = millis();
        r.status.modem_ready = false;
        update_readiness();
        set_event("Modem not responding");
        return;
    }
    if (failed <= CommandTag::InitOperator)
    {
        finish_setup_step(failed, false);
    }
    else if (failed >= CommandTag::EmailPdpContext && failed <= CommandTag::EmailSend)
    {
        r.status.smtps_available = false;
        finish_email(false);
    }
    else if (failed == CommandTag::SelectStorage || failed == CommandTag::ReadSms)
    {
        remove_storage_request();
        set_event("SMS read failed");
    }
    else if (failed == CommandTag::SmsPrompt || failed == CommandTag::SmsSubmit)
    {
        if (timeout && failed == CommandTag::SmsPrompt) s_modem_serial.write(0x1B);
        r.sms.hex[0] = '\0';
        set_sms_event(timeout ? (failed == CommandTag::SmsSubmit ? "SMS unconfirmed" : "SMS prompt timeout") : reason);
    }
    else if (failed == CommandTag::Dial && r.status.call_state == CallState::Dialing)
    {
        if (!timeout) end_call(reason);
        else set_event("Checking call");
    }
    else if (failed == CommandTag::Answer || failed == CommandTag::HangUp)
    {
        set_event(reason);
    }
}

void parse_quoted_number(const char* line, char* destination, size_t capacity)
{
    if (line == nullptr || destination == nullptr || capacity == 0)
    {
        return;
    }
    const char* begin = std::strchr(line, '"');
    if (begin == nullptr)
    {
        return;
    }
    ++begin;
    const char* end = std::strchr(begin, '"');
    if (end == nullptr)
    {
        return;
    }
    const size_t count = static_cast<size_t>(end - begin);
    const size_t copy_count = count < capacity - 1 ? count : capacity - 1;
    std::memcpy(destination, begin, copy_count);
    destination[copy_count] = '\0';
}

void parse_signal(const char* line)
{
    const char* delimiter = std::strchr(line, ':');
    if (delimiter == nullptr)
    {
        return;
    }
    const int signal = std::atoi(delimiter + 1);
    s_runtime.status.rssi = signal == 99 ? -1 : static_cast<int16_t>(signal);
}

void parse_registration(const char* line, bool packet)
{
    // Query replies have <n>,<stat>. Unsolicited reports start at <stat>
    // and may continue with a quoted location, cell ID and access technology.
    unsigned first, second;
    const int fields = std::sscanf(std::strchr(line, ':') + 1, " %u , %u", &first, &second);
    if (fields < 1) return;
    const unsigned value = fields == 2 ? second : first;
    const bool registered = value == 1 || value == 5;
    if (!packet) s_runtime.cs_registered = registered;
    else if (!std::strncmp(line, "+CEREG:", 7)) s_runtime.lte_registered = registered;
    update_readiness();
}

void incoming_message(const char* hex)
{
    auto& r = s_runtime;
    unsigned smsc;
    if (std::sscanf(hex, "%2x", &smsc) != 1 || std::strlen(hex) != (1 + smsc + r.expected_tpdu) * 2)
    {
        set_event("Invalid SMS length");
        return;
    }
    if (!r.inbox) r.inbox.reset(new (std::nothrow) Inbox);
    if (!r.inbox)
    {
        set_event("SMS inbox unavailable");
        return;
    }
    auto& inbox = *r.inbox;
    Message& message = inbox.scratch;
    if (!pdu::decode_deliver(hex, message.sender, sizeof(message.sender), message.body, sizeof(message.body)))
    {
        set_event("Unsupported SMS");
        return;
    }
    inbox.messages[inbox.next] = message;
    inbox.next = (inbox.next + 1) % kInboxDepth;
    copy_text(r.status.last_sms_sender, sizeof(r.status.last_sms_sender), message.sender);
    copy_text(r.status.last_sms_body, sizeof(r.status.last_sms_body), message.body);
    ++r.status.received_sms_count;
    set_event("SMS received");
}

bool sms_report(const char* line)
{
    auto& r = s_runtime;
    if (r.expected_tpdu)
    {
        // A lost payload must not swallow an unrelated RING, OK or error.
        if (std::strspn(line, "0123456789ABCDEFabcdef") == std::strlen(line))
        {
            incoming_message(line);
            r.expected_tpdu = 0;
            return true;
        }
        r.expected_tpdu = 0;
    }
    const bool direct = std::strncmp(line, "+CMT:", 5) == 0;
    if (direct ||
        (r.command == CommandTag::ReadSms && std::strncmp(line, "+CMGR:", 6) == 0))
    {
        const char* field = std::strrchr(line, ',');
        if (!field && direct) field = line + 4;
        unsigned length;
        if (field && std::sscanf(field + 1, "%u", &length) == 1 && length > 0 && length <= 175)
        {
            r.expected_tpdu = length;
            r.header_started = millis();
        }
        return true;
    }
    if (std::strncmp(line, "+CMTI:", 6) == 0)
    {
        char store[3]{};
        unsigned index;
        if (std::sscanf(line + 6, " \"%2[A-Z]\",%u", store, &index) == 2 &&
            (!std::strcmp(store, "SM") || !std::strcmp(store, "ME")) && index <= 65535)
        {
            if (r.pending_count < sizeof(r.pending) / sizeof(r.pending[0]))
                r.pending[r.pending_count++] = {store[0] == 'S', index};
            else set_event("SMS read queue full");
        }
        return true;
    }
    if (std::strncmp(line, "+CMGS:", 6) == 0)
    {
        unsigned reference;
        if (r.command == CommandTag::SmsSubmit && std::sscanf(line + 6, "%u", &reference) == 1 &&
            reference <= 255) r.sms.referenced = true;
        return true;
    }
    return false;
}

bool call_report(const char* line)
{
    auto& r = s_runtime;
    auto& status = r.status;
    if (!std::strcmp(line, "RING") || !std::strcmp(line, "+CRING: VOICE"))
    {
        if (status.call_state == CallState::Idle) set_call(CallState::Incoming);
        r.call_seen = true;
        return true;
    }
    if (!std::strncmp(line, "+CLIP:", 6))
    {
        r.call_seen = true;
        if (status.call_state == CallState::Idle) set_call(CallState::Incoming);
        if (status.call_state == CallState::Incoming)
            parse_quoted_number(line, status.incoming_number, sizeof(status.incoming_number));
        return true;
    }
    if (!std::strncmp(line, "+CLCC:", 6))
    {
        unsigned id, direction, state, mode;
        if (std::sscanf(line + 6, "%u ,%u ,%u ,%u", &id, &direction, &state, &mode) != 4 || mode != 0) return true;
        if (state == 6)
        {
            end_call("Call ended");
            return true;
        }
        if (state > 5) return true;
        r.call_seen = true;
        if (state >= 4 && status.call_state == CallState::Active) return true;
        set_call(state <= 1 ? CallState::Active : state <= 3 ? CallState::Dialing
                                                             : CallState::Incoming);
        parse_quoted_number(line, status.incoming_number, sizeof(status.incoming_number));
        return true;
    }
    if (!std::strcmp(line, "VOICE CALL: BEGIN") || !std::strcmp(line, "VOICE CALL BEGIN") ||
        (!std::strcmp(line, "CONNECT") && status.call_state != CallState::Idle))
    {
        r.call_seen = true;
        set_call(CallState::Active);
        return true;
    }
    const bool voice_end = !std::strncmp(line, "VOICE CALL: END", 15) || !std::strncmp(line, "VOICE CALL END", 14);
    if (voice_end || !std::strcmp(line, "NO CARRIER") || !std::strcmp(line, "NO ANSWER") ||
        !std::strcmp(line, "BUSY") || !std::strcmp(line, "NO DIALTONE"))
    {
        end_call(voice_end || r.command == CommandTag::HangUp ? "Call ended" : line);
        // These result codes can terminate a voice command, never a concurrent CMGS.
        if (r.command == CommandTag::Dial || r.command == CommandTag::Answer || r.command == CommandTag::HangUp)
            clear_pending_command();
        return true;
    }
    return false;
}

void handle_line(const char* line)
{
    if (!has_text(line) || sms_report(line) || call_report(line)) return;
    if (!std::strncmp(line, "+FSATTRI:", 9) && s_runtime.command == CommandTag::CheckGreeting)
    {
        unsigned size = 0;
        s_runtime.greeting_ok = std::sscanf(line + 9, "%u", &size) == 1 && size == sizeof(voicemail::greeting);
        return;
    }
    if (!std::strncmp(line, "+CREC:", 6))
    {
        auto& r = s_runtime;
        unsigned path = 0;
        if (r.command == CommandTag::InitRecording && std::sscanf(line + 6, " (0-%u)", &path) == 1)
            r.recording_paths = path == 2 || path == 3 ? path : 0;
        else if (r.command == CommandTag::Record && std::sscanf(line + 6, " %u", &path) == 1)
            r.recording_ack = path <= 3 ? path : 0;
        else if (std::strstr(line, "full") || std::strstr(line, "crec stop"))
        {
            if (r.status.recording)
                finish_mailbox(commit_message() ? "New voice message" : "Message save failed");
            r.status.recording = r.ensure_stopped = false;
            if (std::strstr(line, "full")) set_event("Voicemail storage full");
        }
        return;
    }
    if (!std::strncmp(line, "+AUDIOSTATE:", 12))
    {
        if (std::strstr(line, "stop"))
        {
            s_runtime.status.playing = s_runtime.stop_playback_pending = false;
            if (s_runtime.mailbox == Runtime::Mailbox::Greeting) s_runtime.greeting_finished = true;
            else set_event("Playback stopped");
        }
        return;
    }
    if (!std::strncmp(line, "+CTZV:", 6))
    {
        uint32_t epoch;
        int offset;
        if (clock::parse(line, epoch, offset)) apply_clock(epoch, offset, true);
        return;
    }
    if (!std::strncmp(line, "+CCLK:", 6) && s_runtime.command == CommandTag::ReadClock)
    {
        (void)clock::parse(line, s_runtime.clock_sample, s_runtime.clock_offset);
        return;
    }
    if (!std::strncmp(line, "+CGACT:", 7) &&
        (s_runtime.command == CommandTag::ReadData || s_runtime.command == CommandTag::VerifyData))
    {
        unsigned cid, active;
        if (std::sscanf(line + 7, "%u ,%u", &cid, &active) == 2 && cid == 1 && active <= 1)
        {
            s_runtime.seen_context = true;
            s_runtime.active_context = active == 1;
        }
        return;
    }
    if (std::strncmp(line, "+CSQ:", 5) == 0)
    {
        parse_signal(line);
        return;
    }
    if (std::strncmp(line, "+CREG:", 6) == 0)
    {
        parse_registration(line, false);
        return;
    }
    if (std::strncmp(line, "+CGREG:", 7) == 0 || std::strncmp(line, "+CEREG:", 7) == 0)
    {
        parse_registration(line, true);
        return;
    }
    if (std::strncmp(line, "+CIREG:", 7) == 0)
    {
        unsigned first, second, capabilities;
        const int fields = std::sscanf(line + 7, "%u ,%u ,%u", &first, &second, &capabilities);
        if (fields > 0)
        {
            const bool query = fields == 3 || (fields == 2 && s_runtime.command == CommandTag::InitImsRegistration);
            s_runtime.status.ims_registered = (query ? second : first) == 1;
        }
        return;
    }
    if (std::strncmp(line, "+COPS:", 6) == 0)
    {
        parse_quoted_number(line, s_runtime.status.operator_name, sizeof(s_runtime.status.operator_name));
        return;
    }
    if (std::strncmp(line, "+CPIN:", 6) == 0)
    {
        const char* state = line + 6;
        while (*state == ' ') ++state;
        s_runtime.status.sim_ready = !std::strcmp(state, "READY");
        if (!s_runtime.status.sim_ready)
        {
            s_runtime.cs_registered = s_runtime.lte_registered = s_runtime.status.data_ready = false;
            s_runtime.status.operator_name[0] = '\0';
        }
        update_readiness();
        return;
    }
    if (std::strncmp(line, "+CSMTPSSEND:", 12) == 0)
    {
        const bool success = std::strstr(line, ": 0") != nullptr ||
                             std::strstr(line, ":0") != nullptr;
        s_runtime.email_send_reported = success;
        if (s_runtime.command == CommandTag::EmailSend)
        {
            finish_email(success);
        }
        return;
    }

    if (std::strcmp(line, "OK") == 0)
    {
        command_succeeded();
        return;
    }
    if (std::strcmp(line, "ERROR") == 0 || std::strncmp(line, "+CME ERROR", 10) == 0 ||
        std::strncmp(line, "+CMS ERROR", 10) == 0)
    {
        command_failed(line);
    }
}

void receive_modem_data()
{
    for (size_t count = 0; count < 1024 && s_modem_serial.available() > 0; ++count)
    {
        const int input = s_modem_serial.read();
        if (input < 0)
        {
            return;
        }
        const char character = static_cast<char>(input);
        if (character == '>' && !s_runtime.line_length && s_runtime.command == CommandTag::UploadPrompt)
        {
            s_runtime.command = CommandTag::UploadGreeting;
            s_runtime.command_deadline_ms = millis() + 15000U;
            continue;
        }
        if (character == '>' && !s_runtime.line_length && !s_runtime.overflow &&
            (s_runtime.command == CommandTag::SmsPrompt || s_runtime.command == CommandTag::EmailSubjectPrompt ||
             s_runtime.command == CommandTag::EmailBodyPrompt))
        {
            if (s_runtime.command == CommandTag::SmsPrompt)
            {
                s_modem_serial.print(s_runtime.sms.hex);
                s_modem_serial.write(static_cast<uint8_t>(0x1A));
                s_runtime.command = CommandTag::SmsSubmit;
                s_runtime.command_deadline_ms = millis() + kSmsTimeoutMs;
                set_sms_event("Sending SMS");
            }
            else if (s_runtime.command == CommandTag::EmailSubjectPrompt)
            {
                s_modem_serial.print(s_runtime.email.subject);
                s_modem_serial.write(static_cast<uint8_t>(0x1A));
            }
            else
            {
                s_modem_serial.print(s_runtime.email.body);
                s_modem_serial.write(static_cast<uint8_t>(0x1A));
            }
            continue;
        }
        if (character == '\r')
        {
            continue;
        }
        if (character == '\n')
        {
            s_runtime.line[s_runtime.line_length] = '\0';
            if (!s_runtime.overflow) handle_line(s_runtime.line);
            else s_runtime.expected_tpdu = 0;
            s_runtime.overflow = false;
            s_runtime.line_length = 0;
            continue;
        }
        if (s_runtime.line_length + 1 < sizeof(s_runtime.line))
        {
            s_runtime.line[s_runtime.line_length++] = character;
        }
        else s_runtime.overflow = true;
    }
}

void start_next_initialization_command()
{
    auto& r = s_runtime;
    if (r.service_state != ServiceState::Initializing || r.command != CommandTag::None) return;
    struct Step
    {
        const char* command;
        CommandTag tag;
    };
    static constexpr Step steps[] = {
        {"AT", CommandTag::InitAt},
        {"ATE0", CommandTag::InitEcho},
        {"AT+CMEE=2", CommandTag::InitErrors},
        {"AT+CTZU=1", CommandTag::InitTimeUpdate},
        {"AT+CTZR=1", CommandTag::InitTimeReport},
        {"AT+CREC=?", CommandTag::InitRecording},
        {"AT+CMUT=0", CommandTag::InitUnmute},
        {"AT+CLIP=1", CommandTag::InitClip},
        {"AT+CLCC=1", CommandTag::InitVoiceReport},
        {"AT+CREG=1", CommandTag::InitCsReport},
        {"AT+CEREG=1", CommandTag::InitLteReport},
        {"AT+CPIN?", CommandTag::InitSim},
        {"AT+CMGF=0", CommandTag::InitMessageFormat},
        {"AT+CSMS=0", CommandTag::InitSmsService},
        {"AT+CNMI=2,2,0,0,0", CommandTag::InitCnmi},
        {"AT+COUTGAIN=%u", CommandTag::InitSpeakerGain},
        {"AT+CMICGAIN=%u", CommandTag::InitMicrophoneGain},
        {"AT+CSQ", CommandTag::InitSignal},
        {"AT+CREG?", CommandTag::InitRegistration},
        {"AT+CGREG?", CommandTag::InitPacketRegistration},
        {"AT+CEREG?", CommandTag::InitLteRegistration},
        {"AT+CIREG?", CommandTag::InitImsRegistration},
        {"AT+COPS?", CommandTag::InitOperator},
    };
    if (r.init_step < sizeof(steps) / sizeof(steps[0]))
    {
        auto step = steps[r.init_step];
        if (step.tag == CommandTag::InitSpeakerGain || step.tag == CommandTag::InitMicrophoneGain)
        {
            const unsigned gain = step.tag == CommandTag::InitSpeakerGain ? r.config.speaker_gain : r.config.microphone_gain;
            std::snprintf(r.command_buffer, sizeof(r.command_buffer), step.command, gain > 7 ? 7 : gain);
            step.command = r.command_buffer;
        }
        send_command(step.command, step.tag);
        return;
    }
    r.status.modem_ready = true;
    r.service_state = ServiceState::Ready;
    r.setup_checked = r.network_checked = millis();
    r.clock_checked = r.data_checked = r.network_checked - 27000U;
    update_readiness();
    set_event(r.pdu_mode && r.notifications ? "4G ready" : "SMS setup failed");
}

void start_next_email_command()
{
    if (s_runtime.command != CommandTag::None || !has_text(s_runtime.email.recipient))
    {
        return;
    }

    char* const command = s_runtime.command_buffer;
    const size_t command_capacity = sizeof(s_runtime.command_buffer);
    switch (s_runtime.email_step)
    {
    case 0:
        if (has_text(s_runtime.config.apn))
        {
            std::snprintf(command, command_capacity, "AT+CGDCONT=1,\"IP\",\"%s\"", s_runtime.config.apn);
            send_command(command, CommandTag::EmailPdpContext, 15000);
            return;
        }
        s_runtime.email_step = 1;
        start_next_email_command();
        return;
    case 1:
        if (has_text(s_runtime.config.apn_user))
        {
            std::snprintf(command,
                          command_capacity,
                          "AT+CGAUTH=1,1,\"%s\",\"%s\"",
                          s_runtime.config.apn_user,
                          s_runtime.config.apn_password);
            send_command(command, CommandTag::EmailPdpAuth, 15000);
            return;
        }
        s_runtime.email_step = 2;
        start_next_email_command();
        return;
    case 2:
        send_command("AT+CGACT=1,1", CommandTag::EmailActivate, 30000);
        return;
    case 3:
        std::snprintf(command,
                      command_capacity,
                      "AT+CSMTPSSRV=\"%s\",%u,%u",
                      s_runtime.config.smtp_host,
                      static_cast<unsigned>(s_runtime.config.smtp_port),
                      static_cast<unsigned>(s_runtime.config.smtp_security));
        send_command(command, CommandTag::EmailServer, 15000);
        return;
    case 4:
        std::snprintf(command,
                      command_capacity,
                      "AT+CSMTPSAUTH=1,\"%s\",\"%s\"",
                      s_runtime.config.smtp_user,
                      s_runtime.config.smtp_password);
        send_command(command, CommandTag::EmailAuth, 15000);
        return;
    case 5:
        std::snprintf(command,
                      command_capacity,
                      "AT+CSMTPSFROM=\"%s\",\"Trail Mate\"",
                      s_runtime.config.smtp_from);
        send_command(command, CommandTag::EmailFrom, 15000);
        return;
    case 6:
        std::snprintf(command,
                      command_capacity,
                      "AT+CSMTPSRCPT=0,0,\"%s\",\"%s\"",
                      s_runtime.email.recipient,
                      s_runtime.email.recipient);
        send_command(command, CommandTag::EmailRecipient, 15000);
        return;
    case 7:
        send_command("AT+CSMTPSSUB=2", CommandTag::EmailSubjectPrompt, 15000);
        return;
    case 8:
        send_command("AT+CSMTPSBODY=2", CommandTag::EmailBodyPrompt, 15000);
        return;
    case 9:
        s_runtime.email_send_reported = false;
        send_command("AT+CSMTPSSEND", CommandTag::EmailSend, kEmailTimeoutMs);
        set_event("Sending email");
        return;
    default:
        finish_email(false);
        return;
    }
}

void service_power(uint32_t now_ms)
{
    switch (s_runtime.power_phase)
    {
    case PowerPhase::StartLow:
        if (elapsed(now_ms, s_runtime.phase_started_at_ms, kPowerLowMs))
        {
            digitalWrite(pins().a7682e_pwrkey, HIGH);
            s_runtime.power_phase = PowerPhase::StartHigh;
            s_runtime.phase_started_at_ms = now_ms;
        }
        break;
    case PowerPhase::StartHigh:
        if (elapsed(now_ms, s_runtime.phase_started_at_ms, kPowerHighMs))
        {
            digitalWrite(pins().a7682e_pwrkey, LOW);
            s_runtime.power_phase = PowerPhase::StartWait;
            s_runtime.phase_started_at_ms = now_ms;
        }
        break;
    case PowerPhase::StartWait:
        if (elapsed(now_ms, s_runtime.phase_started_at_ms, kPowerBootWaitMs))
        {
            s_runtime.power_phase = PowerPhase::Idle;
            s_runtime.service_state = ServiceState::Initializing;
            s_runtime.init_step = 0;
            s_runtime.at_failures = 0;
            start_next_initialization_command();
        }
        break;
    case PowerPhase::StopHigh:
        if (elapsed(now_ms, s_runtime.phase_started_at_ms, kPowerLowMs))
        {
            digitalWrite(pins().a7682e_pwrkey, HIGH);
            s_runtime.phase_started_at_ms = now_ms;
            s_runtime.power_phase = PowerPhase::Idle;
        }
        break;
    case PowerPhase::Idle:
        if (s_runtime.service_state == ServiceState::Stopping &&
            elapsed(now_ms, s_runtime.phase_started_at_ms, kPowerOffHighMs))
        {
            digitalWrite(pins().a7682e_pwrkey, LOW);
            if (valid_pin(pins().a7682e_enable))
            {
                digitalWrite(pins().a7682e_enable, LOW);
            }
            modem_stop_uart();
            s_runtime.service_state = ServiceState::Off;
            set_event("4G off");
        }
        break;
    }
}

} // namespace

bool is_supported()
{
    return true;
}

const Config& config()
{
    load_config_once();
    return s_runtime.config;
}

const Status& status()
{
    load_config_once();
    return s_runtime.status;
}

bool save_config(const Config& next)
{
    ::platform::ui::settings_store::ScopedChangeBatch changes;
    load_config_once();
    if (!persist_bool("auto_answer", next.auto_answer) ||
        !persist_uint("speaker_gain", next.speaker_gain) ||
        !persist_uint("microphone_gain", next.microphone_gain) ||
        !persist_uint("smtp_port", next.smtp_port) ||
        !persist_uint("smtp_security", next.smtp_security) ||
        !persist_string("apn", next.apn) ||
        !persist_string("apn_user", next.apn_user) ||
        !persist_string("apn_password", next.apn_password) ||
        !persist_string("smsc", next.smsc) ||
        !persist_string("smtp_host", next.smtp_host) ||
        !persist_string("smtp_user", next.smtp_user) ||
        !persist_string("smtp_password", next.smtp_password) ||
        !persist_string("smtp_from", next.smtp_from) ||
        !persist_string(kRecipientKey, next.smtp_default_recipient) ||
        !persist_bool("enabled", next.enabled))
        return false;

    if (next.enabled && (s_runtime.config.microphone_gain != next.microphone_gain ||
                         s_runtime.config.speaker_gain != next.speaker_gain))
        s_runtime.reconfigure = true;
    s_runtime.config = next;
    return set_enabled(next.enabled);
}

bool set_user_enabled(bool enabled)
{
    return !airplane_mode::radios_blocked() && set_enabled(enabled);
}

bool set_enabled(bool enabled)
{
    ::platform::ui::settings_store::ScopedChangeBatch changes;
    load_config_once();
    if (s_runtime.config.enabled != enabled)
    {
        if (!persist_bool("enabled", enabled)) return false;
        s_runtime.config.enabled = enabled;
    }
    s_runtime.status.enabled = enabled && !airplane_mode::radios_blocked();
    if (s_runtime.status.enabled)
    {
        // A quick off/on still needs to complete the previous power-down.
        if (s_runtime.service_state == ServiceState::Off) start_power_on();
    }
    else if (s_runtime.service_state == ServiceState::Off)
    {
        ensure_powered_off();
    }
    else if (s_runtime.service_state != ServiceState::Stopping)
    {
        begin_power_down();
    }
    return true;
}

bool dial(const char* number)
{
    auto& r = s_runtime;
    if (!is_safe_phone_number(number) || r.service_state != ServiceState::Ready ||
        !r.status.network_registered || !r.status.sim_ready || r.command != CommandTag::None ||
        r.status.call_state != CallState::Idle)
    {
        set_event("Dial unavailable");
        return false;
    }
    std::snprintf(r.command_buffer, sizeof(r.command_buffer), "ATD%s;", number);
    copy_text(r.status.incoming_number, sizeof(r.status.incoming_number), number);
    set_call(CallState::Dialing);
    send_command(r.command_buffer, CommandTag::Dial, 15000);
    return true;
}

bool answer()
{
    auto& r = s_runtime;
    if (r.status.taking_message || r.status.call_state != CallState::Incoming || is_blocked(r.status.incoming_number) ||
        r.command == CommandTag::Answer || r.hang_pending ||
        r.command == CommandTag::HangUp || !r.status.powered)
    {
        set_event("No incoming call");
        return false;
    }
    // Queue the user's choice while a poll or SMS occupies the UART. The
    // terminal call indication cancels the request before a later call.
    r.auto_answer_pending = r.command != CommandTag::None || r.service_state != ServiceState::Ready;
    if (!r.auto_answer_pending) send_command("ATA", CommandTag::Answer, 15000);
    set_event("Answering");
    return true;
}

bool hang_up()
{
    auto& r = s_runtime;
    if (r.status.call_state == CallState::Idle || r.command == CommandTag::HangUp || !r.status.powered)
    {
        set_event("No active call");
        return false;
    }
    r.auto_answer_pending = false;
    if (r.status.taking_message && r.status.recording)
    {
        finish_mailbox("Saving message");
        return true;
    }
    r.hang_pending = r.command != CommandTag::None || r.service_state != ServiceState::Ready;
    if (!r.hang_pending) send_command("AT+CHUP", CommandTag::HangUp, 10000);
    set_event("Ending call");
    return true;
}

bool set_muted(bool muted)
{
    auto& r = s_runtime;
    if (r.status.taking_message || r.status.call_state != CallState::Active || r.command != CommandTag::None || r.hang_pending) return false;
    if (muted == r.status.muted) return true;
    send_command(muted ? "AT+CMUT=1" : "AT+CMUT=0", muted ? CommandTag::Mute : CommandTag::Unmute);
    return true;
}

bool set_voicemail_enabled(bool enabled)
{
    load_config_once();
    auto& r = s_runtime;
    if (r.status.taking_message) return false;
    settings_store::put_bool(kSettingsNamespace, "voicemail", enabled);
    if (settings_store::get_bool(kSettingsNamespace, "voicemail", !enabled) != enabled) return false;
    r.status.voicemail_enabled = enabled;
    r.greeting_checked = r.greeting_ok = r.upload_pending = false;
    r.status.voicemail_ready = false;
    return true;
}

bool set_voicemail_delay(uint8_t seconds)
{
    load_config_once();
    if (!valid_delay(seconds)) return false;
    settings_store::put_uint(kSettingsNamespace, "vm_delay", seconds);
    if (settings_store::get_uint(kSettingsNamespace, "vm_delay", 0) != seconds) return false;
    s_runtime.status.voicemail_delay_seconds = seconds;
    return true;
}

namespace
{
bool message_metadata(size_t offset, std::string& value)
{
    load_config_once();
    const auto& files = s_runtime.library.recordings;
    return offset < files.count && settings_store::get_string(kSettingsNamespace, files.items[offset], value) &&
           value.size() <= 51 && value.find(',') != std::string::npos;
}
} // namespace

bool read_voice_sender(size_t offset, char* out, size_t size)
{
    std::string value;
    if (!out || !message_metadata(offset, value)) return false;
    const char* number = value.c_str() + value.find(',') + 1;
    if (!library::valid_number(number) || std::strlen(number) >= size) return false;
    copy_text(out, size, number);
    return true;
}

bool read_voice_time(size_t offset, uint32_t& utc)
{
    std::string value;
    if (!message_metadata(offset, value)) return false;
    char* end = nullptr;
    const auto timestamp = std::strtoul(value.c_str(), &end, 10);
    if (*end != ',' || timestamp < sys::kMinimumPlausibleEpoch || timestamp > UINT32_MAX) return false;
    utc = static_cast<uint32_t>(timestamp);
    return true;
}

bool set_blocked(const char* number, bool blocked)
{
    load_config_once();
    if (!library::valid_number(number)) return false;
    auto& catalog = s_runtime.library;
    const auto index = catalog.find(number);
    if (blocked == (index < catalog.blocked.count)) return true;
    if (!catalog.blocked.change(blocked ? number : nullptr, index)) return false;
    ++s_runtime.status.library_revision;
    return true;
}

bool is_blocked(const char* number)
{
    load_config_once();
    return s_runtime.library.find(number) < s_runtime.library.blocked.count;
}

bool read_blocked(size_t offset, char* number, size_t capacity)
{
    load_config_once();
    return s_runtime.library.blocked.read(offset, number, capacity);
}

bool read_recording(size_t offset, char* name, size_t capacity)
{
    load_config_once();
    return s_runtime.library.recordings.read(offset, name, capacity);
}

namespace
{
bool file_command(size_t offset, bool play)
{
    auto& r = s_runtime;
    if (r.service_state != ServiceState::Ready || r.command != CommandTag::None ||
        r.status.call_state != CallState::Idle || r.status.playing || r.status.recording ||
        !read_recording(offset, r.pending_file, sizeof(r.pending_file))) return false;
    r.file_offset = offset;
    std::snprintf(r.command_buffer, sizeof(r.command_buffer),
                  play ? "AT+CCMXPLAY=\"C:/%s\",0,0" : "AT+FSDEL=\"C:/%s\"", r.pending_file);
    send_command(r.command_buffer, play ? CommandTag::Play : CommandTag::DeleteFile);
    set_event(play ? "Opening recording" : "Deleting recording");
    return true;
}
} // namespace

bool play_recording(size_t offset) { return file_command(offset, true); }
bool delete_recording(size_t offset) { return file_command(offset, false); }

bool stop_playback()
{
    auto& r = s_runtime;
    if (!r.status.playing && r.command != CommandTag::Play) return true;
    r.stop_playback_pending = true;
    if (r.command == CommandTag::None) send_command("AT+CCMXSTOP", CommandTag::StopPlay);
    return true;
}

bool read_call(size_t newest_offset, char* number, size_t capacity, CallKind& kind)
{
    const auto count = s_runtime.status.call_count;
    if (newest_offset >= 5 || newest_offset >= count || !number) return false;
    const auto& entry = s_runtime.calls[(count - newest_offset - 1) % 5];
    if (std::strlen(entry.number) >= capacity) return false;
    copy_text(number, capacity, entry.number);
    kind = entry.kind;
    return true;
}

bool read_sms(size_t newest_offset, char* sender, size_t sender_capacity, char* body, size_t body_capacity)
{
    const auto& r = s_runtime;
    if (!r.inbox || newest_offset >= kInboxDepth || newest_offset >= r.status.received_sms_count ||
        !sender || !body) return false;
    const auto& message = r.inbox->messages[(r.inbox->next + kInboxDepth - newest_offset - 1) % kInboxDepth];
    if (std::strlen(message.sender) >= sender_capacity || std::strlen(message.body) >= body_capacity) return false;
    copy_text(sender, sender_capacity, message.sender);
    copy_text(body, body_capacity, message.body);
    return true;
}

bool send_sms(const char* recipient, const char* body)
{
    auto& r = s_runtime;
    if (r.command == CommandTag::SmsSubmit || r.command == CommandTag::SmsPrompt || r.command == CommandTag::Drain) return false;
    if (r.service_state != ServiceState::Ready || !r.status.sms_ready || r.status.call_state != CallState::Idle ||
        r.command != CommandTag::None)
    {
        set_sms_event(r.status.sms_ready ? "Modem busy" : "SMS unavailable");
        return false;
    }
    const size_t length = pdu::encode_submit(recipient, body, r.sms.hex, sizeof(r.sms.hex), r.config.smsc);
    if (!length)
    {
        set_sms_event("Check number / SMS length");
        return false;
    }
    r.sms.referenced = false;
    std::snprintf(r.command_buffer, sizeof(r.command_buffer), "AT+CMGS=%u", static_cast<unsigned>(length));
    send_command(r.command_buffer, CommandTag::SmsPrompt, 15000);
    set_sms_event("Preparing SMS");
    return true;
}

bool set_data_enabled(bool enabled)
{
    load_config_once();
    auto& r = s_runtime;
    if (r.command >= CommandTag::EmailPdpContext && r.command <= CommandTag::EmailSend) return false;
    ::platform::ui::settings_store::put_bool(kSettingsNamespace, "data_enabled", enabled);
    if (::platform::ui::settings_store::get_bool(kSettingsNamespace, "data_enabled", !enabled) != enabled) return false;
    // Keep the carrier's LTE and IMS bearers intact for voice and SMS.
    r.status.data_enabled = enabled;
    r.status.data_ready = false;
    r.data_requested = enabled;
    return true;
}

bool request_time_sync()
{
    if (!s_runtime.status.network_registered || !s_runtime.status.modem_ready) return false;
    s_runtime.clock_requested = true;
    s_runtime.status.clock_synced = false;
    return true;
}

bool send_email(const char* recipient, const char* subject, const char* body)
{
    const Config& current = config();
    if (!s_runtime.status.data_enabled || !s_runtime.status.network_registered)
    {
        set_event("Mobile data unavailable");
        return false;
    }
    const char* target = has_text(recipient) ? recipient : current.smtp_default_recipient;
    if (!is_safe_quoted_parameter(target) || !is_safe_payload(subject) || !is_safe_payload(body) ||
        (has_text(current.apn) && !is_safe_quoted_parameter(current.apn)) ||
        (has_text(current.apn_user) && !is_safe_quoted_parameter(current.apn_user)) ||
        (has_text(current.apn_password) && !is_safe_quoted_parameter(current.apn_password)) ||
        !is_safe_quoted_parameter(current.smtp_host) || !is_safe_quoted_parameter(current.smtp_user) ||
        !is_safe_quoted_parameter(current.smtp_password) || !is_safe_quoted_parameter(current.smtp_from) ||
        s_runtime.status.call_state != CallState::Idle ||
        s_runtime.service_state != ServiceState::Ready || s_runtime.command != CommandTag::None)
    {
        set_event("Email configuration incomplete");
        return false;
    }
    copy_text(s_runtime.email.recipient, sizeof(s_runtime.email.recipient), target);
    copy_text(s_runtime.email.subject, sizeof(s_runtime.email.subject), subject);
    copy_text(s_runtime.email.body, sizeof(s_runtime.email.body), body);
    s_runtime.email_step = s_runtime.status.data_ready && !has_text(current.apn) && !has_text(current.apn_user) ? 3 : 0;
    start_next_email_command();
    return true;
}

namespace
{
// Voicemail never shares the manual answer path. In particular an outgoing
// or a manually answered call cannot transition into caller capture.
bool service_mailbox(uint32_t now)
{
    auto& r = s_runtime;
    auto& s = r.status;
    using Stage = Runtime::Mailbox;
    if (r.mailbox == Stage::Greeting)
    {
        if (r.greeting_finished)
        {
            r.mailbox = Stage::Collecting;
            r.recording_ack = 0;
            std::snprintf(r.command_buffer, sizeof(r.command_buffer), "AT+CREC=2,\"C:/%s\"", r.pending_file);
            send_command(r.command_buffer, CommandTag::Record);
        }
        else if (elapsed(now, r.mailbox_started, 15000U)) finish_mailbox("Greeting timed out");
        return true;
    }
    if (r.mailbox == Stage::Collecting && elapsed(now, r.mailbox_started, 60000U))
    {
        finish_mailbox("Saving message");
        send_command("AT+CREC=0", CommandTag::StopRecord);
        return true;
    }
    if (s.call_state != CallState::Incoming || !s.voicemail_ready || r.blocking || s.taking_message ||
        !elapsed(now, r.first_ring, static_cast<uint32_t>(s.voicemail_delay_seconds) * 1000U)) return false;
    if (r.library.blocked.count && !has_text(s.incoming_number)) return false;
    if (!r.library.reserve(r.pending_file, sizeof(r.pending_file)))
    {
        r.greeting_ok = false;
        set_event("Voicemail unavailable");
        return false;
    }
    r.message_time = sys::epoch_seconds_now();
    copy_text(r.message_from, sizeof(r.message_from), s.incoming_number);
    r.mailbox = Stage::Muting;
    s.taking_message = true;
    send_command("AT+CMUT=1", CommandTag::VoicemailMute);
    set_event("Preparing voicemail");
    return true;
}

bool prepare_greeting()
{
    auto& r = s_runtime;
    if (!r.status.voicemail_enabled || !r.status.recording_supported || r.library.recordings.full()) return false;
    if (!r.greeting_checked)
    {
        r.greeting_checked = true;
        send_command("AT+FSATTRI=\"C:/TMHELLO.amr\"", CommandTag::CheckGreeting);
        return true;
    }
    if (!r.upload_pending) return false;
    r.upload_pending = false;
    r.upload_offset = 0;
    std::snprintf(r.command_buffer, sizeof(r.command_buffer), "AT+CFTRANRX=\"C:/TMHELLO.amr\",%u",
                  static_cast<unsigned>(sizeof(voicemail::greeting)));
    send_command(r.command_buffer, CommandTag::UploadPrompt);
    return true;
}

void service_ready(uint32_t now)
{
    auto& r = s_runtime;
    r.status.voicemail_ready = r.status.voicemail_enabled && r.greeting_ok && r.status.recording_supported &&
                               !r.library.recordings.full();
    if (r.command != CommandTag::None || r.expected_tpdu) return;
    if (r.ensure_stopped)
    {
        send_command("AT+CREC=0", CommandTag::StopRecord);
        return;
    }
    if (r.ensure_unmuted)
    {
        send_command("AT+CMUT=0", CommandTag::Unmute);
        return;
    }
    if (r.stop_playback_pending)
    {
        send_command("AT+CCMXSTOP", CommandTag::StopPlay);
        return;
    }
    if (r.status.call_state != CallState::Idle)
    {
        if (r.status.call_state == CallState::Incoming && is_blocked(r.status.incoming_number))
        {
            r.auto_answer_pending = false;
            if (!r.blocking)
            {
                r.blocking = true;
                (void)hang_up();
                return;
            }
        }
        if (r.hang_pending) (void)hang_up();
        else if (r.auto_answer_pending && (!r.library.blocked.count || has_text(r.status.incoming_number))) (void)answer();
        else if (!service_mailbox(now) && elapsed(now, r.call_checked, 2000))
        {
            r.call_checked = now;
            r.call_seen = false;
            send_command("AT+CLCC", CommandTag::CheckCalls, 3000);
        }
        return;
    }
    if (r.pending_count && r.pdu_mode)
    {
        send_command(r.pending[0].sim ? "AT+CPMS=\"SM\"" : "AT+CPMS=\"ME\"", CommandTag::SelectStorage);
        return;
    }
    if (prepare_greeting()) return;
    // Recheck the SIM and registration after boot, while searching, and
    // after losing service. Polling never changes the foreground call result.
    if (r.reconfigure || (r.status.sim_ready && (!r.pdu_mode || !r.notifications) &&
                          elapsed(now, r.setup_checked, 15000U)))
    {
        r.reconfigure = false;
        r.poll_step = 0;
        r.init_step = 0;
        r.service_state = ServiceState::Initializing;
        r.at_failures = 0;
        start_next_initialization_command();
        return;
    }
    if (r.status.network_registered && !r.poll_step)
    {
        if (r.clock_requested || (!r.status.clock_synced && elapsed(now, r.clock_checked, 30000U)))
        {
            r.clock_requested = false;
            r.clock_checked = now;
            r.clock_sample = 0;
            send_command("AT+CCLK?", CommandTag::ReadClock);
            return;
        }
        if (r.status.data_enabled && (r.data_requested ||
                                      elapsed(now, r.data_checked, r.status.data_ready ? 120000U : 30000U)))
        {
            r.data_requested = false;
            query_data(false);
            return;
        }
    }
    const bool settled = r.status.network_registered && r.status.rssi >= 0;
    if (!r.poll_step && !elapsed(now, r.network_checked, settled ? 30000U : 5000U)) return;
    switch (r.poll_step++)
    {
    case 0:
        send_command("AT+CPIN?", CommandTag::InitSim);
        break;
    case 1:
        send_command("AT+CREG?", CommandTag::InitRegistration);
        break;
    case 2:
        send_command("AT+CEREG?", CommandTag::InitLteRegistration);
        break;
    case 3:
        send_command("AT+CSQ", CommandTag::InitSignal);
        break;
    case 4:
        send_command("AT+CIREG?", CommandTag::InitImsRegistration);
        break;
    default:
        if (r.status.network_registered) send_command("AT+COPS?", CommandTag::InitOperator);
        else r.status.operator_name[0] = '\0';
        r.network_checked = now;
        r.poll_step = 0;
        break;
    }
}
} // namespace

void tick()
{
    load_config_once();
    auto& r = s_runtime;
    const uint32_t now_ms = millis();
    if (airplane_mode::pending() && r.status.enabled)
    {
        // Suppress RF while the modem powers down. Preserve the user's
        // choice for the next boot without an airplane override.
        (void)set_enabled(r.config.enabled);
    }
    if (r.service_state == ServiceState::Off)
    {
        if (r.status.enabled) start_power_on();
        else ensure_powered_off();
    }
    service_power(now_ms);
    if (r.service_state == ServiceState::Off || r.service_state == ServiceState::Stopping) return;
    if (r.service_state == ServiceState::Fault && elapsed(now_ms, r.network_checked, 15000))
    {
        r.service_state = ServiceState::Initializing;
        r.init_step = r.at_failures = 0;
        start_next_initialization_command();
    }

    if (r.expected_tpdu && elapsed(now_ms, r.header_started, 2000)) r.expected_tpdu = 0;
    receive_modem_data();
    if (r.command == CommandTag::UploadGreeting && r.upload_offset < sizeof(voicemail::greeting))
    {
        // Bound work per pass. The modem expects exactly its byte count,
        // not a Ctrl-Z terminator or a second AT command.
        const auto remaining = sizeof(voicemail::greeting) - r.upload_offset;
        const size_t bytes = remaining < 64 ? remaining : 64;
        r.upload_offset += s_modem_serial.write(voicemail::greeting + r.upload_offset, bytes);
    }
    if (r.command != CommandTag::None && reached_deadline(now_ms, r.command_deadline_ms))
        command_failed("AT timeout");
    if (r.service_state == ServiceState::Initializing && r.command == CommandTag::None &&
        reached_deadline(now_ms, r.command_deadline_ms)) start_next_initialization_command();
    if (r.service_state == ServiceState::Ready) service_ready(millis());
}

ServiceState service_state()
{
    return s_runtime.service_state;
}

const char* service_state_label(ServiceState state)
{
    switch (state)
    {
    case ServiceState::Off:
        return airplane_mode::active() ? "AIRPLANE" : "OFF";
    case ServiceState::Starting:
        return "STARTING";
    case ServiceState::Initializing:
        return "INITIALIZING";
    case ServiceState::Ready:
        return "READY";
    case ServiceState::Stopping:
        return "STOPPING";
    case ServiceState::Fault:
        return "FAULT";
    }
    return "UNKNOWN";
}

const char* call_state_label(CallState state)
{
    switch (state)
    {
    case CallState::Idle:
        return "IDLE";
    case CallState::Dialing:
        return "DIALING";
    case CallState::Incoming:
        return "INCOMING";
    case CallState::Active:
        return "ACTIVE";
    }
    return "UNKNOWN";
}

} // namespace platform::ui::a7682e

#endif
