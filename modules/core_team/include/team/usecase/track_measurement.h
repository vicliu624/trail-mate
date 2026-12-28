#pragma once

#include "../../../../core_communication/include/communication/position.h"
#include "team/protocol/team_track.h"

namespace team::position
{
inline constexpr uint32_t kTrackIntervalMs = 120000;

// A track slot represents a measurement from its own sample interval.
inline bool trackPoint(double lat, double lon, bool valid, uint32_t age_ms, proto::TeamTrackPoint* out)
{
    if (!out) return false;
    *out = {};
    using namespace ::communication::position;
    if (evaluate(Basis::Measurement, Purpose::RecordTrack, lat, lon, valid, age_ms >= kTrackIntervalMs) != Decision::Available)
        return false;
    out->lat_e7 = static_cast<int32_t>(std::lround(lat * 1e7));
    out->lon_e7 = static_cast<int32_t>(std::lround(lon * 1e7));
    return true;
}

template <typename Fix>
inline bool trackPoint(const Fix& fix, proto::TeamTrackPoint* out)
{
    return trackPoint(fix.lat, fix.lng, fix.valid && !fix.simulated, fix.age, out);
}
} // namespace team::position
