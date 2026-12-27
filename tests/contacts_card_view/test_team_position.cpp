#include "ui/presentation_sources/team_position_command.h"
#include <cassert>
#include <limits>

int main()
{
    using namespace ui::presentation_sources;
    using namespace team::proto;
    int attempts = 0, records = 0;
    bool accept = false;
    TeamPositionMessage wire{};
    auto send = [&](const std::vector<uint8_t>& payload)
    {
        ++attempts;
        assert(decodeTeamPositionMessage(payload.data(), payload.size(), &wire));
        return accept;
    };
    auto record = [&](const TeamPositionMessage& sample)
    {
        ++records;
        assert(accept && sample.lat_e7 == wire.lat_e7 && sample.lon_e7 == wire.lon_e7);
        assert(sample.alt_m == wire.alt_m && sample.speed_dmps == wire.speed_dmps && sample.ts == wire.ts);
    };
    gps::GpsState fix{};
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix);
    fix.valid = true;
    fix.lat = std::numeric_limits<double>::quiet_NaN();
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix);
    fix.lat = -90;
    fix.lng = 181;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix && !attempts);
    fix.lng = 180;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::Rejected);
    assert(!wire.flags && !records && attempts == 1);
    accept = true;
    fix.has_alt = fix.has_speed = fix.has_course = true;
    fix.alt_m = -50000;
    fix.speed_mps = 10000;
    fix.course_deg = 360;
    fix.satellites = 12;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::Sent);
    assert(wire.ts == 42 && wire.lat_e7 == -900000000 && wire.lon_e7 == 1800000000);
    assert(wire.alt_m == -32768 && wire.speed_dmps == 65535 && wire.course_cdeg == 35999);
    assert(wire.sats_in_view == 12 && records == 1 && attempts == 2);
    fix.alt_m = 123.5;
    fix.speed_mps = 3.25;
    fix.course_deg = std::numeric_limits<double>::infinity();
    assert(sendTeamPosition(fix, 43, send, record) == PositionSendResult::Sent);
    assert(wire.alt_m == 124 && wire.speed_dmps == 33 && !teamPositionHasCourse(wire));
    assert(records == 2 && attempts == 3);
}
