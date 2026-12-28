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
    fix.age = UINT32_MAX;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix && !attempts);
    fix.age = 5001;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix && !attempts);
    fix.age = 5000;
    fix.simulated = true;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::NoFix && !attempts);
    fix.simulated = false;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::Rejected);
    assert(!wire.flags && !records && attempts == 1);
    accept = true;
    fix.has_alt = fix.has_speed = fix.has_course = true;
    fix.alt_m = -50000;
    fix.speed_mps = 10000;
    fix.course_deg = 360;
    fix.satellites = 12;
    assert(sendTeamPosition(fix, 42, send, record) == PositionSendResult::Sent);
    assert(wire.ts == 37 && wire.lat_e7 == -900000000 && wire.lon_e7 == 1800000000);
    assert(wire.alt_m == -32768 && wire.speed_dmps == 65535 && wire.course_cdeg == 35999);
    assert(wire.sats_in_view == 12 && records == 1 && attempts == 2);
    fix.alt_m = 123.5;
    fix.speed_mps = 3.25;
    fix.course_deg = std::numeric_limits<double>::infinity();
    assert(sendTeamPosition(fix, 43, send, record) == PositionSendResult::Sent);
    assert(wire.alt_m == 124 && wire.speed_dmps == 33 && !teamPositionHasCourse(wire));
    assert(records == 2 && attempts == 3);

    using team::position::shareMemberPosition;
    const team::TeamId selected{1, 0, 0, 0, 0, 0, 0, 2};
    team::position::ReportAccess grant{selected, 19, true};
    bool save_ok = true;
    const auto submit = [&]
    {
        return shareMemberPosition(
            selected, grant, fix, 44,
            [&](const team::TeamId& owner, uint32_t round, const auto& payload)
            {
                assert(owner == selected);
                return round == 19 && send(payload);
            },
            [&](const team::TeamId& owner, const auto& pos)
            {
                assert(owner == selected && pos.ts == 39);
                record(pos);
                return save_ok;
            });
    };
    grant.team_id[7] = 3;
    assert(submit() == PositionSendResult::Unavailable);
    grant.team_id = selected;
    grant.permitted = false;
    assert(submit() == PositionSendResult::Unavailable);
    grant.permitted = true;
    grant.security_round = 20;
    assert(submit() == PositionSendResult::Rejected);
    assert(records == 2 && attempts == 3);
    grant.security_round = 19;
    fix.lat = 30.12345678;
    fix.lng = -97.76543219;
    fix.alt_m = std::numeric_limits<double>::quiet_NaN();
    assert(submit() == PositionSendResult::Sent);
    assert(wire.lat_e7 == 301234568 && wire.lon_e7 == -977654322);
    assert(!teamPositionHasAltitude(wire) && records == 3 && attempts == 4);
    save_ok = false;
    assert(submit() == PositionSendResult::SentNotRecorded);
    assert(records == 4 && attempts == 5);
}
