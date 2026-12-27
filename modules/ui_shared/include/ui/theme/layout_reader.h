#pragma once

#include "ui/theme/presentation.h"

namespace ui::skin
{
// One compact directory. Never allocate page trees or retain input bytes.
// Lookups from focus handlers and the display loop cannot touch removable media.
struct LayoutDirectory
{
    uint16_t words[unsigned(Route::Count)]{};

    void put(Route route, Layout value)
    {
        words[unsigned(route)] = value.width | (value.height << 3) | (value.spacing << 6) | (value.flags << 10);
    }

    Layout get(Route route) const
    {
        if (route >= Route::Count) return {};
        const auto w = words[unsigned(route)];
        return {uint8_t(w & 7), uint8_t((w >> 3) & 7), uint8_t((w >> 6) & 15), uint8_t(w >> 10)};
    }
};
static_assert(sizeof(LayoutDirectory) <= 192, "Resident layout directory budget");

namespace wire
{
enum class Kind : uint8_t
{
    Fixed,
    Grid,
    Row,
    Column,
    Editor,
    Actions
};
struct Rule
{
    uint16_t profiles, tag;
    uint8_t slots;
    Kind kind;
};
inline constexpr Rule rules[] = {
    {0, 0, 0, Kind::Fixed},
#define TM_ROUTE(id, symbol, profiles, kind, slots, tag) {profiles, tag, slots, Kind::kind},
#include "ui/theme/layout_routes.inc"
#undef TM_ROUTE
};
static_assert(sizeof(rules) / sizeof(Rule) == unsigned(Route::Count));

struct Entry
{
    uint8_t id, count, tag[2];
    Layout primary, alternate;
};
static_assert(sizeof(Entry) == 12);

inline bool legal(Layout value, Kind kind, unsigned profile)
{
    if (value.native()) return !value.width && !value.height && !value.spacing;
    if (kind == Kind::Fixed || value.spacing > 8 || !value.width) return false;
    if (kind == Kind::Grid)
    {
        const bool paper = profile == 5 || profile == 6;
        const unsigned columns = paper || profile == 2 ? 3 : profile == 1 ? 4
                                                                          : 6;
        const unsigned rows = profile >= 7 || (paper && value.width == 1) ? 6 : 4;
        return value.flags == 8 && value.spacing <= 6 && value.width <= columns &&
               value.height >= 2 && value.height <= rows;
    }
    const bool actions = kind == Kind::Editor || kind == Kind::Actions;
    return (value.flags & 1) && value.flags <= (actions ? 7 : 3) && !value.height &&
           value.width <= (kind == Kind::Actions ? 2 : 1);
}

// The ID determines the complete, typed slot groups. Only their allowed
// permutations have opcodes. There is no "hidden", event or action opcode.
template <typename File, typename Hash, typename Digest>
bool decode(File& file, Hash& hash, const Digest& pin, unsigned size,
            unsigned profile, bool term, Record& header, LayoutDirectory* output, bool alternate)
{
    if (file.read(&header, sizeof(header)) != sizeof(header) || !valid(header, profile, term) ||
        size != sizeof(header) + header.count * sizeof(Entry) || !hash.add(&header, sizeof(header)))
        return false;

    unsigned count = 0;
    for (unsigned id = 1; id < unsigned(Route::Count); ++id)
    {
        const auto& rule = rules[id];
        if (!(rule.profiles & (1u << (profile - 1)))) continue;
        Entry entry;
        if (++count > header.count || file.read(&entry, sizeof(entry)) != sizeof(entry) ||
            entry.id != id || entry.count != rule.slots || (entry.tag[0] | (entry.tag[1] << 8)) != rule.tag ||
            !legal(entry.primary, rule.kind, profile) || !legal(entry.alternate, rule.kind, profile) ||
            !hash.add(&entry, sizeof(entry)))
            return false;
        if (output) output->put(Route(id), alternate ? entry.alternate : entry.primary);
    }
    return count == header.count && hash.finish(pin);
}
} // namespace wire
} // namespace ui::skin
