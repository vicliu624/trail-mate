#include "boards/t_display_p4/rtc_runtime.h"
#include "boards/tab5/rtc_runtime.h"
#include "hostlink/c6/c6_protocol.h"
#include "platform/esp/idf_common/tab5_rtc_runtime.h"
#include "sys/epoch_observation.h"
#include "sys/gnss_epoch.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <string>
#include <sys/time.h>

// Only hardware/OS environment boundaries are ported. Linker wraps ensure that
// none of these production methods can set the host's real wall clock.
namespace port
{
constexpr uint32_t utc = 1794441600;
std::time_t system_epoch = utc - 60;
uint64_t monotonic_ms = 1000;
bool setter_ok = true, rtc_ok = true, rtc_read_ok = true, sntp_enabled = true;
unsigned setters = 0, rtc_writes = 0, timer_stops = 0, sntp_stops = 0, callbacks_removed = 0, task_deletes = 0;
std::time_t rtc_epoch = utc;
void reset()
{
    system_epoch = utc - 60;
    monotonic_ms += 1000;
    setter_ok = rtc_ok = rtc_read_ok = sntp_enabled = true;
    setters = rtc_writes = timer_stops = sntp_stops = callbacks_removed = task_deletes = 0;
    rtc_epoch = utc;
}
bool write_rtc_epoch(std::time_t epoch, const char*)
{
    ++rtc_writes;
    if (rtc_ok) rtc_epoch = epoch;
    return rtc_ok;
}
bool read_rtc_epoch(std::time_t* epoch)
{
    *epoch = rtc_epoch;
    return rtc_read_ok;
}
} // namespace port
extern "C" int __wrap_settimeofday(const timeval* value, const struct timezone*)
{
    ++port::setters;
    if (!port::setter_ok) return -1;
    assert(value->tv_usec == 0);
    port::system_epoch = value->tv_sec;
    return 0;
}
extern "C" int __wrap_clock_settime(clockid_t clock, const timespec* value)
{
    assert(clock == CLOCK_REALTIME && value->tv_nsec == 0);
    timeval tv{value->tv_sec, 0};
    return __wrap_settimeofday(&tv, nullptr);
}
extern "C" std::time_t __wrap_time(std::time_t* result)
{
    if (result) *result = port::system_epoch;
    return port::system_epoch;
}
// Linux libstdc++ steady_clock is an environment port so the real observation
// expiry can be exercised immediately, without altering its freshness logic.
extern "C" std::chrono::steady_clock::time_point __wrap__ZNSt6chrono3_V212steady_clock3nowEv()
{
    return std::chrono::steady_clock::time_point(std::chrono::milliseconds(port::monotonic_ms));
}
namespace sys
{
uint32_t epoch_seconds_now() { return static_cast<uint32_t>(port::system_epoch); }
} // namespace sys

#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
namespace boards::t_display_p4::rtc_runtime
{
using port::read_rtc_epoch;
using port::write_rtc_epoch;
#include "p4_platform_actual.inc"
} // namespace boards::t_display_p4::rtc_runtime
namespace boards::tab5::rtc_runtime
{
using port::read_rtc_epoch;
using port::write_rtc_epoch;
#define TRAIL_MATE_ESP_BOARD_TAB5 1
#include "tab5_platform_actual.inc"
#undef TRAIL_MATE_ESP_BOARD_TAB5
} // namespace boards::tab5::rtc_runtime
namespace platform::esp::boards
{
#include "board_platform_actual.inc"
}
namespace p4_dispatch
{
namespace detail
{
#include "p4_dispatch_platform_actual.inc"
}
#define TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4 1
#include "board_platform_actual.inc"
#undef TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4
} // namespace p4_dispatch
namespace tab5_dispatch
{
namespace detail
{
#include "tab5_dispatch_platform_actual.inc"
}
#define TRAIL_MATE_ESP_BOARD_TAB5 1
#include "board_platform_actual.inc"
#undef TRAIL_MATE_ESP_BOARD_TAB5
} // namespace tab5_dispatch
namespace arduino_manual
{
#include "arduino_manual_platform_actual.inc"
}
namespace idf_manual
{
#include "idf_manual_platform_actual.inc"
}
namespace linux_manual
{
#include "linux_manual_platform_actual.inc"
}
namespace regular_app
{
struct AppContext
{
    bool syncCurrentEpochSeconds(uint32_t);
};
#include "app_platform_actual.inc"
} // namespace regular_app
namespace tab5_app
{
struct AppContext
{
    bool syncCurrentEpochSeconds(uint32_t);
};
#define TRAIL_MATE_ESP_BOARD_TAB5 1
#include "app_platform_actual.inc"
#undef TRAIL_MATE_ESP_BOARD_TAB5
} // namespace tab5_app
namespace regular_host
{
#include "host_platform_actual.inc"
}
namespace tab5_host
{
#define TRAIL_MATE_ESP_BOARD_TAB5 1
#include "host_platform_actual.inc"
#undef TRAIL_MATE_ESP_BOARD_TAB5
} // namespace tab5_host

// TinyGPS supplies validity, calendar fields and independently measured ages.
// The production methods and shared calendar conversion perform all decisions.
struct GpsDate
{
    bool valid = true;
    uint32_t age_ms = 0;
    int y = 2026, m = 11, d = 12;
    bool isValid() const { return valid; }
    uint32_t age() const { return age_ms; }
    int year() const { return y; }
    int month() const { return m; }
    int day() const { return d; }
};
struct GpsTime
{
    bool valid = true;
    uint32_t age_ms = 0;
    int h = 0, m = 0, s = 0;
    bool isValid() const { return valid; }
    uint32_t age() const { return age_ms; }
    int hour() const { return h; }
    int minute() const { return m; }
    int second() const { return s; }
};
struct Gps
{
    GpsDate date;
    GpsTime time;
};
struct Rtc
{
    unsigned writes = 0;
    std::array<int, 6> last{};
    bool setDateTime(int y, int m, int d, int h, int min, int s)
    {
        ++writes;
        last = {y, m, d, h, min, s};
        return port::rtc_ok;
    }
};
struct BoardTimePort
{
    virtual ~BoardTimePort() = default;
    virtual bool syncTimeFromGPS(uint32_t) = 0;
};
struct GpsBoardPort : BoardTimePort
{
    Gps gps, gps_;
    Rtc rtc;
    bool rtc_ready_ = false, time_ready_ = false, rtc_available = true;
    bool isRTCReady() const { return rtc_available; }
};
namespace boards::tlora_pager
{
struct I2CGuard
{
};
// The physical PCF85063 transaction is exercised by tests/pager_clock.
static void resumePagerRtc(uint32_t) {}
struct TLoRaPagerBoard : GpsBoardPort
{
    bool syncTimeFromGPS(uint32_t);
};
#include "pager_platform_actual.inc"
} // namespace boards::tlora_pager
namespace boards::tdeck
{
struct TDeckBoard : GpsBoardPort
{
    bool syncTimeFromGPS(uint32_t);
};
#include "tdeck_platform_actual.inc"
} // namespace boards::tdeck
namespace boards::tdeck_pro
{
struct TDeckProBoard : GpsBoardPort
{
    bool syncTimeFromGPS(uint32_t);
};
#include "tdeck_pro_platform_actual.inc"
} // namespace boards::tdeck_pro
namespace boards::wio_tracker_l2
{
struct WioTrackerL2Board : GpsBoardPort
{
    bool syncTimeFromGPS(uint32_t);
};
#include "wio_platform_actual.inc"
} // namespace boards::wio_tracker_l2
namespace hal
{
struct HalGps
{
    BoardTimePort* board_ = nullptr;
    bool syncTime(uint32_t);
};
#include "hal_gps_platform_actual.inc"
} // namespace hal
namespace gps_schedule
{
struct Service
{
    bool gps_time_synced_ = false;
    hal::HalGps gps_adapter_;
};
#define GPS_TASK_LOG(...) ((void)0)
void actualSyncBranch(Service* service)
{
#include "gps_schedule_platform_actual.inc"
}
#undef GPS_TASK_LOG
} // namespace gps_schedule
namespace sntp
{
struct Runtime
{
    std::time_t network_time_sync_epoch = port::utc;
    bool network_time_sync_in_progress = true;
    void* network_time_sync_timeout_timer = reinterpret_cast<void*>(1);
    void* network_time_apply_task = reinterpret_cast<void*>(1);
} s_runtime;
bool esp_sntp_enabled() { return port::sntp_enabled; }
void esp_sntp_stop()
{
    ++port::sntp_stops;
    port::sntp_enabled = false;
}
void esp_sntp_set_time_sync_notification_cb(void*) { ++port::callbacks_removed; }
int esp_timer_stop(void*)
{
    ++port::timer_stops;
    return 0;
}
void vTaskDelete(void*) { ++port::task_deletes; }
#include "sntp_platform_actual.inc"
} // namespace sntp
namespace c6
{
#define ESP_PLATFORM 1
#include "c6_platform_actual.inc"
#undef ESP_PLATFORM
} // namespace c6
namespace rmc
{
constexpr size_t kMaxFields = 24;
struct Runtime
{
    bool time_sync_committed = false;
    uint32_t last_time_sync_attempt_ms = 0;
    std::time_t last_time_sync_epoch = 0;
} s_runtime;
#include "rmc_platform_actual.inc"
} // namespace rmc

unsigned cases = 0, failures = 0;
void check(const std::string& name, bool value)
{
    ++cases;
    failures += !value;
    std::printf("{\"name\":\"%s\",\"compatible\":%s}\n", name.c_str(), value ? "true" : "false");
}
bool observed(sys::EpochSource source, uint32_t before, uint32_t epoch = port::utc)
{
    sys::EpochObservation value;
    return sys::epoch_observation_revision() == before + 2 &&
           sys::has_fresh_epoch_observation(epoch, &value) && value.source == source && value.epoch_s == epoch;
}
template <typename Apply>
void exerciseSetter(const char* name, Apply apply, sys::EpochSource source, bool uses_rtc = false)
{
    port::reset();
    auto revision = sys::epoch_observation_revision();
    check(std::string(name) + "_success", apply(port::utc) && port::setters == 1 && port::system_epoch == port::utc && observed(source, revision));
    port::reset();
    port::setter_ok = false;
    revision = sys::epoch_observation_revision();
    check(std::string(name) + "_setter_failure_no_publication", !apply(port::utc) && port::setters == 1 &&
                                                                    sys::epoch_observation_revision() == revision && !port::rtc_writes);
    if (uses_rtc)
    {
        port::reset();
        port::rtc_ok = false;
        revision = sys::epoch_observation_revision();
        check(std::string(name) + "_rtc_failure_preserves_system_source", !apply(port::utc) && port::rtc_writes == 1 && observed(source, revision));
    }
}
template <typename Board>
void exerciseGps(const char* name, bool pager)
{
    Board board;
    Gps& gps = pager ? board.gps : board.gps_;
    auto attempt = [&](const char* suffix, bool expected, uint32_t epoch = port::utc)
    {
        port::reset();
        const auto revision = sys::epoch_observation_revision();
        const bool ok = board.syncTimeFromGPS(60000); // Poll interval must not substitute for sample age.
        check(std::string(name) + suffix, ok == expected && (expected ? port::setters == 1 && port::system_epoch == epoch &&
                                                                            observed(sys::EpochSource::Gnss, revision, epoch)
                                                                      : !port::setters && sys::epoch_observation_revision() == revision));
    };
    attempt("_fresh_updates_system_and_publishes", true);
    gps.date.valid = false;
    attempt("_invalid_date", false);
    gps.date.valid = true;
    gps.time.valid = false;
    attempt("_invalid_time", false);
    gps.time.valid = true;
    gps.date.age_ms = 5001;
    attempt("_stale_date", false);
    gps.date.age_ms = 0;
    gps.time.age_ms = 5001;
    attempt("_stale_time", false);
    gps.time.age_ms = 0;
    gps.date.m = 4;
    gps.date.d = 31;
    attempt("_invalid_calendar", false);
    gps.date = {};
    gps.time.h = 24;
    attempt("_invalid_clock", false);
    gps.time = {};
    gps.date.d = 11;
    gps.time.h = 23;
    gps.time.m = 59;
    gps.time.s = 59;
    gps.time.age_ms = 1000;
    attempt("_measured_age_crosses_midnight", true);
    if (pager) check("pager_rtc_uses_corrected_utc_calendar", board.rtc.last == std::array<int, 6>{2026, 11, 12, 0, 0, 0});
    gps.date.age_ms = 5000;
    gps.time.age_ms = 5000;
    attempt("_freshness_boundary_uses_measured_age", true, port::utc + 4);
    gps.date = {};
    gps.time = {};
    gps.date.y = 2024;
    gps.date.m = 2;
    gps.date.d = 29;
    gps.time.h = 23;
    gps.time.m = 59;
    gps.time.s = 59;
    gps.time.age_ms = 1000;
    attempt("_leap_day_crosses_midnight", true, 1709251200);
    gps.date = {};
    gps.time = {};
    port::reset();
    port::setter_ok = false;
    const auto revision = sys::epoch_observation_revision();
    const auto rtc_before = board.rtc.writes;
    check(std::string(name) + "_failed_setter_no_source_or_rtc", !board.syncTimeFromGPS(0) && port::setters == 1 &&
                                                                     sys::epoch_observation_revision() == revision && board.rtc.writes == rtc_before);
    if (pager)
    {
        port::reset();
        port::rtc_ok = false;
        const auto before = sys::epoch_observation_revision();
        check("pager_optional_rtc_failure_keeps_system_time", board.syncTimeFromGPS(0) && observed(sys::EpochSource::Gnss, before));
        port::reset();
        board.rtc_available = false;
        const auto unavailable_before = board.rtc.writes;
        check("pager_absent_rtc_still_sets_system_time", board.syncTimeFromGPS(0) && board.rtc.writes == unavailable_before && port::system_epoch == port::utc);
    }
}
int main()
{
    using sys::EpochSource;
    exerciseSetter(
        "generic_board_network", [](std::time_t epoch)
        { return platform::esp::boards::applySystemTimeAndSyncBoardRtc(epoch, "test", EpochSource::Network); },
        EpochSource::Network);
    exerciseSetter(
        "p4_network", [](std::time_t epoch)
        { return boards::t_display_p4::rtc_runtime::apply_system_time_and_sync_rtc(epoch, "test", EpochSource::Network); },
        EpochSource::Network, true);
    exerciseSetter(
        "tab5_network", [](std::time_t epoch)
        { return boards::tab5::rtc_runtime::apply_system_time_and_sync_rtc(epoch, "test", EpochSource::Network); },
        EpochSource::Network, true);
    exerciseSetter(
        "p4_board_dispatch", [](std::time_t epoch)
        { return p4_dispatch::applySystemTimeAndSyncBoardRtc(epoch, "test", EpochSource::Network); },
        EpochSource::Network, true);
    exerciseSetter(
        "tab5_board_dispatch", [](std::time_t epoch)
        { return tab5_dispatch::applySystemTimeAndSyncBoardRtc(epoch, "test", EpochSource::Network); },
        EpochSource::Network, true);
    exerciseSetter("arduino_manual", arduino_manual::set_utc_time, EpochSource::Manual);
    exerciseSetter("idf_manual", idf_manual::set_utc_time, EpochSource::Manual);
    exerciseSetter("linux_manual", linux_manual::set_utc_time, EpochSource::Manual);
    regular_app::AppContext app;
    tab5_app::AppContext tab_app;
    exerciseSetter(
        "app_host", [&](std::time_t epoch)
        { return app.syncCurrentEpochSeconds(static_cast<uint32_t>(epoch)); },
        EpochSource::Host);
    exerciseSetter(
        "tab5_app_host", [&](std::time_t epoch)
        { return tab_app.syncCurrentEpochSeconds(static_cast<uint32_t>(epoch)); },
        EpochSource::Host, true);
    exerciseSetter("hostlink", regular_host::set_time_epoch, EpochSource::Host);
    exerciseSetter("tab5_hostlink", tab5_host::set_time_epoch, EpochSource::Host, true);
    for (auto host : {regular_host::set_time_epoch, tab5_host::set_time_epoch})
    {
        port::reset();
        const auto before = sys::epoch_observation_revision();
        check("host_uint64_overflow_rejected", !host(uint64_t(UINT32_MAX) + 1) && !host(UINT64_MAX) && !port::setters && sys::epoch_observation_revision() == before);
    }
    port::reset();
    check("app_zero_rejected_before_syscall", !app.syncCurrentEpochSeconds(0) && !tab_app.syncCurrentEpochSeconds(0) && !port::setters);
    port::reset();
    const auto invalid_manual_before = sys::epoch_observation_revision();
    check("manual_invalid_epoch_rejected", !arduino_manual::set_utc_time(1) && !idf_manual::set_utc_time(1) &&
                                               !linux_manual::set_utc_time(-1) && !port::setters && sys::epoch_observation_revision() == invalid_manual_before);
    for (auto boot : {boards::t_display_p4::rtc_runtime::sync_system_time_from_hardware_rtc, boards::tab5::rtc_runtime::sync_system_time_from_hardware_rtc})
    {
        port::reset();
        const auto before = sys::epoch_observation_revision();
        check("boot_rtc_sets_wall_without_source", boot() && port::system_epoch == port::utc && sys::epoch_observation_revision() == before);
        port::reset();
        port::setter_ok = false;
        check("boot_rtc_set_failure", !boot() && sys::epoch_observation_revision() == before);
        port::reset();
        port::rtc_read_ok = false;
        check("boot_rtc_read_failure", !boot() && !port::setters);
        port::reset();
        port::rtc_epoch = 1;
        check("boot_rtc_invalid_epoch", !boot() && !port::setters);
    }
    port::reset();
    const auto none_before = sys::epoch_observation_revision();
    check("none_source_cannot_publish", platform::esp::boards::applySystemTimeAndSyncBoardRtc(port::utc, "boot", EpochSource::None) && sys::epoch_observation_revision() == none_before);
    exerciseGps<boards::tlora_pager::TLoRaPagerBoard>("pager", true);
    exerciseGps<boards::tdeck::TDeckBoard>("tdeck", false);
    exerciseGps<boards::tdeck_pro::TDeckProBoard>("tdeck_pro", false);
    exerciseGps<boards::wio_tracker_l2::WioTrackerL2Board>("wio", false);
    for (bool valid : {true, false})
    {
        port::reset();
        sntp::s_runtime = {};
        sntp::s_runtime.network_time_sync_epoch = valid ? port::utc : 1;
        const auto before = sys::epoch_observation_revision();
        sntp::network_time_apply_task(nullptr);
        check(valid ? "sntp_actual_task_network_source" : "sntp_actual_task_epoch_guard", valid ? observed(EpochSource::Network, before) : !port::setters && sys::epoch_observation_revision() == before);
        check("sntp_task_terminal_cleanup", !sntp::s_runtime.network_time_sync_in_progress && !sntp::s_runtime.network_time_apply_task &&
                                                port::timer_stops == 1 && port::sntp_stops == 1 && port::callbacks_removed == 1 && port::task_deletes == 1);
    }
    port::reset();
    port::setter_ok = false;
    sntp::s_runtime = {};
    const auto failed_sntp_before = sys::epoch_observation_revision();
    sntp::network_time_apply_task(nullptr);
    check("sntp_failed_setter_no_publication", port::setters == 1 && sys::epoch_observation_revision() == failed_sntp_before && port::task_deletes == 1);
    for (unsigned mode = 0; mode < 4; ++mode)
    {
        port::reset();
        tm_c6_wifi_time_sync_t event{};
        event.epoch_seconds = mode == 2 ? 1 : port::utc;
        event.error_code = mode == 1 ? 1 : TM_C6_OK;
        std::memset(event.source, 'x', sizeof(event.source)); // Deliberately unterminated carrier label.
        if (mode == 3) port::setter_ok = false;
        const auto before = sys::epoch_observation_revision();
        c6::apply_c6_wifi_time_sync(event);
        check("c6_event_mode_" + std::to_string(mode), mode == 0 ? observed(EpochSource::Network, before) : sys::epoch_observation_revision() == before && port::setters == unsigned(mode == 3));
    }
    for (unsigned mode = 0; mode < 5; ++mode)
    {
        port::reset();
        rmc::s_runtime = {};
        std::array<char, 16> time{}, date{};
        std::strcpy(time.data(), mode == 1 ? "250000" : "000000");
        std::strcpy(date.data(), mode == 2 ? "310426" : "121126");
        std::array<char*, rmc::kMaxFields> fields{};
        fields[1] = time.data();
        fields[9] = date.data();
        if (mode == 3) port::setter_ok = false;
        const auto before = sys::epoch_observation_revision();
        rmc::maybe_sync_time_from_rmc_locked(fields, mode == 4 ? 9 : 10, 10000);
        check("fresh_rmc_entry_mode_" + std::to_string(mode), mode == 0 ? observed(EpochSource::Gnss, before) && rmc::s_runtime.time_sync_committed : sys::epoch_observation_revision() == before && !rmc::s_runtime.time_sync_committed && port::setters == unsigned(mode == 3));
    }
    for (unsigned mode = 0; mode < 8; ++mode)
    {
        port::reset();
        port::system_epoch = port::utc;
        rmc::s_runtime = {true, 10000, port::utc};
        std::array<char, 16> time{}, date{};
        std::strcpy(time.data(), mode == 1 ? "250000" : "000000");
        std::strcpy(date.data(), mode == 2 ? "310426" : (mode == 4 ? "121125" : "121126"));
        std::array<char*, rmc::kMaxFields> fields{};
        fields[1] = mode == 5 ? nullptr : time.data();
        fields[9] = mode == 6 ? nullptr : date.data();
        if (mode == 7) port::system_epoch += 60;
        const auto before = sys::epoch_observation_revision();
        rmc::maybe_sync_time_from_rmc_locked(fields, mode == 3 ? 9 : 10, 10001);
        check("rmc_no_write_refresh_mode_" + std::to_string(mode), !port::setters &&
                                                                       (mode == 0 ? observed(EpochSource::Gnss, before) : sys::epoch_observation_revision() == before));
    }
    port::reset();
    port::system_epoch = port::utc + 1;
    rmc::s_runtime = {true, 10000, port::utc};
    char tolerant_time[] = "000000", tolerant_date[] = "121126";
    std::array<char*, rmc::kMaxFields> tolerant_fields{};
    tolerant_fields[1] = tolerant_time;
    tolerant_fields[9] = tolerant_date;
    const auto tolerated_before = sys::epoch_observation_revision();
    rmc::maybe_sync_time_from_rmc_locked(tolerant_fields, 10, 10001);
    check("rmc_matching_clock_tolerance_refreshes_without_setter", !port::setters && observed(EpochSource::Gnss, tolerated_before));
    port::reset();
    boards::tlora_pager::TLoRaPagerBoard scheduled_board;
    gps_schedule::Service service;
    service.gps_adapter_.board_ = &scheduled_board;
    service.gps_time_synced_ = true;
    (void)platform::esp::boards::applySystemTimeAndSyncBoardRtc(port::utc, "previous", EpochSource::Manual);
    port::setters = 0;
    auto schedule_before = sys::epoch_observation_revision();
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_fresh_observation_skips_repeat", !port::setters && sys::epoch_observation_revision() == schedule_before);
    const auto observed_at = sys::epoch_observation_millis();
    port::monotonic_ms += sys::EpochObservationClock::kFreshnessMs + 1;
    check("actual_monotonic_port_expires_observation", sys::epoch_observation_millis() == observed_at + sys::EpochObservationClock::kFreshnessMs + 1 &&
                                                           !sys::has_fresh_epoch_observation(port::utc));
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_old_true_flag_refreshes_expired_source", port::setters == 1 && observed(EpochSource::Gnss, schedule_before));
    port::monotonic_ms += sys::EpochObservationClock::kFreshnessMs + 1;
    port::setters = 0;
    port::setter_ok = false;
    schedule_before = sys::epoch_observation_revision();
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_failed_board_does_not_refresh", port::setters == 1 && sys::epoch_observation_revision() == schedule_before &&
                                                             !sys::has_fresh_epoch_observation(port::utc));
    port::setter_ok = true;
    port::setters = 0;
    scheduled_board.gps.time.age_ms = 5001;
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_stale_sample_does_not_refresh", !port::setters && sys::epoch_observation_revision() == schedule_before &&
                                                             !sys::has_fresh_epoch_observation(port::utc));
    scheduled_board.gps.time.age_ms = 0;
    service.gps_time_synced_ = false;
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_first_sync_uses_real_board", service.gps_time_synced_ && port::setters == 1 && observed(EpochSource::Gnss, schedule_before));
    port::setters = 0;
    service.gps_adapter_.board_ = nullptr;
    service.gps_time_synced_ = false;
    schedule_before = sys::epoch_observation_revision();
    gps_schedule::actualSyncBranch(&service);
    check("gps_scheduler_missing_board_cannot_set_flag_or_source", !service.gps_time_synced_ && !port::setters && sys::epoch_observation_revision() == schedule_before);
    std::printf("TOTAL %u FAILURES %u\n", cases, failures);
    return failures ? 1 : 0;
}
