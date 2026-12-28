#pragma once

#include "aprs_runtime/settings_editor.h"
#include "radio_aprs/aprs_service.h"
#include "ui/localization.h"
#include "ui_aprs_runtime/duration.h"
#include "ui_aprs_runtime/received_summary.h"
#include <cstdio>

namespace ui::aprs_runtime::station
{
using ::ui::i18n::tr;

inline const char* durationTitle(std::string_view key)
{
    if (key == "position.maximum_fix_age_ms") return "Max fix age";
    if (key == "beacon.interval_ms") return "Timed interval";
    if (key == "beacon.minimum_gap_ms") return "Minimum gap";
    if (key.ends_with(".slow_interval_ms")) return "Slow interval";
    if (key.ends_with(".fast_interval_ms")) return "Fast interval";
    if (key.ends_with(".turn_minimum_gap_ms")) return "Min turn gap";
    return nullptr;
}

inline const char* privacy(unsigned level)
{
    // APRS masks 0 to 4 digits of uncompressed minutes. Latitude cell
    // heights are approximate; longitude width varies with latitude.
    switch (level)
    {
    case 0:
        return tr("Precise");
    case 1:
        return tr("~185 m");
    case 2:
        return tr("~1.85 km");
    case 3:
        return tr("~18.5 km");
    case 4:
        return tr("~111 km");
    default:
        return tr("Invalid value");
    }
}

inline std::string privacyOptions()
{
    std::string options = privacy(0);
    for (unsigned i = 1; i <= 4; ++i)
    {
        options += '\n';
        options += privacy(i);
    }
    return options;
}

inline std::string next(const ::aprs::BeaconStatus& b)
{
    using S = ::aprs::BeaconState;
    switch (b.state)
    {
    case S::Disabled:
        return tr("APRS off");
    case S::TxDisabled:
        return tr("RF transmit off");
    case S::RadioUnavailable:
        return tr("Waiting for radio");
    case S::Manual:
        return tr("Automatic beacon off");
    case S::WaitingPosition:
        return tr("Waiting for position");
    case S::WaitingMotion:
        return tr("Waiting for motion");
    case S::Suspended:
        return tr("Paused");
    case S::InFlight:
        return tr("Sending");
    case S::Pending:
        return tr("Queued");
    case S::Scheduled:
    {
        if (!b.remaining_ms) return tr("Due now");
        const unsigned seconds = b.remaining_ms / 1000 + (b.remaining_ms % 1000 != 0);
        char time[20];
        std::snprintf(time, sizeof(time), "%02u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
        return time;
    }
    }
    return tr("Paused");
}

inline const char* last(const ::aprs::BeaconStatus& b)
{
    if (!b.has_last_tx) return tr("No beacons yet");
    switch (b.last_tx)
    {
    case radio_link::TxEvidence::ConfirmedOnAir:
        return tr("On air confirmed");
    case radio_link::TxEvidence::AcceptedByRadio:
        return tr("Radio accepted");
    case radio_link::TxEvidence::Failed:
        return tr("Beacon failed");
    default:
        return tr("Outcome unknown");
    }
}

inline const char* source(const ::aprs::PositionSettings& p)
{
    switch (p.source)
    {
    case ::aprs::PositionSource::Manual:
        return p.manual.configured ? tr("Manual position") : tr("Not configured");
    case ::aprs::PositionSource::LocalGnss:
        return tr("Local GNSS");
    case ::aprs::PositionSource::Saved:
        return p.saved_slot < p.saved.size() && p.saved[p.saved_slot].location.configured ? tr("Saved positions") : tr("Not configured");
    default:
        return tr("Not configured");
    }
}

// The page's existing settings buffers double as the draft. No second copy
// of the subscription lists or saved positions is retained during setup.
struct Setup
{
    enum class Step
    {
        Identity,
        Location,
        Radio,
        Review
    };
    Step step = Step::Identity;
    bool active = false;
    bool latitude = false;
    bool longitude = false;
    bool original_reconnect = false;
    bool saving_radio = false;
    bool radio_saved = false;

    void start(::aprs::Settings& settings, bool reconnect)
    {
        *this = {};
        active = true;
        original_reconnect = reconnect;
        latitude = longitude = settings.position.manual.configured;
        settings.position.source = ::aprs::PositionSource::Manual;
        settings.beacon.mode = ::aprs::BeaconMode::Timed;
        settings.beacon.route = ::aprs::Route::Radio;
        settings.beacon.include_motion = false;
    }
};
} // namespace ui::aprs_runtime::station
