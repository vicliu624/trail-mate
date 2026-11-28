#pragma once
#include <cstdint>

namespace sys
{
// Convert a recent GNSS UTC sample without depending on the local timezone.
// Use its measured age; a polling interval does not prove the sample's age.
inline bool gnss_epoch(int year, unsigned month, unsigned day, unsigned hour,
                       unsigned minute, unsigned second, uint32_t age_ms, uint32_t& epoch)
{
    if (age_ms > 5000 || year < 2020 || year > 2100 || month < 1 || month > 12 ||
        hour > 23 || minute > 59 || second > 59) return false;
    constexpr uint8_t days_per_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (!day || day > days_per_month[month - 1] + unsigned(month == 2 && leap)) return false;
    year -= month <= 2;
    const int era = year / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = static_cast<int64_t>(era) * 146097 + doe - 719468;
    const int64_t seconds = days * 86400 + hour * 3600 + minute * 60 + second + age_ms / 1000;
    if (seconds < 0 || seconds > UINT32_MAX) return false;
    epoch = static_cast<uint32_t>(seconds);
    return true;
}
} // namespace sys
