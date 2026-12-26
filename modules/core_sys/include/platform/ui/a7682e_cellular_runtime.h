#pragma once

#include <cstddef>
#include <cstdint>

namespace platform::ui::a7682e
{

enum class ServiceState : uint8_t
{
    Off,
    Starting,
    Initializing,
    Ready,
    Stopping,
    Fault,
};

enum class CallState : uint8_t
{
    Idle,
    Dialing,
    Incoming,
    Active,
};

enum class CallKind : uint8_t
{
    Incoming,
    Outgoing,
    Missed,
    Rejected,
};

// All strings are fixed-size so callers can keep configuration outside an ESP
// task stack. Credentials are persisted only in the device settings store.
struct Config
{
    bool enabled = true;
    bool auto_answer = false;
    uint8_t speaker_gain = 5;
    uint8_t microphone_gain = 5;
    uint16_t smtp_port = 465;
    uint8_t smtp_security = 2;
    char apn[64]{};
    char apn_user[48]{};
    char apn_password[64]{};
    char smsc[32]{};
    char smtp_host[96]{};
    char smtp_user[96]{};
    char smtp_password[96]{};
    char smtp_from[96]{};
    char smtp_default_recipient[96]{};
};

struct Status
{
    bool supported = false;
    bool airplane_mode = false;
    bool enabled = false;
    bool powered = false;
    bool modem_ready = false;
    bool sim_ready = false;
    bool network_registered = false;
    bool ims_registered = false;
    bool sms_ready = false;
    bool data_ready = false;
    bool data_enabled = true;
    bool clock_synced = false;
    bool muted = false;
    bool recording = false;
    bool recording_supported = false;
    bool voicemail_enabled = false;
    bool voicemail_ready = false;
    uint8_t voicemail_delay_seconds = 10;
    bool taking_message = false;
    bool playing = false;
    uint32_t library_revision = 0;
    char recording_name[40]{};
    bool smtps_available = false;
    int16_t rssi = -1;
    CallState call_state = CallState::Idle;
    uint32_t call_count = 0;
    uint32_t received_sms_count = 0;
    char operator_name[40]{};
    char incoming_number[40]{};
    char last_sms_sender[40]{};
    char last_sms_body[512]{};
    char sms_event[40]{};
    char last_event[80]{};
};

// The service is intentionally tick-driven: it shares the existing Arduino
// application loop and never creates a second task or blocks the UI.
void tick();

bool is_supported();
const Config& config();
const Status& status();

bool save_config(const Config& next);
bool set_user_enabled(bool enabled);
bool set_enabled(bool enabled);
bool set_data_enabled(bool enabled);
bool request_time_sync();

bool dial(const char* number);
bool answer();
bool hang_up();
bool set_muted(bool muted);
bool set_voicemail_enabled(bool enabled);
bool set_voicemail_delay(uint8_t seconds);
bool read_voice_sender(size_t offset, char* out, size_t size);
bool read_voice_time(size_t offset, uint32_t& utc);
bool set_blocked(const char* number, bool blocked);
bool is_blocked(const char* number);
bool read_blocked(size_t offset, char* number, size_t capacity);
bool read_recording(size_t offset, char* name, size_t capacity);
bool play_recording(size_t offset);
bool stop_playback();
bool delete_recording(size_t offset);
bool read_call(size_t newest_offset, char* number, size_t capacity, CallKind& kind);
bool send_sms(const char* recipient, const char* body);
bool read_sms(size_t newest_offset, char* sender, size_t sender_capacity, char* body, size_t body_capacity);
bool send_email(const char* recipient, const char* subject, const char* body);

const char* service_state_label(ServiceState state);
ServiceState service_state();
const char* call_state_label(CallState state);

} // namespace platform::ui::a7682e
