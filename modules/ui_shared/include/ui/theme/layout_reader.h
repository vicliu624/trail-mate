#pragma once

#include "ui/theme/presentation.h"

namespace ui::skin
{
namespace wire
{
constexpr bool has_choice_layout(Route route)
{
    return route == Route::SettingsDetail || route == Route::WifiScan;
}

constexpr bool has_interactions(Route route)
{
    return route == Route::SkyPlot || route == Route::Map || route == Route::ChatInbox ||
           route == Route::ChatConversation || route == Route::SettingsList || route == Route::SettingsFilters ||
           route == Route::Contacts ||
           route == Route::Contact || route == Route::Team || route == Route::TeamMembers || route == Route::Member ||
           route == Route::Network || route == Route::NetworkDetail || route == Route::ExtensionsList ||
           route == Route::ExtensionsDetail || route == Route::ChatCompose || route == Route::TeamCompose ||
           route == Route::Input || route == Route::Candidates || route == Route::RouteDetail || route == Route::Gps ||
           route == Route::Tracker || route == Route::Calculator || route == Route::Agenda ||
           route == Route::Node || route == Route::Music || route == Route::Geocaching ||
           route == Route::Probe || route == Route::ProbeDetail || route == Route::SettingsDetail ||
           route == Route::WifiScan || route == Route::Preview || route == Route::Restore ||
           route == Route::Secret || route == Route::SettingsEditor || route == Route::WifiConnect ||
           route == Route::Usb || route == Route::Walkie || route == Route::Sstv || route == Route::ThemeActivate;
}
} // namespace wire

// One compact directory. Never allocate page trees or retain input bytes.
// Lookups from focus handlers and the display loop cannot touch removable media.
struct LayoutDirectory
{
    // Dashboard has 6 * 5 * 7 grid combinations. Its kind occupies the
    // unused route-zero byte. Single-row rails need only 8 * 7 codes.
    // Each interactive flow stores two order
    // bits and two mode bits. Offset the whole code by one to reserve zero
    // for native layout even when the gap and both orders are zero.
    // The activation pair also supports two columns. Its independent width
    // fits in the alignment byte before visual, outside the route indices.
    static constexpr unsigned activation_width = unsigned(Route::Count);
    uint8_t words[activation_width + 1]{};
    // Only the active directory owns a destination. Browsing a candidate
    // validates the same data but cannot change the running presentation.
    Design* visual = nullptr;

    void put(Route route, Layout value)
    {
        if (route == Route::Invalid || route >= Route::Count) return;
        auto& word = words[unsigned(route)];
        if (route == Route::Dashboard)
        {
            words[0] = value.flags;
            if (value.rail()) word = uint8_t(value.width + 8 * value.spacing);
            else word = value.native() ? 0 : uint8_t(value.width + 6 * (value.height - 2 + 5 * value.spacing));
        }
        else if (value.native()) word = 0;
        else if (wire::has_choice_layout(route))
        {
            // One legacy flow plus four presentations times three inputs.
            // 13 combinations * 9 gaps * 2 directions fit in one byte.
            const unsigned combo = (value.width - 1) * 3 + value.interaction();
            word = uint8_t(1 + (value.flags >> 1) + 2 * (combo + 13 * value.spacing));
        }
        else if (wire::has_interactions(route))
        {
            if (route == Route::ThemeActivate) words[activation_width] = value.width;
            word = uint8_t(1 + (value.flags >> 1) + (value.interaction() << 2) + (value.spacing << 4));
        }
        else
            word = uint8_t(value.flags | ((value.width - 1) << 3) | (value.spacing << 4));
    }

    Layout get(Route route) const
    {
        if (route == Route::Invalid || route >= Route::Count) return {};
        const auto w = words[unsigned(route)];
        if (!w) return {};
        if (route == Route::Dashboard)
        {
            const unsigned code = w - 1;
            if (words[0] == 16) return {uint8_t(1 + code % 8), 1, uint8_t(code / 8), words[0]};
            return {uint8_t(1 + code % 6), uint8_t(2 + code / 6 % 5), uint8_t(code / 30), words[0]};
        }
        if (wire::has_choice_layout(route))
        {
            const unsigned code = w - 1;
            const unsigned combo = (code >> 1) % 13;
            return {uint8_t(combo ? 1 + (combo - 1) / 3 : 1), uint8_t(combo ? 1 + (combo - 1) % 3 : 0),
                    uint8_t(code / 26), uint8_t(1 | ((code & 1) << 1))};
        }
        if (wire::has_interactions(route))
        {
            const unsigned code = w - 1;
            const auto width = route == Route::ThemeActivate ? words[activation_width] : uint8_t(1);
            return {width, uint8_t((code >> 2) & 3), uint8_t(code >> 4), uint8_t(1 | ((code & 3) << 1))};
        }
        return {uint8_t(1 + ((w >> 3) & 1)), 0, uint8_t(w >> 4), uint8_t(w & 7)};
    }
};
static_assert(sizeof(LayoutDirectory) <= 96, "Resident layout directory budget");
static_assert(sizeof(void*) != 4 || sizeof(LayoutDirectory) == 92, "Keep the ESP directory within 92 bytes");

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
static_assert([]
              {
    for (unsigned i = 1; i < unsigned(Route::Count); ++i)
        if ((rules[i].kind == Kind::Grid) != (Route(i) == Route::Dashboard)) return false;
    return true; }(),
              "Only Dashboard uses grid encoding");

struct Entry
{
    uint8_t id, count, tag[2];
    Layout primary, alternate;
};
static_assert(sizeof(Entry) == 12);

inline bool legal(Layout value, Kind kind, unsigned profile, unsigned version = 2, Route route = Route::Invalid)
{
    if (value.native()) return !value.width && !value.height && !value.spacing;
    if (kind == Kind::Fixed || value.spacing > 8 || !value.width) return false;
    if (kind == Kind::Grid)
    {
        const bool paper = profile == 5 || profile == 6;
        const unsigned columns = paper || profile == 2 ? 3 : profile == 1 ? 4
                                                                          : 6;
        const unsigned rows = profile >= 7 || (paper && value.width == 1) ? 6 : 4;
        if (value.spacing > 6) return false;
        if (value.flags != 8)
        {
            if (version != 4 || !custom_profile(profile)) return false;
            if (value.rail())
                return value.height == 1 && value.width <= (profile == 3 || profile == 4 ? 8u : columns);
            if (!value.pages() && !(value.list() && value.width == 1)) return false;
        }
        return value.width <= columns && value.height >= 2 && value.height <= rows;
    }
    const bool actions = kind == Kind::Editor || kind == Kind::Actions;
    if (value.height && (version != 4 || !custom_profile(profile) || value.height > 3 ||
                         !has_interactions(route) || rules[unsigned(route)].kind != kind))
        return false;
    return (value.flags & 1) && value.flags <= (actions ? 7 : 3) &&
           value.width <= (value.height && has_choice_layout(route) ? 4 : kind == Kind::Actions ? 2
                                                                                                : 1);
}

inline bool legal_launcher(const Launcher& l)
{
    const bool panel = l.panel <= 2 || (l.panel <= 4 && !l.art && !l.meter);
    return panel && l.percent >= 24 && l.percent <= 48 && l.art <= 3 &&
           l.orientation <= 2 && l.padding <= 8 && l.decoration <= 3 && l.meter <= 1 &&
           l.dashboard <= 2 && (!l.icon || (l.icon >= 16 && l.icon <= 64));
}

inline bool legal_design(const Design& d)
{
    const auto surface = [](const Surface& s)
    {
        return s.fill < 14 && s.ink < 14 && s.stroke < 14 && s.fill != s.ink &&
               s.radius <= 24 && s.width <= 4 && s.sides <= 15;
    };
    const auto& c = d.chat;
    return d.hero <= 1 && surface(d.panel) && surface(d.card) && surface(d.focus) &&
           surface(d.pressed) && surface(d.bar) && surface(d.map) && surface(d.incoming) &&
           surface(d.outgoing) && surface(d.unverified) && surface(d.failed) && surface(d.header) &&
           c.padding_x <= 12 && c.padding_y <= 10 && c.gap <= 8 && c.shape <= 2 && c.meta <= 2 &&
           c.align <= 3 && c.sender <= 2 && c.avatar <= 1 && c.width >= 55 && c.width <= 94 &&
           legal_launcher(d.launcher);
}

inline bool compatible(const Launcher& launcher, uint8_t flags)
{
    // Top and bottom strips require a v4 rail. Keep the legacy side panels
    // on native or grid and book decoration off both rail and list.
    if (launcher.panel >= 3) return flags == 16 && launcher.decoration != 2;
    if (flags == 0 || flags == 8) return true;
    return !launcher.panel && (flags == 32 || launcher.decoration != 2);
}

template <class File, class Hash, class Digest>
bool read_design(File& file, Hash& hash, const Digest& pin, unsigned bytes, Design* destination, bool alternate,
                 uint8_t primary_flags, uint8_t alternate_flags)
{
    const auto take = [&](void* p, unsigned n)
    { return file.read(p, n) == n && hash.add(p, n); };
    uint8_t block[64];
    Design candidate;
    Launcher second;
    auto* raw = reinterpret_cast<uint8_t*>(&candidate);
    if (!take(block, 4) || std::memcmp(block, "TMD1", 4) ||
        !take(raw, 64) || !take(raw + 64, sizeof(candidate) - 64) ||
        !take(&second, sizeof(second)) || !legal_design(candidate) || !legal_launcher(second) ||
        !compatible(candidate.launcher, primary_flags) || !compatible(second, alternate_flags) ||
        bytes != kDesignBytes + candidate.hero * kHeroBytes) return false;
    if (candidate.hero)
    {
        constexpr uint16_t image[] = {0x1419, 0, 64, 64, 128, 0};
        if (!take(block, sizeof(image)) || std::memcmp(block, image, sizeof(image))) return false;
        for (unsigned left = kHeroBytes - sizeof(image); left; left -= sizeof(block))
            if (!take(block, sizeof(block))) return false;
    }
    if (!hash.finish(pin)) return false;
    if (alternate) candidate.launcher = second;
    if (destination) *destination = candidate;
    return true;
}

// The ID determines the complete, typed slot groups. Only their allowed
// permutations have opcodes. There is no "hidden", event or action opcode.
template <typename File, typename Hash, typename Digest>
bool decode(File& file, Hash& hash, const Digest& pin, unsigned size,
            unsigned profile, bool term, Record& header, LayoutDirectory* output, bool alternate)
{
    if (file.read(&header, sizeof(header)) != sizeof(header) || !valid(header, profile, term) ||
        size != (header.length[0] | (unsigned(header.length[1]) << 8)) || !hash.add(&header, sizeof(header)))
        return false;

    unsigned count = 0;
    bool needs_v4 = false;
    uint8_t primary_flags = 0, alternate_flags = 0;
    for (unsigned id = 1; id < unsigned(Route::Count); ++id)
    {
        const auto& rule = rules[id];
        if (!(rule.profiles & (1u << (profile - 1)))) continue;
        Entry entry;
        if (++count > header.count || file.read(&entry, sizeof(entry)) != sizeof(entry) ||
            entry.id != id || entry.count != rule.slots || (entry.tag[0] | (entry.tag[1] << 8)) != rule.tag ||
            !legal(entry.primary, rule.kind, profile, header.version, Route(id)) ||
            !legal(entry.alternate, rule.kind, profile, header.version, Route(id)) ||
            !hash.add(&entry, sizeof(entry)))
            return false;
        if (Route(id) == Route::Dashboard)
        {
            primary_flags = entry.primary.flags;
            alternate_flags = entry.alternate.flags;
            needs_v4 = primary_flags > 8 || alternate_flags > 8;
        }
        else if (entry.primary.interaction() || entry.alternate.interaction())
            needs_v4 = true;
        if (output) output->put(Route(id), alternate ? entry.alternate : entry.primary);
    }
    if (count != header.count || (header.version == 4) != needs_v4) return false;
    if (header.version >= 3 && header.console)
        return read_design(file, hash, pin, size - sizeof(header) - count * sizeof(Entry),
                           output ? output->visual : nullptr, alternate, primary_flags, alternate_flags);
    if (!hash.finish(pin)) return false;
    if (output && output->visual) *output->visual = {};
    return true;
}
} // namespace wire
} // namespace ui::skin
