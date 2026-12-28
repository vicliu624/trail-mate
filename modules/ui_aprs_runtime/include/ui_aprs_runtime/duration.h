#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ui::aprs_runtime
{
// Order matches the duration editor's unit selector.
enum class DurationUnit : std::uint8_t
{
    Seconds,
    Minutes,
    Hours
};

struct DurationEdit
{
    std::string value;
    DurationUnit unit;
};

inline DurationEdit durationEdit(std::uint32_t ms)
{
    if (ms && ms % 3600000 == 0) return {std::to_string(ms / 3600000), DurationUnit::Hours};
    if (ms && ms % 60000 == 0) return {std::to_string(ms / 60000), DurationUnit::Minutes};
    auto text = std::to_string(ms / 1000);
    auto fraction = ms % 1000;
    if (fraction)
    {
        text += '.';
        for (unsigned place = 100; fraction; place /= 10)
        {
            text += static_cast<char>('0' + fraction / place);
            fraction %= place;
        }
    }
    return {text, DurationUnit::Seconds};
}

// Use fixed-point arithmetic so opening and saving an existing interval never
// rounds it. Leave the output unchanged on invalid input or a field limit.
inline bool parseDuration(std::string_view value, DurationUnit unit, std::uint32_t& ms,
                          std::uint32_t min_ms = 0, std::uint32_t max_ms = UINT32_MAX)
{
    // The largest persisted interval is 4294967.295 seconds.
    if (value.empty() || value.size() > 11 || value.front() == '.' || value.back() == '.') return false;
    std::uint64_t number = 0;
    unsigned scale = 1;
    bool decimal = false;
    for (char c : value)
    {
        if (c == '.' && !decimal)
        {
            decimal = true;
            continue;
        }
        if (c < '0' || c > '9') return false;
        number = number * 10 + (c - '0');
        if (decimal && (scale *= 10) > 1000) return false;
    }
    constexpr unsigned seconds[] = {1, 60, 3600};
    if (unit > DurationUnit::Hours) return false;
    const auto result = number * seconds[static_cast<unsigned>(unit)] * (1000 / scale);
    if (result < min_ms || result > max_ms) return false;
    ms = static_cast<std::uint32_t>(result);
    return true;
}

template <class Format>
std::string formatDuration(std::uint32_t ms, Format format)
{
    const auto edit = durationEdit(ms);
    if (edit.unit == DurationUnit::Hours) return format("%s h", edit.value.c_str());
    if (edit.unit == DurationUnit::Minutes) return format("%s min", edit.value.c_str());
    return format("%s s", edit.value.c_str());
}
} // namespace ui::aprs_runtime
