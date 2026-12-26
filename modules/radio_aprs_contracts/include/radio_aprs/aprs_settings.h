#pragma once

#include "radio_aprs/communication_types.h"

namespace aprs
{

using StationId = communication::AprsStationId;

enum class Route : std::uint8_t
{
    Radio,
    Internet,
    Auto,
};

enum class PositionSource : std::uint8_t
{
    None,
    LocalGnss,
    Manual,
    Saved,
};

struct StoredLocation
{
    bool configured = false;
    double latitude = 0.0;
    double longitude = 0.0;
    bool has_altitude = false;
    double altitude_meters = 0.0;
};

struct SavedPosition
{
    communication::Text<16> name;
    StoredLocation location;
};

struct PositionSettings
{
    PositionSource source = PositionSource::None;
    std::uint8_t saved_slot = 0;
    StoredLocation manual;
    std::array<SavedPosition, 10> saved{};
    std::uint32_t maximum_fix_age_ms = 30000;
};

struct Path
{
    std::array<StationId, 8> via{};
    std::uint8_t count = 0;
};

enum class BeaconMode : std::uint8_t
{
    Manual,
    Timed,
    Smart,
};

struct SmartBeaconProfile
{
    double slow_knots = 1.0;
    double fast_knots = 30.0;
    double turn_minimum_knots = 1.0;
    double turn_angle_degrees = 30.0;
    double turn_slope = 30.0;
    std::uint32_t slow_interval_ms = 1800000;
    std::uint32_t fast_interval_ms = 60000;
    std::uint32_t turn_minimum_gap_ms = 30000;
};

struct BeaconSettings
{
    bool automatic_enabled = false;
    BeaconMode mode = BeaconMode::Manual;
    Route route = Route::Radio;
    Path path;
    std::uint32_t interval_ms = 600000;
    std::uint32_t minimum_gap_ms = 30000;
    std::array<SmartBeaconProfile, 3> smart_profiles{{{}, {0.5, 8, 0.5, 30, 15, 1800000, 120000, 60000}, {0.2, 3, 0.2, 40, 5, 1800000, 180000, 120000}}};
    std::uint8_t smart_profile = 0;
    std::array<communication::Text<60>, 5> status{};
    std::uint8_t status_slot = 0;
    std::uint8_t status_every = 1;
    std::uint8_t ambiguity = 0;
    bool include_motion = true;
    bool include_altitude = true;
    bool advertise_messaging = true;
};

struct MessageSettings
{
    Route default_route = Route::Radio;
    Path path;
    bool request_ack = true;
    std::uint8_t maximum_attempts = 6;
    std::array<communication::Text<9>, 5> group_addressees{{{{'A', 'L', 'L'}, 3}, {{'C', 'Q'}, 2}, {{'Q', 'S', 'T'}, 3}, {{'Y', 'A', 'E', 'S', 'U'}, 5}, {}}};
    std::uint8_t group_count = 4;
    std::array<communication::Text<5>, 8> bulletin_groups{};
    std::uint8_t bulletin_group_count = 0;
};

struct InternetSettings
{
    // Reserved capability: enabling an unimplemented route must be rejected.
    bool enabled = false;
    communication::Text<128> host{{'r', 'o', 't', 'a', 't', 'e', '.', 'a', 'p', 'r', 's', '2', '.', 'n', 'e', 't'}, 16};
    std::uint16_t port = 14580;
    communication::Text<5> passcode{{'-', '1'}, 2};
    communication::Text<128> filter;
    bool gateway_rx = false;
    bool gateway_tx = false;
};

struct PresentationSettings
{
    bool show_age = true;
    bool show_path = true;
    bool show_distance = true;
    bool aprs_map_layer = true;
    std::uint8_t station_category_mask = 0x7f;
    communication::Text<9> destination_filter;
};

struct NotificationSettings
{
    bool private_messages = true;
    bool groups = false;
    bool bulletins = false;
    bool wake_screen = false;
    std::uint16_t alert_seconds = 0;
    std::uint8_t sound_mask = 0;
    std::uint8_t report_popup_mask = 0;
    std::uint8_t report_sound_mask = 0;
};

struct Settings
{
    // Source schema is independent from aprs-weave's serialized wire revisions.
    std::uint16_t schema_version = 1;
    bool enabled = false;
    bool radio_tx_permitted = false;
    StationId local_station;
    std::array<std::array<char, 2>, 4> symbols{{{{'/', '['}}, {{'/', 'b'}}, {{'/', '>'}}, {{'Y', 'Y'}}}};
    std::uint8_t selected_symbol = 0;
    PositionSettings position;
    BeaconSettings beacon;
    MessageSettings messages;
    InternetSettings internet;
    PresentationSettings presentation;
    NotificationSettings notifications;
};

struct SettingsIssue
{
    // Stable field key, e.g. position.manual.latitude; no localized UI strings.
    communication::Text<64> field;
    std::uint16_t rule = 0;
};

} // namespace aprs
