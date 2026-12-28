#pragma once

#include "../../../../core_communication/include/communication/position.h"
#include "team/domain/team_types.h"
#include "team/protocol/team_chat.h"
#include "team/protocol/team_location_marker.h"
#include "team/protocol/team_position.h"

#include <cmath>
#include <vector>

namespace team::position
{
enum class PositionSendResult
{
    Sent,
    NoFix,
    EncodingFailed,
    Rejected,
    Unavailable,
    SentNotRecorded
};

struct ReportAccess
{
    TeamId team_id{};
    uint32_t security_round = 0;
    bool permitted = false;
};

struct Location
{
    double latitude = 0;
    double longitude = 0;
    bool has_altitude = false;
    double altitude_m = 0;
    float accuracy_m = 0;
    uint32_t timestamp = 0;
};

// Coordinates must already have passed the policy for their intended use.
inline int32_t coordinateToE7(double value)
{
    return static_cast<int32_t>(std::lround(value * 1e7));
}

inline bool designatedCoordinates(double latitude, double longitude, int32_t& lat_e7, int32_t& lon_e7)
{
    using namespace ::communication::position;
    if (evaluate(Basis::Designated, Purpose::ShareTarget, latitude, longitude, true) != Decision::Available)
        return false;
    lat_e7 = coordinateToE7(latitude);
    lon_e7 = coordinateToE7(longitude);
    return true;
}

// Keep the soft-double comparisons and rounding in one small leaf.
[[gnu::noinline]] inline long roundedTelemetry(double input, int scale, int low, int high)
{
    if (!std::isfinite(input)) return high + 1;
    const double value = input * scale;
    if (value <= low) return low;
    if (value >= high) return high;
    return std::lround(value);
}

// A chat location designates a place. It is never a fresh member report,
// even when the user picked the device's current position for the marker.
inline bool prepareChatLocation(const Location& location, uint8_t icon, const char* label,
                                proto::TeamChatLocation& out)
{
    if (icon && !proto::team_location_marker_icon_is_valid(icon)) return false;
    out = {};
    if (!designatedCoordinates(location.latitude, location.longitude, out.lat_e7, out.lon_e7))
        return false;
    if (location.has_altitude && std::isfinite(location.altitude_m))
        out.alt_m = static_cast<int16_t>(roundedTelemetry(location.altitude_m, 1, -32768, 32767));
    if (std::isfinite(location.accuracy_m) && location.accuracy_m > 0)
        out.acc_m = static_cast<uint16_t>(roundedTelemetry(location.accuracy_m, 1, 0, 65535));
    out.ts = location.timestamp;
    out.source = icon;
    if (label) out.label = label;
    else if (icon) out.label = proto::team_location_marker_icon_name(icon);
    return true;
}

template <typename Fix>
[[gnu::always_inline]] inline void fillTeamPositionTelemetry(const Fix& fix, proto::TeamPositionMessage& pos)
{
    if (fix.has_alt)
    {
        const long altitude = roundedTelemetry(fix.alt_m, 1, -32768, 32767);
        if (altitude <= 32767)
        {
            pos.alt_m = static_cast<int16_t>(altitude);
            pos.flags |= proto::kTeamPosHasAltitude;
        }
    }
    if (fix.has_speed)
    {
        const long speed = roundedTelemetry(fix.speed_mps, 10, 0, 65535);
        if (speed <= 65535)
        {
            pos.speed_dmps = static_cast<uint16_t>(speed);
            pos.flags |= proto::kTeamPosHasSpeed;
        }
    }
    if (fix.has_course)
    {
        const long course = roundedTelemetry(fix.course_deg, 100, 0, 35999);
        if (course <= 35999)
        {
            pos.course_cdeg = static_cast<uint16_t>(course);
            pos.flags |= proto::kTeamPosHasCourse;
        }
    }
    if (fix.satellites)
    {
        pos.sats_in_view = fix.satellites;
        pos.flags |= proto::kTeamPosHasSatellites;
    }
}

template <typename Fix>
[[gnu::noinline]] inline bool fillTeamCoordinates(const Fix& fix, proto::TeamPositionMessage& pos)
{
    if (!::communication::position::currentDevice(fix)) return false;
    pos.lat_e7 = coordinateToE7(fix.lat);
    pos.lon_e7 = coordinateToE7(fix.lng);
    return true;
}

template <typename Fix, typename Send, typename Record>
inline PositionSendResult sendTeamPosition(const Fix& fix, uint32_t timestamp, Send send, Record record)
{
    proto::TeamPositionMessage pos{};
    if (!fillTeamCoordinates(fix, pos)) return PositionSendResult::NoFix;
    pos.ts = ::communication::position::measurementEpoch(timestamp, fix.age);
    fillTeamPositionTelemetry(fix, pos);
    std::vector<uint8_t> payload;
    if (!proto::encodeTeamPositionMessage(pos, payload)) return PositionSendResult::EncodingFailed;
    if (!send(payload)) return PositionSendResult::Rejected;
    record(pos);
    return PositionSendResult::Sent;
}

template <typename Fix, typename Send, typename Record>
inline PositionSendResult shareMemberPosition(const TeamId& selected, const ReportAccess& access,
                                              const Fix& fix, uint32_t timestamp, Send send, Record record)
{
    if (!access.permitted || selected != access.team_id) return PositionSendResult::Unavailable;
    bool recorded = false;
    const auto result = sendTeamPosition(
        fix, timestamp,
        [&](const auto& payload)
        { return send(selected, access.security_round, payload); },
        [&](const auto& pos)
        { recorded = record(selected, pos); });
    return result == PositionSendResult::Sent && !recorded ? PositionSendResult::SentNotRecorded : result;
}
} // namespace team::position
