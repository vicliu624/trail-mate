#include "ui_aprs_runtime/duration.h"
#include <cassert>

using namespace ui::aprs_runtime;

int main()
{
    const auto localized = [](std::string_view pattern, const char* value)
    {
        if (pattern == "%s h") return std::string("hours=") + value;
        if (pattern == "%s min") return std::string("minutes=") + value;
        assert(pattern == "%s s");
        return std::string("seconds=") + value;
    };
    assert(formatDuration(0, localized) == "seconds=0");
    assert(formatDuration(1, localized) == "seconds=0.001");
    assert(formatDuration(30100, localized) == "seconds=30.1");
    assert(formatDuration(30010, localized) == "seconds=30.01");
    assert(formatDuration(30001, localized) == "seconds=30.001");
    assert(formatDuration(90000, localized) == "seconds=90");
    assert(formatDuration(1800000, localized) == "minutes=30");
    assert(formatDuration(3600000, localized) == "hours=1");
    assert(formatDuration(UINT32_MAX, localized) == "seconds=4294967.295");

    std::uint32_t ms = 0;
    for (std::uint32_t whole : {0u, 30000u, 60000u, 1800000u, 3600000u, 4294966000u})
    {
        for (unsigned part = 0; part < 1000; ++part)
        {
            const auto edit = durationEdit(whole + part);
            assert(parseDuration(edit.value, edit.unit, ms) && ms == whole + part);
        }
    }
    assert(parseDuration("4294967.295", DurationUnit::Seconds, ms) && ms == UINT32_MAX);
    assert(parseDuration("1.25", DurationUnit::Minutes, ms) && ms == 75000);
    assert(parseDuration("0.001", DurationUnit::Hours, ms) && ms == 3600);
    assert(parseDuration("30", DurationUnit::Seconds, ms, 30000, 3600000) && ms == 30000);
    assert(parseDuration("1", DurationUnit::Hours, ms, 30000, 3600000) && ms == 3600000);
    assert(!parseDuration("29.999", DurationUnit::Seconds, ms, 30000, 3600000));
    assert(!parseDuration("60.001", DurationUnit::Minutes, ms, 30000, 3600000));
    assert(!parseDuration("1194", DurationUnit::Hours, ms));
    assert(!parseDuration("1", static_cast<DurationUnit>(255), ms));
    for (auto malformed : {"", ".", ".5", "1.", "0.0001", "1..0", "1.2.3", "1,5", "-1", "+1", " 2", "2 ", "1e2", "1s", "4294967.296", "99999999999", "999999999999"})
        assert(!parseDuration(malformed, DurationUnit::Seconds, ms));
    assert(ms == 3600000);
}
