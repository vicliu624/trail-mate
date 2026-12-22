#pragma once

#include "sys/epoch_policy.h"
#include "sys/gnss_epoch.h"

#include <cstdint>
#include <ctime>
#include <limits>
#include <string_view>

namespace platform::ui::a7682e::clock
{
namespace detail
{

inline bool zone(std::string_view field, bool local, int& minutes)
{
    if (field.empty()) return false;
    const bool negative = field.front() == '-';
    const bool has_sign = negative || field.front() == '+';
    if (local && (!has_sign || field.size() != 3)) return false;
    if (has_sign) field.remove_prefix(1);
    if (field.empty() || field.size() > 2) return false;
    int quarters = 0;
    for (char ch : field)
    {
        if (ch < '0' || ch > '9') return false;
        quarters = quarters * 10 + (ch - '0');
    }
    if (negative) quarters = -quarters;
    // Limit clock setting to civil offsets from UTC-12 through UTC+14.
    if (quarters < -48 || quarters > 56) return false;
    minutes = quarters * 15;
    return true;
}

inline bool timestamp(std::string_view text, uint32_t& epoch)
{
    if (text.size() != 17 || text[2] != '/' || text[5] != '/' ||
        text[8] != ',' || text[11] != ':' || text[14] != ':') return false;
    unsigned fields[6]{};
    for (unsigned i = 0; i < 6; ++i)
    {
        const char tens = text[3 * i];
        const char units = text[3 * i + 1];
        if (tens < '0' || tens > '9' || units < '0' || units > '9') return false;
        fields[i] = (tens - '0') * 10 + (units - '0');
    }
    return sys::gnss_epoch(2000 + fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], 0, epoch);
}

template <typename Seconds>
constexpr bool fitsClock(uint32_t epoch)
{
    if constexpr (std::numeric_limits<Seconds>::digits >= 32) return true;
    else return epoch <= static_cast<uint32_t>((std::numeric_limits<Seconds>::max)());
}

} // namespace detail

// SIMCom A76XX AT manual, CCLK and CTZR. The caller supplies one complete
// line without CR/LF. The reported zone is metadata, never a UI preference.
inline bool parse(const char* line, uint32_t& utc, int& offset_minutes)
{
    utc = 0;
    offset_minutes = 0;
    if (!line) return false;
    std::string_view text(line);
    const bool local = text.substr(0, 6) == "+CCLK:";
    if (!local && text.substr(0, 6) != "+CTZV:") return false;
    text.remove_prefix(6);
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);

    int minutes = 0;
    if (local)
    {
        // A modem clock without an explicit signed zone cannot be converted.
        if (text.size() != 22 || text.front() != '"' || text.back() != '"') return false;
        if (!detail::zone(text.substr(18, 3), true, minutes)) return false;
        text = text.substr(1, 17);
    }
    else
    {
        const auto comma = text.find(',');
        if (comma == text.npos || !detail::zone(text.substr(0, comma), false, minutes)) return false;
        text.remove_prefix(comma + 1);
        // CTZV carries UTC. DST already contributes to the reported offset.
        if (text.size() == 19 && text[17] == ',' && text[18] >= '0' && text[18] <= '2')
            text.remove_suffix(2);
    }

    uint32_t epoch = 0;
    if (!detail::timestamp(text, epoch)) return false;
    const int64_t candidate = static_cast<int64_t>(epoch) - (local ? minutes * 60 : 0);
    if (candidate < sys::kMinimumPlausibleEpoch || candidate > UINT32_MAX) return false;
    utc = static_cast<uint32_t>(candidate);
    offset_minutes = minutes;
    return true;
}

inline bool plausible(uint32_t candidate, uint32_t current, bool fresh, bool network_report)
{
    if (fresh || candidate < sys::kMinimumPlausibleEpoch || !detail::fitsClock<std::time_t>(candidate)) return false;
    // A plain CCLK query may reflect a retained modem RTC. Use it only to
    // bootstrap an unset clock. A later NITZ report can correct that estimate.
    if (current < sys::kMinimumPlausibleEpoch) return true;
    constexpr uint32_t kMaximumRollbackSeconds = 24U * 60U * 60U;
    return network_report && (candidate >= current || current - candidate <= kMaximumRollbackSeconds);
}

} // namespace platform::ui::a7682e::clock
