#include "sys/epoch_observation.h"
#include "sys/gnss_epoch.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>
#include <string>
#include <sys/time.h>

#define ARDUINO_T_LORA_PAGER 1
#define ESP_PLATFORM 1
#define log_w(message) std::puts(message)

// Never read or set the host's wall clock.
static time_t now;
static bool allow_set = true;
extern "C" time_t __wrap_time(time_t* out)
{
    if (out) *out = now;
    return now;
}
extern "C" int __wrap_settimeofday(const timeval* tv, const struct timezone*)
{
    if (!allow_set) return -1;
    now = tv->tv_sec;
    return 0;
}
uint32_t sys::epoch_seconds_now() { return static_cast<uint32_t>(now); }

namespace boards::tlora_pager
{
static uint32_t ticks = 20000;
static uint32_t millis() { return ticks; }
static bool locked;
struct I2CGuard
{
    I2CGuard()
    {
        assert(!locked);
        locked = true;
    }
    ~I2CGuard() { locked = false; }
};
struct Bus
{
    std::array<uint8_t, 7> data{};
    uint8_t control = 0;
    size_t cursor = 0, count = 11;
    unsigned written = 0, changes = 0;
    int error = 0;
    void beginTransmission(uint8_t address)
    {
        assert(locked && address == 0x51);
        written = 0;
    }
    void write(uint8_t value)
    {
        assert(locked && written < 2);
        if (written++ == 0)
            assert(value == 0);
        else
        {
            control = value;
            ++changes;
        }
    }
    int endTransmission() const { return error; }
    size_t requestFrom(uint8_t address, size_t length, bool stop)
    {
        assert(locked && address == 0x51 && length == 11 && stop);
        cursor = 0;
        return count;
    }
    int read()
    {
        const auto reg = cursor++;
        if (reg == 0) return control;
        return reg < 4 ? 0 : data.at(reg - 4);
    }
} Wire;
struct TLoRaPagerBoard
{
    bool ready = true;
    bool isRTCReady() const { return ready; }
    struct Rtc
    {
        unsigned writes = 0;
        std::array<int, 6> last{};
        void setDateTime(int year, int month, int day, int hour, int minute, int second)
        {
            assert(locked);
            last = {year, month, day, hour, minute, second};
            ++writes;
        }
    } rtc;
} instance;
#include "rtc.inc"
} // namespace boards::tlora_pager
namespace platform::esp::boards
{
#include "board.inc"
}
namespace app
{
struct AppContext
{
    bool syncCurrentEpochSeconds(uint32_t);
};
#include "app.inc"
} // namespace app
namespace hostlink
{
#include "host.inc"
}
namespace platform::ui::time
{
constexpr time_t kMinValidEpochSeconds = sys::kMinimumPlausibleEpoch;
time_t apply_timezone_offset(time_t stamp) { return stamp + 8 * 3600; }
#include "clock.inc"
} // namespace platform::ui::time
namespace ui::startup_shell
{
#include "shell.inc"
}

namespace ui::menu_layout
{
void bringContentToFront() {}
} // namespace ui::menu_layout
namespace ui::status
{
void init() {}
} // namespace ui::status

struct lv_timer_t
{
    void (*callback)(lv_timer_t*);
    uint32_t period;
    int resets;
    void fire() { callback(this); }
};
static std::array<lv_timer_t, 2> timers{};
static size_t timer_count;
lv_timer_t* lv_timer_create(void (*callback)(lv_timer_t*), uint32_t period, void*)
{
    auto& timer = timers.at(timer_count++);
    timer = {callback, period, 0};
    return &timer;
}
void lv_timer_set_period(lv_timer_t* t, uint32_t ms) { t->period = ms; }
void lv_timer_reset(lv_timer_t* t) { ++t->resets; }
void lv_timer_set_repeat_count(lv_timer_t*, int n) { assert(n == -1); }
using lv_obj_t = std::string;
static unsigned redraws;
const char* lv_label_get_text(lv_obj_t* label) { return label->c_str(); }
void lv_label_set_text(lv_obj_t* label, const char* text)
{
    *label = text;
    ++redraws;
}
struct Hooks
{
    bool (*format_time)(char*, size_t) = ui::startup_shell::format_menu_time;
    uint32_t status_refresh_interval_ms = 60000;
};
struct Runtime
{
    Hooks hooks;
    lv_obj_t *screen_root, *main_screen, *menu_panel, *time_label;
    lv_timer_t *time_timer, *battery_timer;
} s_runtime;
enum class Scene
{
    Menu
};
static lv_obj_t label = "--:--";
void createTopBar() { s_runtime.time_label = &label; }
void initWatchFace() {}
void updateWatchFaceTime() {}
void refreshBatteryLabel() {}
void refreshBottomBar() {}
void setScene(Scene) {}
#include "menu.inc"

int main()
{
    using namespace boards::tlora_pager;
    constexpr std::array<uint8_t, 7> sample{0x57, 0x59, 0x23, 0x29, 0x04, 0x02, 0x24};
    constexpr time_t leap = 1709251197; // 2024-02-29 23:59:57 UTC
    Wire.data = sample;
    const auto restore = []
    { return restorePagerUtc(leap - 20, 0); };
    assert(restore() && now == leap && !locked);
    assert(!sys::has_fresh_epoch_observation(leap));
    for (const int delta : {0, -1, 1, 18, 22})
        assert(!restorePagerUtc(leap - delta, 0) && now == leap && !locked);
    assert(!restorePagerUtc(0, 0));
    Wire.data = {0x17, 0, 0, 1, 5, 3, 0x24};
    for (const int delta : {19, 20, 21})
        assert(restorePagerUtc(leap + 20 - delta, 0) && now == leap + 20);
    ticks = 5000;
    assert(restorePagerUtc(leap, ticks - 20000));
    ticks = 20000;
    Wire.data = sample;
    now = 42;
    Wire.error = 1;
    assert(!restore());
    Wire.error = 0;
    Wire.count = 10;
    assert(!restore());
    Wire.count = 11;
    for (const int control : {0x80, 0x20, 0x02})
    {
        Wire.control = control;
        assert(!restore() && now == 42 && !locked);
    }
    Wire.control = 0;
    for (const auto& [index, bad] : {std::pair{0, 0x80}, {1, 0x1a}, {2, 0x24}, {3, 0x30}, {5, 0}, {6, 0x23}, {6, 0x19}})
    {
        Wire.data = sample;
        Wire.data[index] = bad;
        assert(!restore() && now == 42 && !locked);
    }
    Wire.data = sample;
    Wire.control = 0x85;
    persistObservedUtc(instance);
    assert(!Wire.changes && !instance.rtc.writes);
    init(nullptr, nullptr, nullptr, Hooks{});
    auto& timer = *s_runtime.time_timer;
    assert(timer_count == 2 && timer.period == 1000 && timer.resets && label == "--:--");
    timer.fire();
    assert(!redraws && timer.period == 1000);
    assert(!hostlink::set_time_epoch(42) && !hostlink::set_time_epoch(UINT64_MAX));
    allow_set = false;
    assert(!platform::ui::time::set_utc_time(leap) && !instance.rtc.writes);
    assert(!Wire.changes);
    allow_set = true;
    const auto synchronized = [](sys::EpochSource source, unsigned writes)
    {
        sys::EpochObservation observation{};
        assert(sys::has_fresh_epoch_observation(leap, &observation) && observation.source == source);
        assert(!locked && instance.rtc.writes == writes);
        assert((instance.rtc.last == std::array<int, 6>{2024, 2, 29, 23, 59, 57}));
    };
    assert(platform::esp::boards::applySystemTimeAndSyncBoardRtc(leap, "wifi_sntp", sys::EpochSource::Network));
    synchronized(sys::EpochSource::Network, 1);
    assert(Wire.control == 0x05 && Wire.changes == 1);
    timer.fire();
    assert(label == "07:59" && timer.period == 3000);
    now += 3;
    timer.fire();
    assert(label == "08:00" && timer.period == 60000 && redraws == 2);
    assert(platform::ui::time::set_utc_time(leap));
    synchronized(sys::EpochSource::Manual, 2);
    assert(Wire.changes == 1);
    // The driver cannot report a failed time write. Do not start a stale calendar.
    Wire.control = 0x80;
    Wire.data[0] = 0x54;
    assert(hostlink::set_time_epoch(leap));
    synchronized(sys::EpochSource::Host, 3);
    assert(Wire.control == 0x80 && Wire.changes == 1);
    Wire.data = sample;
    assert(app::AppContext{}.syncCurrentEpochSeconds(leap));
    synchronized(sys::EpochSource::Host, 4);
    assert(!Wire.control && Wire.changes == 2);
    instance.ready = false;
    assert(platform::ui::time::set_utc_time(leap));
    synchronized(sys::EpochSource::Manual, 4);
    std::puts("Pager UTC, RTC validity, source persistence and first-minute refresh passed");
}
