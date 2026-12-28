#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/map_layer.h"
#include "ui_aprs_runtime/map_marker_slots.h"
#include "ui_aprs_runtime/pages.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <vector>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif

namespace allocation_probe
{
struct alignas(std::max_align_t) Header
{
    std::size_t bytes;
};
std::size_t live_bytes = 0;
} // namespace allocation_probe
void* operator new(std::size_t bytes)
{
    using namespace allocation_probe;
    if (bytes > std::numeric_limits<std::size_t>::max() - sizeof(Header)) throw std::bad_alloc();
    auto* block = static_cast<Header*>(std::malloc(sizeof(Header) + bytes));
    if (!block) throw std::bad_alloc();
    block->bytes = bytes;
    live_bytes += bytes;
    return block + 1;
}
void operator delete(void* ptr) noexcept
{
    if (!ptr) return;
    auto* block = static_cast<allocation_probe::Header*>(ptr) - 1;
    allocation_probe::live_bytes -= block->bytes;
    std::free(block);
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete[](void* ptr) noexcept { ::operator delete(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { ::operator delete(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { ::operator delete(ptr); }

namespace
{
using Error = radio_link::Error;
class Model final : public aprs::IAprsService
{
  public:
    std::vector<communication::PositionView> rows;
    std::vector<communication::ContactView> people;
    mutable std::size_t max_contact_capacity = 0;
    mutable std::size_t max_station_capacity = 0;
    mutable unsigned contact_calls = 0;
    mutable unsigned station_calls = 0;
    bool change_revision = false;
    bool fail_contacts = false;
    aprs::Settings config = []
    {
        aprs::Settings value;
        value.enabled = value.presentation.aprs_map_layer = true;
        value.presentation.station_category_mask = 127;
        return value;
    }();
    void snapshot(aprs::Snapshot&) const override {}
    Error messages(const communication::ConversationKey&, aprs::PageRequest, aprs::MessageView*, std::size_t, aprs::PageResult& r) const override
    {
        r = {};
        return Error::None;
    }
    Error conversations(aprs::PageRequest, aprs::ConversationView*, std::size_t, aprs::PageResult& r) const override
    {
        r = {};
        return Error::None;
    }
    Error contacts(aprs::PageRequest page, communication::ContactView* out, std::size_t capacity, aprs::PageResult& r) const override
    {
        ++contact_calls;
        max_contact_capacity = std::max(max_contact_capacity, capacity);
        r = {};
        if (fail_contacts) return Error::BackendUnavailable;
        r.revision = 1;
        r.total = static_cast<std::uint32_t>(people.size());
        const auto offset = std::min<std::size_t>(page.offset, people.size());
        r.written = std::min({capacity, std::size_t(page.limit), people.size() - offset});
        r.has_more = offset + r.written < people.size();
        std::copy_n(people.begin() + offset, r.written, out);
        return Error::None;
    }
    Error stations(aprs::PageRequest page, communication::PositionView* out, std::size_t capacity, aprs::PageResult& r) const override
    {
        ++station_calls;
        max_station_capacity = std::max(max_station_capacity, capacity);
        r = {};
        r.revision = change_revision && page.offset ? 2 : 1;
        const auto offset = std::min<std::size_t>(page.offset, rows.size());
        r.written = std::min({capacity, std::size_t(page.limit), rows.size() - offset});
        r.total = static_cast<std::uint32_t>(rows.size());
        r.has_more = offset + r.written < rows.size();
        std::copy_n(rows.begin() + offset, r.written, out);
        return Error::None;
    }
    Error settings(aprs::Settings& out, std::uint64_t& revision) const override
    {
        out = config;
        revision = 1;
        return Error::None;
    }
    radio_link::SubmitResult requestMessage(const aprs::MessageRequest&) override { return {}; }
    radio_link::SubmitResult requestContactUpdate(radio_link::RequestId, const communication::ContactView&) override { return {}; }
    radio_link::SubmitResult requestMarkRead(radio_link::RequestId, const communication::ConversationKey&, aprs::LocalMessageId) override { return {}; }
    radio_link::SubmitResult cancelMessage(radio_link::RequestId, aprs::LocalMessageId) override { return {}; }
    radio_link::SubmitResult requestBeacon(radio_link::RequestId) override { return {}; }
    Error validateSettings(const aprs::Settings&, aprs::SettingsIssue&) const override { return Error::None; }
    radio_link::SubmitResult requestSettingsReplace(radio_link::RequestId, std::uint64_t, const aprs::Settings&) override { return {}; }
    bool pollEvent(aprs::Event&) override { return false; }
} model;
communication::PositionView opened;
unsigned open_count = 0;

communication::PositionView station(char suffix, double x)
{
    communication::PositionView result;
    communication::AprsStationId id;
    id.callsign.bytes = {'B', 'I', '8', 'T', 'C', suffix};
    id.callsign.size = 6;
    result.station = {communication::Protocol::Aprs, id};
    result.latitude = x / 4; // Map synthetic pixels to valid geographic coordinates.
    result.longitude = 60;
    result.valid = true;
    result.symbol_table = '/';
    result.symbol_code = '[';
    return result;
}
void refresh()
{
    lv_obj_update_layout(lv_screen_active());
    lv_tick_inc(250);
    lv_timer_handler();
    lv_obj_update_layout(lv_screen_active());
}
lv_obj_t* buttonAt(lv_obj_t* root, int center)
{
    for (std::uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
    {
        auto* child = lv_obj_get_child(root, i);
        if (lv_obj_check_type(child, &lv_button_class) && lv_obj_is_visible(child) && lv_obj_get_x(child) == center - 15) return child;
        if (auto* found = buttonAt(child, center)) return found;
    }
    return nullptr;
}
void expectClick(lv_obj_t* button, const communication::PositionView& expected)
{
    const auto before = open_count;
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    assert(open_count == before + 1);
    assert(ui::aprs_runtime::detail::sameMapEntity(opened, expected));
    assert(opened.latitude == expected.latitude);
}
void filterTests()
{
    model.rows.clear();
    for (unsigned category = 0; category < 7; ++category)
    {
        auto row = station(static_cast<char>('A' + category), 30 + category * 40);
        row.category = static_cast<std::uint8_t>(category);
        const std::string destination = category % 2 ? "TEST-1" : "APRS";
        row.destination.size = static_cast<std::uint16_t>(destination.size());
        std::copy(destination.begin(), destination.end(), row.destination.bytes.begin());
        model.rows.push_back(row);
    }
    ui::aprs_runtime::MapLayer layer(lv_screen_active(), nullptr,
                                     [](void*, double x, double y, lv_point_t& out)
                                     { out = {static_cast<int32_t>(4 * x), static_cast<int32_t>(y)}; return true; });
    auto expect = [&](unsigned mask)
    {
        refresh();
        for (unsigned i = 0; i < 7; ++i)
            assert(bool(buttonAt(lv_screen_active(), 30 + i * 40)) == bool(mask & (1u << i)));
        assert(model.rows.size() == 7); // Display filtering must not delete observations.
    };
    expect(127);
    for (unsigned category = 0; category < 7; ++category)
    {
        model.config.presentation.station_category_mask = static_cast<std::uint8_t>(1u << category);
        expect(1u << category);
    }
    model.config.presentation.station_category_mask = 0;
    expect(0);
    model.config.presentation.station_category_mask = 127;
    auto destination = [&](const std::string& text)
    {
        auto& field = model.config.presentation.destination_filter;
        field = {};
        field.size = static_cast<std::uint16_t>(text.size());
        std::copy(text.begin(), text.end(), field.bytes.begin());
    };
    destination("test-1");
    expect(0x2a); // Case-insensitive, full destination including SSID.
    destination("TEST");
    expect(0);
    destination("");
    communication::ContactView ignored;
    ignored.address = model.rows[2].station;
    ignored.ignored = true;
    std::get<communication::AprsStationId>(ignored.address.value).ssid = 1;
    model.people = {ignored};
    expect(127); // Same callsign with another SSID is a different station.
    std::get<communication::AprsStationId>(model.people[0].address.value).ssid = 0;
    expect(127 & ~4u);
    model.people[0].ignored = false;
    expect(127);
    destination("APRS");
    model.config.presentation.station_category_mask = 0x0f;
    model.people[0].ignored = true;
    expect(1); // Category, destination and ignore gates intersect.
    destination("");
    model.people.clear();
    model.config.presentation.station_category_mask = 127;
    model.config.presentation.aprs_map_layer = false;
    expect(0);
    model.config.presentation.aprs_map_layer = true;
    expect(127);
    model.config.enabled = false;
    expect(0);
    model.config.enabled = true;
    expect(127);
    model.rows[0].valid = false;
    model.rows[1].latitude = std::numeric_limits<double>::quiet_NaN();
    model.rows[2].longitude = std::numeric_limits<double>::infinity();
    model.rows[3].latitude = -1;
    model.rows[4].latitude = 320;
    expect(0x60); // Invalid and off-screen positions cannot become visible markers.
    std::cout << "Native LVGL map category/destination/ignore/toggle/bounds passed\n";
}

void pagingTests()
{
    model.rows.assign(256, station('A', -1));
    model.people.assign(256, {});
    // A late ignored contact must still filter an entity on a later position page.
    const auto ignored = station('B', 100);
    const auto visible = station('C', 200);
    model.rows[254] = ignored;
    model.rows[255] = visible;
    model.people.back().address = ignored.station;
    model.people.back().ignored = true;
    model.max_contact_capacity = model.max_station_capacity = 0;
    ui::aprs_runtime::MapLayer layer(lv_screen_active(), nullptr,
                                     [](void*, double x, double y, lv_point_t& out)
                                     { out = {static_cast<int32_t>(4 * x), static_cast<int32_t>(y)}; return true; });
    refresh();
    assert(!buttonAt(lv_screen_active(), 100));
    auto* selected = buttonAt(lv_screen_active(), 200);
    assert(selected);
    expectClick(selected, visible);
    assert(model.max_contact_capacity <= 16 && model.max_station_capacity <= 16);
    model.change_revision = true;
    refresh();
    assert(!buttonAt(lv_screen_active(), 200)); // Mixed snapshots cannot publish.
    model.change_revision = false;
    refresh();
    assert(buttonAt(lv_screen_active(), 200) == selected);
    model.fail_contacts = true;
    refresh();
    assert(!buttonAt(lv_screen_active(), 200)); // Never bypass ignore on read error.
    model.fail_contacts = false;
    refresh();
    assert(buttonAt(lv_screen_active(), 200) == selected);
    model.config.presentation.aprs_map_layer = false;
    refresh();
    const auto contacts_before = model.contact_calls, stations_before = model.station_calls;
    refresh();
    assert(model.contact_calls == contacts_before && model.station_calls == stations_before);
    model.config.presentation.aprs_map_layer = true;
    refresh();
    selected = buttonAt(lv_screen_active(), 200);
    assert(selected); // Disabled storage was retired; this is a fresh entity binding.
    expectClick(selected, visible);
    model.rows.clear();
    model.people.clear();
    std::cout << "Native LVGL map bounded paging/revision/failure/disable recovery passed\n";
}

void parentLifetimeTests()
{
    model.rows = {station('D', 120)};
    auto* parent = lv_obj_create(lv_screen_active());
    lv_obj_set_size(parent, 320, 170);
    auto layer = std::make_unique<ui::aprs_runtime::MapLayer>(parent, nullptr,
                                                              [](void*, double x, double y, lv_point_t& out)
                                                              { out = {static_cast<int32_t>(4 * x), static_cast<int32_t>(y)}; return true; });
    refresh();
    assert(buttonAt(parent, 120));
    lv_obj_delete(parent);
    refresh(); // The layer timer must tolerate a deleted parent.
    layer.reset();
    model.rows.clear();
    std::cout << "Native LVGL map parent-first destruction passed\n";
}

void allocationLifetimeTests()
{
    model.rows = {station('E', 120)};
    model.config.enabled = true;
    model.config.presentation.aprs_map_layer = false;
    const auto before = allocation_probe::live_bytes;
    std::size_t disabled = 0, active = 0;
    {
        ui::aprs_runtime::MapLayer layer(lv_screen_active(), nullptr,
                                         [](void*, double x, double y, lv_point_t& out)
                                         { out = {static_cast<int32_t>(4 * x), static_cast<int32_t>(y)}; return true; });
        refresh();
        disabled = allocation_probe::live_bytes;
        for (unsigned cycle = 0; cycle < 25; ++cycle)
        {
            model.config.presentation.aprs_map_layer = true;
            refresh();
            assert(buttonAt(lv_screen_active(), 120));
            if (!cycle) active = allocation_probe::live_bytes;
            assert(active > disabled && allocation_probe::live_bytes == active);
            refresh();
            assert(allocation_probe::live_bytes == active);
            model.config.presentation.aprs_map_layer = false;
            refresh();
            assert(!buttonAt(lv_screen_active(), 120));
            assert(allocation_probe::live_bytes == disabled);
        }
        model.config.presentation.aprs_map_layer = true;
        refresh();
    }
    assert(allocation_probe::live_bytes == before);
    std::cout << "Native map C++ allocation payload: disabled=" << disabled - before
              << " active=" << active - before << " active_release=" << active - disabled
              << "; 25 toggle cycles and destruction released storage\n";
    model.rows.clear();
}
} // namespace

namespace platform::ui::aprs
{
::aprs::IAprsService* service() { return &model; }
} // namespace platform::ui::aprs
namespace ui::aprs_runtime
{
bool openPositionInfo(lv_obj_t*, const communication::PositionView& position)
{
    opened = position;
    ++open_count;
    return true;
}
} // namespace ui::aprs_runtime

int main()
{
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    lv_init();
    auto* display = lv_display_create(320, 170);
    static std::array<std::uint8_t, 320 * 170 * 4> pixels{};
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size(), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, std::uint8_t*)
                            { lv_display_flush_ready(d); });
    auto* group = lv_group_create();
    lv_group_set_default(group);
    auto a = station('A', 60), b = station('B', 130), c = station('C', 220);
    model.rows = {a, b, c};
    {
        ui::aprs_runtime::MapLayer layer(lv_screen_active(), nullptr,
                                         [](void*, double x, double y, lv_point_t& out)
                                         { out = {static_cast<int32_t>(4 * x), static_cast<int32_t>(y)}; return true; });
        refresh();
        auto* selected = buttonAt(lv_screen_active(), 220);
        assert(selected);
        lv_group_focus_obj(selected);
        expectClick(selected, c);
        model.rows = {c, a, b};
        refresh();
        assert(buttonAt(lv_screen_active(), 220) == selected);
        assert(lv_group_get_focused(group) == selected);
        expectClick(selected, c);
        // Remove the first entity and move C without replacing its button.
        c.latitude = 230.0 / 4;
        model.rows = {b, c};
        refresh();
        assert(buttonAt(lv_screen_active(), 230) == selected);
        assert(lv_group_get_focused(group) == selected);
        expectClick(selected, c);
        auto d = station('D', 80);
        model.rows = {d, c, b};
        refresh();
        assert(buttonAt(lv_screen_active(), 230) == selected);
        assert(lv_group_get_focused(group) == selected);
        expectClick(selected, c);
        // A pressed button must not be rebound before its click is delivered.
        lv_obj_add_state(selected, LV_STATE_PRESSED);
        model.rows = {d};
        refresh();
        assert(lv_obj_is_visible(selected));
        expectClick(selected, c);
        lv_obj_remove_state(selected, LV_STATE_PRESSED);
        refresh();
        assert(!lv_obj_is_visible(selected));
    }
    filterTests();
    pagingTests();
    parentLifetimeTests();
    allocationLifetimeTests();
    lv_group_set_default(nullptr);
    lv_group_delete(group);
    lv_display_delete(display);
    lv_deinit();
    std::cout << "Native LVGL map identity/focus/click/retirement passed\n";
}
