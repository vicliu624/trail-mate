#pragma once

#include "ui/theme/layout_reader.h"
#include <cassert>
#include <cstddef>
#include <vector>

namespace
{
using namespace ui::skin;

// Keep the SDK's legacy fixture bytes. Exercise new layouts and designs
// on an otherwise authentic route table to check the device rules.
struct Packet
{
    std::vector<uint8_t> bytes;
    unsigned pos = 0, hashed = 0;

    void append(const void* data, unsigned n)
    {
        const auto* start = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), start, start + n);
    }
    unsigned read(void* out, unsigned n)
    {
        if (n > bytes.size() - pos) return 0;
        std::memcpy(out, bytes.data() + pos, n);
        pos += n;
        return n;
    }
    bool add(const void* data, unsigned n)
    {
        if (n > bytes.size() - hashed || std::memcmp(data, bytes.data() + hashed, n)) return false;
        hashed += n;
        return true;
    }
    bool finish(unsigned size) const { return size == hashed && pos == size; }
};

void seal_header(Record& header, unsigned bytes)
{
    header.length[0] = uint8_t(bytes);
    header.length[1] = uint8_t(bytes >> 8);
    const auto* data = reinterpret_cast<const uint8_t*>(&header);
    uint32_t crc = ~0u;
    for (unsigned i = 0; i < offsetof(Record, crc); ++i)
    {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    for (unsigned i = 0; i < 4; ++i)
        header.crc[i] = uint8_t(~crc >> (8 * i));
}

void check_launcher_reader(Record header, wire::Entry* entries)
{
    const auto profile = header.profile;
    const bool supported = profile != 2 && profile != 5 && profile != 6;
    assert(header.version == 2 && header.console && entries[0].id == unsigned(Route::Dashboard));
    Design visual{};
    visual.panel = visual.card = visual.focus = visual.pressed = visual.bar = visual.map =
        visual.incoming = visual.outgoing = visual.unverified = visual.failed = visual.header = {0, 1, 0, 0, 0, 0};
    visual.chat.width = 80;
    visual.launcher.percent = 36;
    Launcher second = visual.launcher;
    second.percent = 42;
    const auto check = [&](unsigned version, Layout primary, Layout alternate, bool accept)
    {
        entries[0].primary = primary;
        entries[0].alternate = alternate;
        const unsigned routes = sizeof(wire::Entry) * header.count;
        const bool styled = version >= 3 && header.console;
        const unsigned size = sizeof(header) + routes + (styled ? kDesignBytes : 0);
        header.version = version;
        seal_header(header, size);
        Packet file;
        file.append(&header, sizeof(header));
        file.append(entries, routes);
        if (styled)
        {
            file.append("TMD1", 4);
            file.append(&visual, sizeof(visual));
            file.append(&second, sizeof(second));
        }
        const auto decode = [&](unsigned target, bool external, bool choose_second, LayoutDirectory* output)
        {
            file.pos = file.hashed = 0;
            Record scratch{};
            return wire::decode(file, file, size, size, target, external, scratch, output, choose_second);
        };
        assert(!decode(profile == 9 ? 1 : profile + 1, true, false, nullptr));
        assert(!decode(profile, false, false, nullptr));
        assert(decode(profile, true, false, nullptr) == accept);
        for (bool alt : {false, true})
        {
            LayoutDirectory layouts{};
            Design active{};
            layouts.visual = &active;
            assert(decode(profile, true, alt, &layouts) == accept);
            if (!accept) continue;
            for (unsigned i = 0; i < header.count; ++i)
            {
                const auto& entry = entries[i];
                const auto actual = layouts.get(Route(entry.id));
                const auto expected = alt ? entry.alternate : entry.primary;
                assert(!std::memcmp(&actual, &expected, sizeof(actual)));
                assert(actual.interaction() == (i ? expected.height : 0));
            }
            const auto launcher = styled ? (alt ? second : visual.launcher) : Launcher{};
            assert(!std::memcmp(&active.launcher, &launcher, sizeof(launcher)));
        }
    };
    constexpr Layout grid{2, 3, 4, 8}, rail{3, 1, 6, 16}, list{1, 4, 0, 24}, pages{2, 4, 2, 32};
    check(2, grid, grid, true);
    check(2, rail, grid, false);
    check(3, grid, grid, supported);
    check(3, grid, pages, false);
    check(4, grid, grid, false);
    check(4, rail, list, supported);
    check(4, grid, pages, supported);
    check(4, pages, {}, supported);
    check(5, rail, list, false);
    header.console = 0;
    check(3, {}, {}, true);
    check(4, rail, list, false);
    header.console = 1;
    unsigned interactions = 0;
    for (unsigned i = 1; i < header.count; ++i)
    {
        auto& entry = entries[i];
        const auto route = Route(entry.id);
        const auto original = entry;
        if (route == Route::Map || route == Route::ChatInbox || route == Route::ChatConversation ||
            route == Route::SettingsList || route == Route::SettingsFilters ||
            route == Route::SkyPlot || route == Route::Contacts ||
            route == Route::Contact || route == Route::Team || route == Route::TeamMembers || route == Route::Member ||
            route == Route::Network || route == Route::NetworkDetail || route == Route::ExtensionsList ||
            route == Route::ExtensionsDetail || route == Route::ChatCompose || route == Route::TeamCompose ||
            route == Route::Input || route == Route::Candidates || route == Route::RouteDetail || route == Route::Gps ||
            route == Route::Tracker || route == Route::Calculator || route == Route::Agenda ||
            route == Route::Node || route == Route::Music || route == Route::Geocaching ||
            route == Route::Probe || route == Route::ProbeDetail || route == Route::SettingsDetail ||
            route == Route::WifiScan || route == Route::Preview || route == Route::Restore ||
            route == Route::Secret || route == Route::SettingsEditor || route == Route::WifiConnect ||
            route == Route::Usb || route == Route::Walkie || route == Route::Sstv || route == Route::ThemeActivate)
        {
            ++interactions;
            const bool pair = route == Route::ThemeActivate;
            const bool editor = pair || route == Route::ChatCompose || route == Route::TeamCompose;
            const bool choices = route == Route::SettingsDetail || route == Route::WifiScan;
            const uint8_t columns = choices ? 4 : pair ? 2
                                                       : 1;
            for (uint8_t gap = 0; gap <= 8; ++gap)
            {
                for (uint8_t flags = 1; flags <= (editor ? 7 : 3); flags += 2)
                {
                    for (uint8_t mode = 0; mode <= 3; ++mode)
                    {
                        LayoutDirectory active{};
                        for (uint8_t width = choices && !mode ? 1 : columns; width; --width)
                        {
                            const Layout flow{width, mode, gap, flags};
                            active.put(route, flow);
                            active.put(Route::Dashboard, rail);
                            const auto actual = active.get(route);
                            assert(!std::memcmp(&actual, &flow, sizeof(flow)));
                        }
                        active.put(route, {});
                        assert(active.get(route).native());
                    }
                }
            }
            for (uint8_t mode : {1, 2, 3})
            {
                entry.primary = {columns, mode, 8, uint8_t(editor ? 7 : 3)};
                check(4, grid, grid, supported);
                entry.alternate = {1, uint8_t(4 - mode), 0, uint8_t(editor ? 5 : 1)};
                check(4, rail, list, supported);
                entry.primary = {};
                check(4, {}, {}, supported);
                check(2, grid, grid, false);
                check(3, grid, grid, false);
                header.console = 0;
                check(3, grid, grid, false);
                check(4, grid, grid, false);
                header.console = 1;
                entry = original;
            }
            if (choices)
            {
                entry.primary = {2, 0, 1, 1};
                check(4, grid, grid, false);
                entry = original;
            }
            for (const auto bad : {Layout{1, 4, 0, 1}, Layout{1, 255, 2, 3}, Layout{uint8_t(columns + 1), 1, 0, 1},
                                   Layout{1, 1, 0, uint8_t(editor ? 9 : 5)}, Layout{1, 1, 0, 0}, Layout{1, 2, 9, 3}})
            {
                entry.alternate = bad;
                check(4, rail, list, false);
            }
        }
        else
        {
            entry.primary = {1, 1, 0, 1};
            check(4, rail, list, false);
        }
        entry = original;
    }
    if (supported) assert(interactions == (profile == 7 ? 37U : 40U));
    if (!supported) return;

    const uint8_t columns = profile == 1 ? 4 : 6;
    const bool pager = profile == 3 || profile == 4;
    const uint8_t rail_columns = pager ? 8 : columns;
    const uint8_t rows = profile >= 7 ? 6 : 4;
    check(4, {rail_columns, 1, 6, 16}, {1, rows, 6, 24}, true);
    check(4, {7, 1, 0, 16}, {8, 1, 6, 16}, pager);
    check(3, grid, {8, 1, 0, 16}, false);
    check(4, {columns, rows, 6, 32}, grid, true);
    for (const Layout invalid : {Layout{1, 2, 0, 16}, Layout{0, 1, 0, 16}, Layout{1, 1, 7, 16},
                                 Layout{uint8_t(rail_columns + 1), 1, 0, 16}, Layout{2, 2, 0, 24}, Layout{1, 1, 0, 24},
                                 Layout{uint8_t(columns + 1), 2, 0, 8},
                                 Layout{1, uint8_t(rows + 1), 0, 24}, Layout{1, 1, 0, 32}, Layout{1, 2, 0, 40},
                                 Layout{uint8_t(columns + 1), 2, 0, 32}, Layout{1, uint8_t(rows + 1), 0, 32}})
    {
        check(4, invalid, list, false);
        check(4, rail, invalid, false);
    }
    for (const Layout extended : {rail, list, pages})
    {
        visual.launcher.panel = 1;
        check(4, grid, extended, true);
        check(4, extended, grid, false);
        visual.launcher.panel = 0;
        second.panel = 2;
        check(4, extended, grid, true);
        check(4, grid, extended, false);
        second.panel = 0;
        visual.launcher.decoration = 2;
        check(4, extended, grid, extended.pages());
        visual.launcher.decoration = 0;
        second.decoration = 2;
        check(4, grid, extended, extended.pages());
        second.decoration = 0;
    }
    for (uint8_t panel : {3, 4})
    {
        for (bool alt : {false, true})
        {
            auto& strip = alt ? second : visual.launcher;
            strip.panel = panel;
            check(4, alt ? list : rail, alt ? rail : list, true);
            check(3, grid, grid, false);
            for (const Layout invalid : {Layout{}, grid, list, pages})
                check(4, alt ? rail : invalid, alt ? invalid : rail, false);
            strip.art = 1;
            check(4, rail, rail, false);
            strip.art = 0;
            strip.meter = 1;
            check(4, rail, rail, false);
            strip.meter = 0;
            strip.decoration = 2;
            check(4, rail, rail, false);
            strip.decoration = 0;
            strip.panel = 5;
            check(4, rail, rail, false);
            strip.panel = 0;
        }
    }
    visual.launcher.panel = 3;
    second.panel = 4;
    check(4, {rail_columns, 1, 0, 16}, {rail_columns, 1, 6, 16}, true);
}
} // namespace
