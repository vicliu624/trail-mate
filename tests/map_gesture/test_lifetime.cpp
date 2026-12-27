#include "ui/widgets/map/map_viewport.h"
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>

#define MAP_VIEWPORT_LOG(...) ((void)0)
#define MAP_DIAG(...) ((void)0)

namespace ui::widgets::map
{
// Use real LVGL objects, timers and owner methods. Only tile I/O and drawing
// are replaced. Count constructions, including allocations after teardown.
int created = 0, released = 0, deleted = 0, loads = 0, paints = 0;
constexpr int TILE_RECORD_LIMIT = 4;
struct MarkerSession
{
};
struct RuntimeImpl
{
    RuntimeImpl() { ++created; }
    Widgets widgets{};
    Model model{};
    ui::map::MapOverlaySnapshot overlay{};
    std::vector<int> tiles;
    int tile_ctx{}, anchor{}, render_queue{}, marker_drag_dx{}, marker_drag_dy{};
    lv_timer_t* loader_timer = nullptr;
    uint32_t loader_interval_ms{};
    bool alive{}, has_visible_map_data{}, has_map_data{}, drag_preview_active{};
    MarkerSession* markers = nullptr;
    const ui::map::MapMarkerBinding* marker_binding = nullptr;
};
const Widgets& empty_widgets()
{
    static const Widgets empty{};
    return empty;
}
void init_tile_context(int&, lv_obj_t*, int*, std::vector<int>*, int*, bool*, bool*) {}
void cleanup_tiles(int&) {}
void release_tile_context(int&) { ++released; }
void draw_markers(lv_event_t*) {}
void gesture_surface_event_cb(lv_event_t*) {}
void make_plain(lv_obj_t*) {}
void loader_timer_cb(lv_timer_t*) { ++loads; }
void refresh_tiles(RuntimeImpl&, const char*, bool) {}
void render_overlay(RuntimeImpl&) { ++paints; }
void translate_loaded_tiles(RuntimeImpl&, int, int) {}
void translate_children(lv_obj_t*, int, int) {}
uint8_t sanitize_map_source(uint8_t value) { return value; }
#include "map_lifetime_actual.inc"
} // namespace ui::widgets::map

int main()
{
    using namespace ui::widgets::map;
    lv_init();
    auto* display = lv_display_create(320, 240);
    std::vector<uint16_t> pixels(320 * 240);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size() * 2, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*)
                            { lv_display_flush_ready(d); });
    Runtime runtime;
    const ui::map::MapOverlaySnapshot empty_overlay{};
    for (int i = 0; i < 100; ++i)
    {
        auto view = create(runtime, lv_screen_active(), 5);
        Runtime owner(std::move(runtime));
        assert(!widgets(runtime).root && widgets(owner).root == view.root);
        lv_obj_add_event_cb(
            view.root, [](lv_event_t* e)
            {
                                auto& closing = *static_cast<Runtime*>(lv_event_get_user_data(e));
                                assert(!widgets(closing).root);
                                destroy(closing);
                                apply_model(closing, {});
                                ++deleted; },
            LV_EVENT_DELETE, &owner);
        apply_model(owner, {});
        apply_overlay(owner, empty_overlay);
        lv_tick_inc(10);
        lv_timer_handler();
        const int before = loads;
        assert(before > i);
        destroy(owner);
        destroy(owner);
        set_size(owner, 100, 100);
        apply_model(owner, {});
        apply_model_lightweight(owner, {});
        apply_overlay(owner, empty_overlay);
        lv_tick_inc(10);
        lv_timer_handler();
        assert(loads == before && created == i + 1 && deleted == created && released == created);
        assert(paints == 2 * created);
    }
    lv_display_delete(display);
    lv_deinit();
}
