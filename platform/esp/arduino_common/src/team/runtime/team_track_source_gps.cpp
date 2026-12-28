#include "platform/esp/arduino_common/team/runtime/team_track_source_gps.h"

#include "platform/esp/arduino_common/gps/gps_service_api.h"
#include "sys/clock.h"
#include "team/usecase/track_measurement.h"

namespace team::infra
{

TeamTrackSourceGps::TeamTrackSourceGps()
    : location_source_(&gps::gps_location_source())
{
}

TeamTrackSourceGps::TeamTrackSourceGps(const gps::ILocationSource& location_source)
    : location_source_(&location_source)
{
}

bool TeamTrackSourceGps::readTrackPoint(proto::TeamTrackPoint* out_point)
{
    if (!out_point)
    {
        return false;
    }

    gps::LocationFix fix{};
    const bool received = location_source_ && location_source_->latestFix(fix);
    return position::trackPoint(fix.latitude, fix.longitude, received && fix.valid,
                                gps::locationFixAgeMs(fix, ::sys::millis_now()), out_point);
}

} // namespace team::infra
