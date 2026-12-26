#include "ui/support/route_following_session.h"
#include <cassert>
#include <limits>

using Session = ui::support::RouteFollowingSession;
static unsigned leases = 0, acquired = 0, released = 0;
namespace platform::ui::gps
{
void acquire_power_lease(const char*)
{
    ++leases;
    ++acquired;
}
void release_power_lease(const char*)
{
    assert(leases);
    --leases;
    ++released;
}
} // namespace platform::ui::gps
int main()
{
    assert(Session::capabilities(Session::Format::Kml, true).match_preview);
    assert(!Session::capabilities(Session::Format::Kml, true).can_replan);
    assert(!Session::capabilities(Session::Format::Native, false).can_replan);
    assert(Session::capabilities(Session::Format::Native, true).can_replan);
    gps::GpsState fix;
    fix.valid = true;
    Session::Input input;
    input.loaded = input.ready = input.visible = input.storage = true;
    input.format = Session::Format::Kml;
    {
        Session session;
        session.update(input, fix);
        assert(session.view().can_match && !session.view().following && !leases); // KML preview remains useful.
        session.deviationBounds(11, 13, 10, 7);
        assert(session.view().deviation_active);
        session.deviationBounds(6, 8, 10, 7);
        assert(session.view().deviation_active); // Uncertain bounds cannot clear the warning.
        session.deviationBounds(6, 7, 10, 7);
        assert(!session.view().deviation_active);
        session.deviationBounds(10, 11, 10, 7);
        assert(!session.view().deviation_active);
        session.deviationBounds(11, 11, 10, 7);
        assert(session.view().deviation_active);
        input.active = true;
        session.update(input, fix);
        session.update(input, fix);
        assert(leases == 1 && acquired == 1 && session.view().following);
        fix.age = Session::kMaximumFixAgeMs;
        session.update(input, fix);
        assert(session.view().can_match);
        ++fix.age;
        session.update(input, fix);
        assert(!session.view().can_match && !session.view().deviation_active && leases == 1);
        fix.age = 0;
        fix.lat = std::numeric_limits<double>::quiet_NaN();
        session.update(input, fix);
        assert(!session.view().can_match);
        fix.lat = 91;
        session.update(input, fix);
        assert(!session.view().can_match);
        fix.lat = 0;
        input.blocked = true;
        session.update(input, fix);
        assert(!leases && !session.view().following && !session.view().can_match);
        input.blocked = false;
        session.update(input, fix);
        assert(leases == 1);
        input.storage = false;
        session.update(input, fix);
        assert(!leases && !session.view().can_match);
        input.storage = true;
        input.format = Session::Format::Native;
        input.active = false;
        session.update(input, fix);
        assert(!leases && !session.view().can_match); // Native preview renders without following.
        input.active = true;
        input.ready = false;
        session.update(input, fix);
        assert(session.view().following && !session.view().can_match && !leases);
        input.ready = true;
        session.update(input, fix);
        assert(leases == 1 && session.view().can_match);
        session.arrived();
        assert(!leases && !session.view().following);
        input.arrived = true;
        session.update(input, fix);
        assert(!leases && !session.view().can_match);
        input.arrived = false;
        session.update(input, fix);
        assert(leases == 1);
        input.visible = false;
        session.update(input, fix);
        assert(!leases);
        input.visible = true;
        session.update(input, fix);
        session.stop();
        session.stop();
        assert(!leases && !session.view().deviation_active);
        session.update(input, fix);
        assert(leases == 1); // Destruction releases the only outstanding lease.
    }
    assert(!leases && acquired == released);
}
