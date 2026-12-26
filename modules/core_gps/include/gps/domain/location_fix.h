#pragma once

#include "gps/domain/gps_state.h"

#include <cmath>
#include <cstdint>

namespace gps
{

struct LocationFix
{
    bool valid = false;
    double latitude = 0.0;
    double longitude = 0.0;
    float altitude_m = 0.0f;
    float speed_mps = 0.0f;
    float course_deg = 0.0f;
    bool has_altitude = false;
    bool has_speed = false;
    bool has_course = false;
    uint8_t satellites = 0;
    float hdop = 0.0f;
    uint64_t epoch_seconds = 0;
    uint32_t observed_at_ms = 0;
};

// All observation ticks use the same wrapping monotonic millisecond clock.
// Tick zero is a valid observation; validity, not a zero timestamp, admits a fix.
inline bool validLocationCoordinates(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::isfinite(longitude) &&
           latitude >= -90.0 && latitude <= 90.0 && longitude >= -180.0 && longitude <= 180.0;
}

inline uint32_t locationFixAgeMs(const LocationFix& fix, uint32_t now_ms)
{
    return fix.valid ? now_ms - fix.observed_at_ms : UINT32_MAX;
}

inline bool isFreshLocationFix(const LocationFix& fix, uint32_t now_ms, uint32_t maximum_age_ms)
{
    return fix.valid && validLocationCoordinates(fix.latitude, fix.longitude) &&
           locationFixAgeMs(fix, now_ms) <= maximum_age_ms;
}

inline bool isFreshGpsState(const GpsState& state, uint32_t maximum_age_ms)
{
    return state.valid && state.age != UINT32_MAX && state.age <= maximum_age_ms &&
           validLocationCoordinates(state.lat, state.lng);
}

// sampled_at_ms/epoch describe the read, not a new GNSS observation. Preserve
// the source age when projecting it into an observation timestamp (including wrap).
inline LocationFix locationFixFromGpsState(const GpsState& state,
                                           uint32_t sampled_at_ms,
                                           uint64_t epoch_seconds = 0,
                                           float hdop = 0.0f)
{
    LocationFix fix{};
    fix.valid = state.valid && state.age != UINT32_MAX && validLocationCoordinates(state.lat, state.lng);
    fix.latitude = state.lat;
    fix.longitude = state.lng;
    fix.altitude_m = static_cast<float>(state.alt_m);
    fix.speed_mps = static_cast<float>(state.speed_mps);
    fix.course_deg = static_cast<float>(state.course_deg);
    fix.has_altitude = state.has_alt;
    fix.has_speed = state.has_speed;
    fix.has_course = state.has_course;
    fix.satellites = state.satellites;
    fix.hdop = hdop;
    const uint32_t age_seconds = state.age / 1000U;
    fix.epoch_seconds = fix.valid && epoch_seconds >= age_seconds ? epoch_seconds - age_seconds : 0;
    fix.observed_at_ms = fix.valid ? sampled_at_ms - state.age : 0;
    return fix;
}

inline GpsState gpsStateFromLocationFix(const LocationFix& fix, uint32_t now_ms)
{
    GpsState state{};
    state.valid = fix.valid && validLocationCoordinates(fix.latitude, fix.longitude);
    state.lat = fix.latitude;
    state.lng = fix.longitude;
    state.alt_m = fix.has_altitude ? static_cast<double>(fix.altitude_m) : 0.0;
    state.speed_mps = fix.has_speed ? static_cast<double>(fix.speed_mps) : 0.0;
    state.course_deg = fix.has_course ? static_cast<double>(fix.course_deg) : 0.0;
    state.has_alt = fix.has_altitude;
    state.has_speed = fix.has_speed;
    state.has_course = fix.has_course;
    state.satellites = fix.satellites;
    state.age = state.valid ? locationFixAgeMs(fix, now_ms) : UINT32_MAX;
    return state;
}

} // namespace gps
