#include "../../modules/ui_shared/src/ui/screens/music/music_state.h"
#include "lvgl.h"
#include "ui/screens/gps/gps_page_runtime.h"
#include "ui/screens/node_info/node_info_page_components.h"
#include "ui/screens/settings/settings_page_components.h"
#include "ui/screens/settings/settings_state.h"
#include "ui/theme/data_color.h"
#include "ui/theme/layout.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" void native_init(int);
extern "C" void native_tick(int);
extern "C" void native_pointer(int, int, int);
extern "C" void native_open_page(int);
void check_apply_confirmation(bool reverse, int gap);
void preview_exit_page();
void check_route_controls(bool reverse, int gap);
namespace ui::skin
{
Layout test_layout;
Layout layout(Route route)
{
    switch (route)
    {
    case Route::RouteDetail:
    case Route::Gps:
    case Route::SkyPlot:
    case Route::Probe:
    case Route::ProbeDetail:
    case Route::Apply:
    case Route::Shutdown:
    case Route::Usb:
    case Route::Walkie:
    case Route::Sstv:
    case Route::Calculator:
    case Route::Node:
    case Route::Music:
    case Route::Geocaching:
    case Route::Companion:
        return test_layout;
    default:
        return {};
    }
}
} // namespace ui::skin

namespace
{
const uint16_t* frame = nullptr;

lv_obj_t* child(lv_obj_t* obj, int index)
{
    auto* result = lv_obj_get_child(obj, index);
    assert(result);
    return result;
}
lv_obj_t* find_text(lv_obj_t* obj, const char* text)
{
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_has_class(obj, &lv_label_class) && !std::strcmp(lv_label_get_text(obj), text)) return obj;
    for (unsigned i = 0; i < lv_obj_get_child_count(obj); ++i)
        if (auto* label = find_text(child(obj, i), text)) return label;
    return nullptr;
}
lv_obj_t* owner(lv_obj_t* obj, const char* text)
{
    auto* label = find_text(obj, text);
    if (!label) std::fprintf(stderr, "Missing label %s\n", text);
    assert(label);
    return lv_obj_get_parent(label);
}
lv_area_t bounds(lv_obj_t* obj)
{
    assert(lv_obj_is_visible(obj));
    lv_area_t rect;
    lv_obj_get_coords(obj, &rect);
    return rect;
}
void touch(lv_obj_t* obj)
{
    auto r = bounds(obj);
    int x = (r.x1 + r.x2) / 2, y = (r.y1 + r.y2) / 2;
    native_pointer(x, y, 1);
    native_tick(55);
    native_pointer(x, y, 0);
    native_tick(55);
    lv_obj_update_layout(lv_screen_active());
}
void adjacent(lv_obj_t* first, lv_obj_t* second, int gap)
{
    assert(bounds(first).y2 + 1 + gap == bounds(second).y1);
}
void expect_color(lv_obj_t* obj, ui::skin::Rgb color)
{
    const auto r = bounds(obj);
    const int width = lv_display_get_horizontal_resolution(lv_display_get_default());
    const int x = (r.x1 + r.x2) / 2;
    const int y = (r.y1 + r.y2) / 2;
    assert(frame && frame[y * width + x] == lv_color_to_u16(lv_color_make(color.r, color.g, color.b)));
}

void check_chart(lv_obj_t* sky, lv_obj_t* plot, const ui::skin::Palette& palette)
{
    auto swatch = [&](const char* title, ui::skin::Rgb color)
    {
        auto* caption = find_text(plot, title);
        assert(caption);
        expect_color(child(plot, lv_obj_get_index(caption) - 1), color);
    };
    swatch("GPS", palette.warning);
    swatch("GLONASS", palette.link);
    swatch("Galileo", palette.accent);
    swatch("BeiDou", palette.error);
    swatch("SNR Good", palette.accent);
    swatch("SNR Weak", palette.warning);
    swatch("Not Used", palette.error);
    swatch("In View", palette.muted);
    auto* title = child(child(child(sky, 0), 0), 1);
    const char* text = lv_label_get_text(title);
    auto span = [text](const char* name, ui::skin::Rgb rgb)
    {
        char expected[24];
        std::snprintf(expected, sizeof(expected), "#%02X%02X%02X %s:", rgb.r, rgb.g, rgb.b, name);
        assert(std::strstr(text, expected));
    };
    span("USE", palette.ink);
    span("HDOP", palette.warning);
    span("FIX", palette.accent);
}
lv_obj_t* show(int id)
{
    std::printf("Opening page %d\n", id);
    native_open_page(id);
    native_tick(33);
    lv_obj_update_layout(lv_screen_active());
    return child(lv_screen_active(), 0);
}
void check_companion(bool reverse, int gap)
{
    show(11);
    auto& state = settings::ui::g_state;
    for (size_t i = 0; i < state.filter_count; ++i)
    {
        if (!settings::ui::components::activate_filter_button(state.filter_buttons[i])) continue;
        lv_obj_update_layout(lv_screen_active());
        for (size_t j = 1; j < state.item_count; ++j)
        {
            const auto& action = state.item_widgets[j];
            if (!action.def->pref_key || std::strcmp(action.def->pref_key, "c6_enter_download")) continue;
            const auto& status = state.item_widgets[j - 1];
            assert(!std::strcmp(status.def->pref_key, "c6_companion_status"));
            auto* first = reverse ? action.btn : status.btn;
            auto* second = reverse ? status.btn : action.btn;
            assert(lv_obj_get_y(first) < lv_obj_get_y(second));
            assert(lv_obj_get_style_margin_bottom(first, LV_PART_MAIN) == gap);
            return;
        }
    }
    assert(false && "C6 settings missing");
}
void check_node(bool reverse, int gap)
{
    node_info::ui::create(lv_screen_active());
    chat::contacts::PeerDirectoryItem node{};
    node.node_id = 123;
    node.position.valid = true;
    node.position.latitude_i = 312304000;
    node.position.longitude_i = 1214737000;
    node_info::ui::set_node_info(node);
    lv_obj_update_layout(lv_screen_active());
    const auto& widgets = node_info::ui::widgets();
    auto id = bounds(widgets.id_label);
    auto lon = bounds(widgets.lon_label);
    auto lat = bounds(widgets.lat_label);
    assert(reverse ? lat.y2 < id.y1 : id.y2 < lon.y1);
    if (!ui::skin::test_layout.native())
    {
        auto viewport = bounds(widgets.map_stage);
        assert(lon.y2 < lat.y1);
        assert((reverse ? lon.y1 : id.y1) == viewport.y1 + gap);
        assert((reverse ? id.y2 : lat.y2) == viewport.y2 - gap);
    }
    node_info::ui::destroy();
}
} // namespace
int main(int argc, char** argv)
{
    assert(argc == 3);
    setvbuf(stdout, nullptr, _IONBF, 0);
    const bool deck = !std::strcmp(argv[1], "deck");
    const bool native = !std::strcmp(argv[2], "native");
    const bool reverse = !std::strncmp(argv[2], "reverse", 7);
    const int gap = std::strchr(argv[2], '8') ? 8 : 0;
    if (!native) ui::skin::test_layout = ui::skin::Layout::flow(gap, reverse);
    native_init(deck);
    const auto* palette = ui::skin::data_palette();
    assert((palette != nullptr) == !native);
    lv_display_set_flush_cb(lv_display_get_default(), [](lv_display_t* display, const lv_area_t*, uint8_t* data)
                            {
        frame = reinterpret_cast<uint16_t*>(data);
        lv_display_flush_ready(display); });

    auto* calculator = show(0);
    auto* editor = child(calculator, 1);
    if (reverse) adjacent(child(calculator, -2), editor, gap);
    else adjacent(editor, child(calculator, 2), native ? 4 : gap);
    touch(owner(calculator, "7"));
    assert(std::strstr(lv_label_get_text(child(editor, 1)), "7"));

    auto* sky = show(1);
    auto* plot = child(sky, 1);
    auto* satellites = child(sky, 2);
    if (palette) check_chart(sky, plot, *palette);
    if (deck)
    {
        auto* button = child(sky, 3);
        assert((bounds(button).x1 < 160) == reverse);
        assert(!lv_obj_is_visible(satellites));
        touch(button);
        assert(lv_obj_is_visible(satellites));
        touch(button);
        assert(!lv_obj_is_visible(satellites));
    }
    else
    {
        auto left = bounds(reverse ? satellites : plot);
        auto right = bounds(reverse ? plot : satellites);
        assert(left.x2 + 1 + (native ? 8 : gap) == right.x1);
    }
    for (int page : {2, 3, 4})
    {
        auto* root = show(page);
        auto* first = child(root, reverse ? 1 : 0);
        auto* second = child(root, reverse ? 0 : 1);
        adjacent(first, second, native && page == 2 ? (deck ? 8 : 10) : gap);
        if (!native)
        {
            assert(bounds(first).y1 == 0 && bounds(second).y2 == bounds(root).y2);
            assert(bounds(second).x2 == bounds(root).x2);
            if (page == 3)
            {
                // Exercise a nonzero meter without enabling the radio.
                auto* meters = child(child(child(root, 1), 0), -1);
                for (int channel : {0, 1})
                    lv_obj_set_size(child(child(meters, channel), 0), LV_PCT(50), LV_PCT(100));
                lv_refr_now(lv_display_get_default());
                for (int channel : {0, 1})
                    expect_color(child(child(meters, channel), 0), palette->accent);
            }
        }
    }
    auto* probe = show(16);
    adjacent(child(probe, reverse ? 2 : 0), child(probe, 1), gap);
    adjacent(child(probe, 1), child(probe, reverse ? 0 : 2), gap);
    check_apply_confirmation(reverse, gap);

    auto* library = show(19);
    touch(owner(library, "After the rain"));
    auto* player = ui::music_page::state();
    assert(player->view == ui::music_page::View::Playing);
    auto controls = bounds(lv_obj_get_parent(player->play_label));
    assert(reverse ? controls.y2 + gap < bounds(player->title).y1 : bounds(player->duration).y2 + gap < controls.y1);
    assert(bounds(player->title).y2 < bounds(player->progress).y1);

    auto* geo = show(20);
    auto* first = child(geo, -2);
    auto* second = child(geo, -1);
    adjacent(first, second, native ? 3 : gap);
    assert((lv_obj_get_height(first) < lv_obj_get_height(second)) == reverse);

    check_companion(reverse, gap);
    show(15);
    check_route_controls(reverse, gap);
    preview_exit_page();
    gps::ui::runtime::enter(nullptr, lv_screen_active(), gps::ui::shell::Projection::GpsStatus);
    lv_obj_update_layout(lv_screen_active());
    auto* fix = owner(lv_screen_active(), "Fix");
    if (reverse) adjacent(owner(lv_screen_active(), "Sat"), fix, gap);
    else adjacent(fix, owner(lv_screen_active(), "Coord"), native ? 2 : gap);
    gps::ui::runtime::exit(lv_screen_active());
    check_node(reverse, gap);

    show(18);
    auto* cancel = owner(lv_screen_active(), "Cancel");
    auto* row = lv_obj_get_parent(cancel);
    auto* summary = find_text(lv_screen_active(), "Power off device now?");
    auto* hint = find_text(lv_screen_active(), "USB power keeps the device awake.");
    assert(lv_group_get_focused(lv_group_get_default()) == cancel);
    if (reverse) adjacent(row, summary, gap);
    else if (!native) adjacent(hint, row, gap);
    touch(cancel);
    assert(!find_text(lv_screen_active(), "Power Off"));
    preview_exit_page();
}
