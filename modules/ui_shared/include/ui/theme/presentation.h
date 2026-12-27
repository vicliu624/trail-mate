#pragma once

#include "ui/theme/design.h"
#include "ui/theme/layout.h"
#include <cstdint>
#include <cstring>

namespace ui::skin
{

struct Rgb
{
    uint8_t r, g, b;
};

struct Palette
{
    Rgb canvas, panel, selected, rule, ink, muted, accent, warning, error, link;
};

struct Record
{
    uint8_t magic[4];
    uint8_t version, profile, console, paper;
    Palette colors;
    uint8_t count, stride;
    uint8_t offset[2], length[2], contract[32];
    uint8_t crc[4];
};
static_assert(sizeof(Record) == 80, "TMTB v2 header");

#define TM_ROUTE(id, symbol, profiles, kind, slots, tag)
#define TM_LAYOUT_HASH(...) inline constexpr uint8_t kLayoutContract[] = {__VA_ARGS__};
#include "ui/theme/layout_routes.inc"
#undef TM_LAYOUT_HASH
#undef TM_ROUTE

// Only the six standard color renderers implement the TMD1 launcher.
inline constexpr bool custom_profile(unsigned profile)
{
    return profile == 1 || profile == 3 || profile == 4 || (profile >= 7 && profile <= 9);
}

inline bool valid(const Record& record, unsigned profile, bool external)
{
    const bool author = record.version == 3 || record.version == 4;
    const unsigned base = sizeof(Record) + record.count * 12u;
    const unsigned size = record.length[0] | (unsigned(record.length[1]) << 8);
    if (author)
    {
        if (!external || record.console > 1 || (record.version == 4 && !record.console)) return false;
        if (!record.console && size != base) return false;
        if (record.console && (!custom_profile(profile) ||
                               (size != base + kDesignBytes && size != base + kDesignBytes + kHeroBytes))) return false;
    }
    else if (record.version != 2 || record.console != external || size != base)
        return false;
    if (record.magic[0] != 'T' || record.magic[1] != 'M' || record.magic[2] != 'T' ||
        record.magic[3] != 'B' || profile < 1 || profile > 9 ||
        record.profile != profile ||
        record.paper != (profile == 5 || profile == 6) ||
        !record.count || record.count >= unsigned(Route::Count) || record.stride != 12 ||
        record.offset[0] != sizeof(Record) || record.offset[1] ||
        std::memcmp(record.contract, kLayoutContract, sizeof(record.contract)))
        return false;

    const auto* bytes = reinterpret_cast<const uint8_t*>(&record);
    uint32_t crc = ~0u;
    for (unsigned i = 0; i < sizeof(record) - 4; ++i)
    {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        if (record.crc[i] != static_cast<uint8_t>(~crc >> (8 * i)))
            return false;
    }
    return true;
}

} // namespace ui::skin
