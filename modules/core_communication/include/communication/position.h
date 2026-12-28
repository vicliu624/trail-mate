#pragma once

#include <cmath>
#include <cstdint>

namespace communication::position
{
// Coordinate provenance and the caller's intended use are independent.
// A marker chosen at the current GPS location is still a marker.
enum class Basis : std::uint8_t
{
    Measurement,
    StationSite,
    Report,
    Designated,
    TrackSample,
    Simulation,
    Unclassified
};
enum class Purpose : std::uint8_t
{
    Device,
    FixedBeacon,
    Participant,
    Map,
    Detail,
    ShareTarget,
    History,
    RecordTrack
};
enum class Decision : std::uint8_t
{
    Available,
    Missing,
    Invalid,
    Stale,
    Restricted,
    WrongBasis,
    Changed,
    Unavailable
};

inline Decision evaluate(Basis basis, Purpose purpose, double latitude, double longitude,
                         bool valid, bool stale = false, bool permitted = true)
{
    if (!permitted) return Decision::Restricted;
    if (!valid) return Decision::Missing;
    if (!std::isfinite(latitude) || !std::isfinite(longitude) ||
        latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180)
        return Decision::Invalid;
    if (purpose == Purpose::History) return Decision::Available;
    if (stale) return Decision::Stale;
    switch (basis)
    {
    case Basis::Measurement:
        if (purpose == Purpose::Device || purpose == Purpose::FixedBeacon || purpose == Purpose::RecordTrack) return Decision::Available;
        break;
    case Basis::StationSite:
        if (purpose == Purpose::FixedBeacon) return Decision::Available;
        break;
    case Basis::Report:
        if (purpose == Purpose::Participant || purpose == Purpose::Map || purpose == Purpose::Detail) return Decision::Available;
        break;
    case Basis::Designated:
        if (purpose == Purpose::Map || purpose == Purpose::Detail || purpose == Purpose::ShareTarget) return Decision::Available;
        break;
    case Basis::Simulation:
    case Basis::TrackSample:
    case Basis::Unclassified:
        break;
    }
    return Decision::WrongBasis;
}

// Validate the native precision before multiplying or narrowing. Both axes
// can be zero when the source has explicit coordinate presence.
inline constexpr bool validE7(std::int32_t latitude, std::int32_t longitude)
{
    return latitude >= -900000000 && latitude <= 900000000 && longitude >= -1800000000 && longitude <= 1800000000;
}

inline constexpr bool validE6(std::int32_t latitude, std::int32_t longitude)
{
    return latitude >= -90000000 && latitude <= 90000000 && longitude >= -180000000 && longitude <= 180000000;
}

inline bool e6ToE7(std::int32_t latitude, std::int32_t longitude, std::int32_t& lat_e7, std::int32_t& lon_e7)
{
    if (!validE6(latitude, longitude)) return false;
    lat_e7 = latitude * 10;
    lon_e7 = longitude * 10;
    return true;
}

inline std::uint32_t measurementEpoch(std::uint32_t epoch, std::uint32_t age_ms)
{
    if (age_ms >= 0x80000000U || epoch <= age_ms / 1000U) return 0;
    return epoch - age_ms / 1000U;
}

// Current-device views and explicit GPS shares use fresh measurements.
// Protocol-owned send schedules retain their own policy and clock window.
template <typename Fix>
inline bool currentDevice(const Fix& fix)
{
    constexpr std::uint32_t maximum_age_ms = 5000;
    return evaluate(fix.simulated ? Basis::Simulation : Basis::Measurement, Purpose::Device, fix.lat, fix.lng, fix.valid,
                    fix.age > maximum_age_ms) == Decision::Available;
}
} // namespace communication::position
