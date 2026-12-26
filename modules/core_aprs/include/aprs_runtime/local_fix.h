#pragma once
#include "radio_aprs/communication_types.h"
#include <cstdint>

namespace aprs::runtime
{
struct LocalFix
{
    communication::PositionView position;
    std::uint32_t sample_age_ms = UINT32_MAX;
    bool has_altitude = false, has_speed = false, has_course = false;
    double altitude_meters = 0, speed_knots = 0, course_degrees = 0;
};
} // namespace aprs::runtime
