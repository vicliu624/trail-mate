#pragma once
#include <algorithm>
#include <cstdint>

namespace ui::aprs_runtime
{
struct MessagePage
{
    static constexpr std::uint32_t latest = UINT32_MAX;
    std::uint32_t first = 0, end = 0, total = 0, capacity = 1;
    std::uint32_t older() const { return first ? first : end; }
    std::uint32_t newer() const
    {
        return total - end <= capacity ? latest : end + capacity;
    }
};
inline MessagePage messagePage(std::uint32_t total, std::uint32_t requested_end, std::uint32_t capacity)
{
    const auto end = std::min(total, requested_end);
    capacity = std::max(1u, capacity);
    return {end > capacity ? end - capacity : 0, end, total, capacity};
}
} // namespace ui::aprs_runtime
