#include "gps/domain/location_fix.h"

#include <cassert>
#include <limits>

int main()
{
    gps::GpsState state;
    state.valid = true;
    state.lat = 25.0;
    state.lng = 102.0;
    state.age = 2300;
    state.has_alt = true;
    state.alt_m = 1900;
    const auto first = gps::locationFixFromGpsState(state, 10000, 1700000010, 1.2F);
    assert(first.valid && first.observed_at_ms == 7700 && first.epoch_seconds == 1700000008);
    assert(first.hdop == 1.2F && first.has_altitude && first.altitude_m == 1900);
    state.age += 4000;
    const auto later = gps::locationFixFromGpsState(state, 14000, 1700000014, 1.2F);
    assert(later.observed_at_ms == first.observed_at_ms && later.epoch_seconds == first.epoch_seconds);
    assert(!gps::isFreshLocationFix(later, 14000, 5000));
    assert(!gps::isFreshGpsState(state, 5000));
    assert(gps::gpsStateFromLocationFix(first, 14000).age == 6300);

    // Zero is a real observation tick; wrap must not invent freshness or reject it.
    state.age = 0;
    const auto zero = gps::locationFixFromGpsState(state, 0);
    assert(zero.valid && zero.observed_at_ms == 0);
    assert(gps::isFreshLocationFix(zero, 5000, 5000));
    assert(!gps::isFreshLocationFix(zero, 5001, 5000));
    state.age = 32;
    const auto wrapped = gps::locationFixFromGpsState(state, 16);
    assert(wrapped.observed_at_ms == UINT32_MAX - 15);
    assert(gps::locationFixAgeMs(wrapped, 16) == 32);
    assert(gps::gpsStateFromLocationFix(wrapped, 48).age == 64);

    state.age = UINT32_MAX;
    const auto unknown = gps::locationFixFromGpsState(state, 14000, 1700000014);
    assert(!unknown.valid && unknown.epoch_seconds == 0);
    assert(!gps::isFreshGpsState(state, UINT32_MAX));
    assert(!gps::isFreshLocationFix(unknown, 14000, UINT32_MAX));
    assert(gps::gpsStateFromLocationFix(unknown, 14000).age == UINT32_MAX);
    state.age = 0;
    state.lat = std::numeric_limits<double>::quiet_NaN();
    assert(!gps::locationFixFromGpsState(state, 1).valid);
    state.lat = 91;
    assert(!gps::locationFixFromGpsState(state, 1).valid);
    state.lat = 25;
    state.lng = -181;
    assert(!gps::isFreshGpsState(state, 5000));
}
