#pragma once

#include "gps/domain/location_fix.h"
#include "team/protocol/team_position.h"

namespace ui::presentation_sources
{
enum class PositionSendResult
{
    Sent,
    NoFix,
    EncodingFailed,
    Rejected
};

// Keep the soft-double comparisons and rounding in one small leaf.
[[gnu::noinline]] inline long roundedTelemetry(double input, int scale, int low, int high)
{
    if (!std::isfinite(input)) return high + 1;
    const double value = input * scale;
    if (value <= low) return low;
    if (value >= high) return high;
    return std::lround(value);
}

[[gnu::always_inline]] inline void fillTeamPositionTelemetry(const ::gps::GpsState& fix, ::team::proto::TeamPositionMessage& pos)
{
    using namespace ::team::proto;
    if (fix.has_alt)
    {
        const long altitude = roundedTelemetry(fix.alt_m, 1, -32768, 32767);
        if (altitude <= 32767)
        {
            pos.alt_m = static_cast<int16_t>(altitude);
            pos.flags |= kTeamPosHasAltitude;
        }
    }
    if (fix.has_speed)
    {
        const long speed = roundedTelemetry(fix.speed_mps, 10, 0, 65535);
        if (speed <= 65535)
        {
            pos.speed_dmps = static_cast<uint16_t>(speed);
            pos.flags |= kTeamPosHasSpeed;
        }
    }
    if (fix.has_course)
    {
        const long course = roundedTelemetry(fix.course_deg, 100, 0, 35999);
        if (course <= 35999)
        {
            pos.course_cdeg = static_cast<uint16_t>(course);
            pos.flags |= kTeamPosHasCourse;
        }
    }
    if (fix.satellites)
    {
        pos.sats_in_view = fix.satellites;
        pos.flags |= kTeamPosHasSatellites;
    }
}

[[gnu::noinline]] inline bool fillTeamCoordinates(const ::gps::GpsState& fix, ::team::proto::TeamPositionMessage& pos)
{
    if (!fix.valid || !::gps::validLocationCoordinates(fix.lat, fix.lng)) return false;
    pos.lat_e7 = static_cast<int32_t>(fix.lat * 1e7);
    pos.lon_e7 = static_cast<int32_t>(fix.lng * 1e7);
    return true;
}

// The UI log records exactly the transmitted sample. Transport rejection
// cannot leave a local marker for a position that was never sent.
template <typename Send, typename Record>
[[gnu::always_inline]] inline PositionSendResult sendTeamPosition(const ::gps::GpsState& fix, uint32_t timestamp, Send send, Record record)
{
    using namespace ::team::proto;
    TeamPositionMessage pos{};
    if (!fillTeamCoordinates(fix, pos)) return PositionSendResult::NoFix;
    pos.ts = timestamp;
    fillTeamPositionTelemetry(fix, pos);
    std::vector<uint8_t> payload;
    if (!encodeTeamPositionMessage(pos, payload)) return PositionSendResult::EncodingFailed;
    if (!send(payload)) return PositionSendResult::Rejected;
    record(pos);
    return PositionSendResult::Sent;
}
} // namespace ui::presentation_sources
