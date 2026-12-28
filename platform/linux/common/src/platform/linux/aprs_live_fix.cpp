#include "platform/linux/aprs_live_fix.h"
#include "platform/ui/gps_runtime.h"
namespace platform::ui::gps
{
GpsState get_aprs_live_data();
}
namespace platform::linux_runtime
{
::aprs::runtime::LocalFix read_aprs_live_fix()
{
    const auto data = ::platform::ui::gps::get_aprs_live_data();
    ::aprs::runtime::LocalFix fix;
    fix.position.valid = data.valid && !data.simulated;
    fix.position.latitude = data.lat;
    fix.position.longitude = data.lng;
    fix.position.source.domain = communication::IngressDomain::Local;
    fix.sample_age_ms = data.age;
    fix.has_altitude = data.has_alt;
    fix.altitude_meters = data.alt_m;
    fix.has_speed = data.has_speed;
    fix.speed_knots = data.speed_mps * 1.9438444924406;
    fix.has_course = data.has_course;
    fix.course_degrees = data.course_deg;
    return fix;
}
} // namespace platform::linux_runtime
