#pragma once
#include <cstdint>

namespace ui::skin
{
// Stable wire numbers. New entries are appended to the SDK registry.
enum class Route : uint8_t
{
    Invalid = 0,
#define TM_ROUTE(id, symbol, profiles, kind, slots, tag) symbol = id,
#include "ui/theme/layout_routes.inc"
#undef TM_ROUTE
    Count
};

// No object, action, string, path or callback pointers cross the layout ABI.
// The compiler lowers allowed rows, columns and grids to these four operands.
struct Layout
{
    uint8_t width = 0;
    uint8_t height = 0;
    uint8_t spacing = 0;
    uint8_t flags = 0;

    static constexpr Layout grid(uint8_t columns, uint8_t rows, uint8_t gap)
    {
        return {columns, rows, gap, 8};
    }
    static constexpr Layout flow(uint8_t gap, bool reverse, uint8_t columns = 1, bool swap_actions = false)
    {
        return {columns, 0, gap, static_cast<uint8_t>(1 | (reverse ? 2 : 0) | (swap_actions ? 4 : 0))};
    }
    constexpr bool native() const { return flags == 0; }
    constexpr bool rail() const { return flags == 16; }
    constexpr bool list() const { return flags == 24; }
    constexpr bool pages() const { return flags == 32; }
    constexpr uint8_t columns() const { return width; }
    constexpr uint8_t rows() const { return height; }
    constexpr uint8_t gap() const { return spacing; }
    constexpr bool reverse() const { return (flags & 2) != 0; }
    // Only a validated row, column or editor can own an interaction mode. The
    // dashboard uses the same wire byte for its visible row count.
    constexpr uint8_t interaction() const { return (flags & 1) && flags <= 7 ? height : 0; }
    // The editor and activation contracts reserve positions 2 and 3 for
    // their action pair. Only visual order changes, never action ownership.
    constexpr uint8_t rank(uint8_t slot) const
    {
        return (flags & 4) && (slot == 2 || slot == 3) ? (slot ^ 1) : slot;
    }
};
static_assert(sizeof(Layout) == 4);

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
Layout layout(Route route);
#else
inline constexpr Layout layout(Route)
{
    return {};
}
#endif
} // namespace ui::skin
