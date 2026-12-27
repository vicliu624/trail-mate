#define __wrap_open flash_open
#include "host_fixture.h"
#undef __wrap_open
#include <ctime>

// Avoid a minute rollover between the paired Settings captures. LVGL time
// still advances under native_tick, including during pointer interactions.
extern "C" std::time_t __wrap_time(std::time_t* result)
{
    constexpr std::time_t now = 1789110000;
    if (result) *result = now;
    return now;
}

void insert_card(bool present)
{
    platform::esp::arduino_common::storage::inserted = present;
}

void schedule_preview()
{
    ui::skin::ThemeIO media;
    assert(ui::skin::library::select(media, 0));
}

// Keep host files local to each run, even when a view reads an absolute path.
extern "C" int __wrap_open(const char* path, int flags, ...)
{
    if (!std::strncmp(path, "/fs/", 4)) return flash_open(path, flags);
    if (!std::strncmp(path, "/maps/", 6)) return __real_open((std::string("data") + path).c_str(), flags);
    if (!std::strncmp(path, "/sd/", 4)) return __real_open(path + 1, flags, 0666);
    return __real_open(path, flags, 0666);
}
extern "C" FILE* __real_fopen(const char*, const char*);
extern "C" FILE* __wrap_fopen(const char* path, const char* mode)
{
    if (!std::strncmp(path, "/maps/", 6)) return __real_fopen((std::string("data") + path).c_str(), mode);
    if (!std::strncmp(path, "/sd/", 4)) return __real_fopen(path + 1, mode);
    if (!std::strncmp(path, "/fs/", 4)) return __real_fopen((std::string("ffat") + (path + 3)).c_str(), mode);
    return __real_fopen(path, mode);
}
