#include "gps/domain/location_fix.h"

#include <cassert>

static bool locked = false;
static bool available = true;
static uint32_t now_ms = 10000;
constexpr int pdTRUE = 1;
constexpr int pdMS_TO_TICKS(int value) { return value; }
int xSemaphoreTake(void*, int)
{
    locked = available;
    return available;
}
void xSemaphoreGive(void*)
{
    assert(locked);
    locked = false;
}
uint32_t millis()
{
    assert(locked);
    return now_ms;
}
namespace sys
{
uint32_t epoch_seconds_now()
{
    assert(locked);
    return 1700000010;
}
} // namespace sys
namespace gps
{
class GpsService
{
  public:
    bool getLocationFix(LocationFix& out);
    void* gps_data_mutex_ = this;
    GpsState gps_state_{};
    uint32_t gps_last_update_time_ = 0;
    struct
    {
        float hdop = 1.25F;
    } gnss_status_;
};
// Compile the complete method body extracted from the real platform source.
#include "gps_observation_actual.inc"
} // namespace gps

int main()
{
    gps::GpsService owner;
    owner.gps_state_.valid = true;
    owner.gps_state_.lat = 25;
    owner.gps_state_.lng = 102;
    owner.gps_last_update_time_ = 7000;
    gps::LocationFix fix;
    assert(owner.getLocationFix(fix));
    assert(fix.observed_at_ms == 7000 && fix.hdop == 1.25F && !locked);
    now_ms = 15000;
    assert(owner.getLocationFix(fix));
    assert(fix.observed_at_ms == 7000 && !gps::isFreshLocationFix(fix, now_ms, 5000));
    available = false;
    assert(!owner.getLocationFix(fix) && !fix.valid);
    available = true;
    owner.gps_data_mutex_ = nullptr;
    assert(!owner.getLocationFix(fix) && !fix.valid);
    owner.gps_data_mutex_ = &owner;
    owner.gps_last_update_time_ = 0;
    now_ms = 0;
    assert(owner.getLocationFix(fix) && fix.observed_at_ms == 0 && !locked);
    owner.gps_state_.valid = false;
    assert(!owner.getLocationFix(fix) && !fix.valid && !locked);
}
