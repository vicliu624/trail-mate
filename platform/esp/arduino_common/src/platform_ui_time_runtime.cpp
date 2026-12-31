#include "platform/ui/time_runtime.h"
#include "sys/epoch_observation.h"

#include "platform/esp/arduino_common/app_config_sd_tms_runtime.h"
#include "platform/ui/timezone_profile.h"
#include "ui/ui_common.h"
#if defined(ARDUINO_T_LORA_PAGER)
#include "platform/esp/boards/board_runtime.h"
#endif

#include <sys/time.h>

namespace platform::ui::time
{
namespace
{

constexpr ::time_t kMinValidEpochSeconds = 1577836800; // 2020-01-01 UTC

bool is_valid_epoch(::time_t value)
{
    return value >= kMinValidEpochSeconds;
}

} // namespace

int timezone_offset_min()
{
    return ui_get_timezone_offset_min();
}

void set_timezone_offset_min(int offset_min)
{
    ui_set_timezone_offset_min(offset_min);
}

int timezone_profile_id()
{
    return ui_get_timezone_profile_id();
}

void set_timezone_profile_id(int profile_id)
{
    ui_set_timezone_profile_id(profile_id);
}

TimezoneProfilePersistenceResult set_timezone_profile_id_and_persist(int profile_id)
{
    const int previous_profile_id = timezone_profile_id();
    const int previous_offset_min = timezone_offset_min();
    set_timezone_profile_id(profile_id);

    ::app::sd_tms::requestWorkingConfigSync();
    switch (::app::sd_tms::syncPendingWorkingConfig())
    {
    case ::app::sd_tms::WorkingConfigSyncResult::Synchronized:
        return TimezoneProfilePersistenceResult::Persisted;

    case ::app::sd_tms::WorkingConfigSyncResult::Deferred:
        return TimezoneProfilePersistenceResult::Deferred;

    case ::app::sd_tms::WorkingConfigSyncResult::Failed:
        if (::platform::ui::time::timezone_profile_id_is_fixed(previous_profile_id))
        {
            set_timezone_offset_min(previous_offset_min);
        }
        else
        {
            set_timezone_profile_id(previous_profile_id);
        }
        return TimezoneProfilePersistenceResult::Failed;
    }

    return TimezoneProfilePersistenceResult::Failed;
}

::time_t apply_timezone_offset(::time_t utc_seconds)
{
    return ui_apply_timezone_offset(utc_seconds);
}

::time_t apply_timezone_offset_for_utc(::time_t utc_seconds)
{
    return apply_timezone_offset(utc_seconds);
}

bool localtime_now(struct tm* out_tm)
{
    if (!out_tm)
    {
        return false;
    }
    const ::time_t now = ::time(nullptr);
    if (!is_valid_epoch(now))
    {
        return false;
    }
    const ::time_t local = apply_timezone_offset(now);
    const ::tm* tmp = ::gmtime(&local);
    if (!tmp)
    {
        return false;
    }
    *out_tm = *tmp;
    return true;
}

bool set_utc_time(::time_t utc_seconds)
{
#if defined(ARDUINO_T_LORA_PAGER)
    return platform::esp::boards::applySystemTimeAndSyncBoardRtc(utc_seconds, "manual", sys::EpochSource::Manual);
#else
    if (!is_valid_epoch(utc_seconds))
    {
        return false;
    }
    timeval tv{};
    tv.tv_sec = utc_seconds;
    tv.tv_usec = 0;
    if (settimeofday(&tv, nullptr) != 0) return false;
    if (static_cast<uint64_t>(utc_seconds) <= UINT32_MAX)
        (void)sys::observe_system_epoch(sys::EpochSource::Manual, static_cast<uint32_t>(utc_seconds));
    return true;
#endif
}

} // namespace platform::ui::time
