/**
 * @file map_viewport.cpp
 * @brief Shared map viewport facade backed by the platform tile runtime.
 */

#include "ui/widgets/map/map_viewport.h"
#include "ui/widgets/map/map_diagnostics.h"

#include "platform/ui/device_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/localization.h"
#include "ui/support/overlay_path_segments.h"
#include "ui/theme/selection.h"
#if defined(TRAIL_MATE_THEME_RUNTIME)
#include "ui/theme/design_style.h"
#endif
#include "ui/widgets/map/map_tiles.h"
#include "ui_map_runtime/map_geo_coordinates.h"
#include "ui_presentation/map/map_marker_cache.h"
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
#include "ui/widgets/map/poi_overlay.h"
#include "ui_map_runtime/map_poi/annotation_frame.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(TRAIL_MATE_LINUX_APRS)
#include "ui_aprs_runtime/map_layer.h"
#include <memory>
#endif

#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#endif

namespace ui::widgets::map
{

#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
struct PoiSnapshotDeleter
{
    void operator()(ui::map::MapPoiItem* data) const noexcept
    {
#if defined(ESP_PLATFORM)
        heap_caps_free(data);
#else
        std::free(data);
#endif
    }
};
void* allocate_annotation_memory(std::size_t bytes, void*)
{
#if defined(ESP_PLATFORM)
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return std::malloc(bytes);
#endif
}
void release_annotation_memory(void* memory, void*)
{
#if defined(ESP_PLATFORM)
    heap_caps_free(memory);
#else
    std::free(memory);
#endif
}
#endif

struct MarkerSession
{
    ui::map::MapMarkerCache cache;
    GeoPoint reference;
    lv_point_t reference_pixel{};
    int zoom = -1;
    uint8_t coord_system = 0;
    int width = 0;
    int height = 0;
    uint32_t retry_at = 0;
};

struct RuntimeImpl
{
#if defined(ESP_PLATFORM)
    void* operator new(std::size_t size)
    {
        void* ptr = heap_caps_malloc_prefer(size,
                                            2,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        return ptr != nullptr ? ptr : ::operator new(size);
    }

    void operator delete(void* ptr) noexcept
    {
        heap_caps_free(ptr);
    }

    void operator delete(void* ptr, std::size_t) noexcept
    {
        operator delete(ptr);
    }
#endif

    Widgets widgets{};
    Model model{};
#if defined(TRAIL_MATE_LINUX_APRS)
    std::unique_ptr<::ui::aprs_runtime::MapLayer> aprs_layer;
#endif
    ui::map::MapOverlaySnapshot overlay{};
    const ui::map::MapMarkerBinding* marker_binding = nullptr;
    MarkerSession* markers = nullptr;
    uint32_t marker_retry_at = 0;
    int marker_drag_dx = 0;
    int marker_drag_dy = 0;
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    PoiOverlay poi_overlay;
    ui::map_poi::AnnotationFrame annotation_frame{allocate_annotation_memory, release_annotation_memory};
    uint32_t poi_seen_revision = 0;
    uint64_t poi_font_signature = 0;
    uint32_t poi_allocation_retry_ms = 0;
#endif
    MapAnchor anchor{};
    std::vector<MapTile> tiles{};
    ui::map_tiles::MapTileRenderQueue render_queue{};
    TileContext tile_ctx{};
    lv_timer_t* loader_timer = nullptr;
#if defined(ARDUINO_ARCH_ESP32)
    lv_timer_t* completion_timer = nullptr;
#endif
    uint32_t loader_interval_ms = 50;
    uint32_t last_loader_active_log_ms = 0;
    bool loader_paused = false;
    bool alive = false;
    bool has_map_data = false;
    bool has_visible_map_data = false;
    GestureCallback gesture_callback = nullptr;
    void* gesture_user_data = nullptr;
    bool gesture_enabled = false;
    bool gesture_pressed = false;
    bool gesture_dragging = false;
    bool drag_preview_active = false;
    lv_point_t gesture_start{};
    lv_point_t gesture_last{};
};

namespace
{

#ifndef MAP_VIEWPORT_DEBUG
#define MAP_VIEWPORT_DEBUG 0
#endif

#if MAP_VIEWPORT_DEBUG
#define MAP_VIEWPORT_LOG(...) std::printf("[MapViewport] " __VA_ARGS__)
#else
#define MAP_VIEWPORT_LOG(...) \
    do                        \
    {                         \
    } while (0)
#endif

constexpr double kCoordPi = 3.14159265358979323846;
constexpr int kGestureDragStartPx = 6;

void make_plain(lv_obj_t* obj)
{
    if (!obj)
    {
        return;
    }

    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
}

bool is_runtime_alive(const RuntimeImpl& impl)
{
    return impl.alive &&
           impl.widgets.root &&
           lv_obj_is_valid(impl.widgets.root) &&
           impl.widgets.tile_layer &&
           lv_obj_is_valid(impl.widgets.tile_layer);
}

void reset_gesture_state(RuntimeImpl& impl)
{
    impl.gesture_pressed = false;
    impl.gesture_dragging = false;
    impl.gesture_start = lv_point_t{};
    impl.gesture_last = lv_point_t{};
}

void emit_gesture_event(RuntimeImpl& impl, GesturePhase phase, const lv_point_t& point)
{
    if (!impl.gesture_callback)
    {
        return;
    }

    GestureEvent event{};
    event.phase = phase;
    event.point = point;
    event.total_dx = static_cast<int>(point.x - impl.gesture_start.x);
    event.total_dy = static_cast<int>(point.y - impl.gesture_start.y);
    event.dragging = impl.gesture_dragging;
    impl.gesture_callback(event, impl.gesture_user_data);
}

void update_gesture_surface_visibility(RuntimeImpl& impl)
{
    if (!impl.widgets.gesture_surface || !lv_obj_is_valid(impl.widgets.gesture_surface))
    {
        return;
    }

    const bool visible = impl.gesture_enabled && impl.gesture_callback != nullptr;
    if (visible)
    {
        lv_obj_clear_flag(impl.widgets.gesture_surface, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(impl.widgets.gesture_surface, LV_OBJ_FLAG_HIDDEN);
        reset_gesture_state(impl);
    }

    MAP_VIEWPORT_LOG("gesture_surface enabled=%d callback=%d visible=%d obj=%p\n",
                     impl.gesture_enabled ? 1 : 0,
                     impl.gesture_callback ? 1 : 0,
                     visible ? 1 : 0,
                     impl.widgets.gesture_surface);
}

lv_indev_t* resolve_event_indev(lv_event_t* e)
{
    if (e)
    {
        if (lv_indev_t* indev = lv_event_get_indev(e))
        {
            return indev;
        }
    }
    return lv_indev_active();
}

bool resolve_event_point(lv_event_t* e, lv_point_t& out_point)
{
    lv_indev_t* indev = resolve_event_indev(e);
    if (!indev)
    {
        out_point = {};
        return false;
    }

    lv_indev_get_point(indev, &out_point);
    return true;
}

void gesture_surface_event_cb(lv_event_t* e)
{
    auto* impl = static_cast<RuntimeImpl*>(lv_event_get_user_data(e));
    if (!impl || !impl->gesture_enabled || !impl->gesture_callback || !is_runtime_alive(*impl))
    {
        return;
    }

    lv_point_t point{};
    const bool has_point = resolve_event_point(e, point);
    const lv_event_code_t code = lv_event_get_code(e);

    switch (code)
    {
    case LV_EVENT_PRESSED:
        if (!has_point)
        {
            return;
        }
        impl->gesture_pressed = true;
        impl->gesture_dragging = false;
        impl->gesture_start = point;
        impl->gesture_last = point;
        emit_gesture_event(*impl, GesturePhase::Pressed, point);
        break;

    case LV_EVENT_PRESSING:
        if (!impl->gesture_pressed || !has_point)
        {
            return;
        }

        impl->gesture_last = point;
        if (!impl->gesture_dragging)
        {
            const int dx = static_cast<int>(point.x - impl->gesture_start.x);
            const int dy = static_cast<int>(point.y - impl->gesture_start.y);
            if (std::abs(dx) < kGestureDragStartPx && std::abs(dy) < kGestureDragStartPx)
            {
                return;
            }

            impl->gesture_dragging = true;
            MAP_VIEWPORT_LOG("drag_begin root=%p dx=%d dy=%d\n",
                             impl->widgets.root,
                             dx,
                             dy);
            emit_gesture_event(*impl, GesturePhase::DragBegin, point);
        }

        if (impl->gesture_dragging)
        {
            // This is an object callback, not an input-device interceptor.
            // stop_processing persists across PRESSING in LVGL 9.4 and can
            // swallow the following RELEASED before it reaches this object.
            // Consume only this event's bubbling; preserve the release lifecycle.
            lv_event_stop_bubbling(e);
            MAP_VIEWPORT_LOG("drag_update root=%p dx=%d dy=%d\n",
                             impl->widgets.root,
                             static_cast<int>(point.x - impl->gesture_start.x),
                             static_cast<int>(point.y - impl->gesture_start.y));
            emit_gesture_event(*impl, GesturePhase::DragUpdate, point);
        }
        break;

    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (!impl->gesture_pressed)
        {
            return;
        }

        if (!has_point)
        {
            point = impl->gesture_last;
        }

        if (impl->gesture_dragging)
        {
            lv_event_stop_bubbling(e);
            MAP_DIAG("[MAPD][gesture-end] t=%lu code=%d dx=%d dy=%d\n",
                     static_cast<unsigned long>(lv_tick_get()), static_cast<int>(code),
                     static_cast<int>(point.x - impl->gesture_start.x), static_cast<int>(point.y - impl->gesture_start.y));
            MAP_VIEWPORT_LOG("drag_end root=%p dx=%d dy=%d code=%d\n",
                             impl->widgets.root,
                             static_cast<int>(point.x - impl->gesture_start.x),
                             static_cast<int>(point.y - impl->gesture_start.y),
                             static_cast<int>(code));
            emit_gesture_event(*impl,
                               code == LV_EVENT_PRESS_LOST ? GesturePhase::Cancel : GesturePhase::DragEnd,
                               point);
        }

        else if (code == LV_EVENT_RELEASED)
        {
            emit_gesture_event(*impl, GesturePhase::Tapped, point);
        }
        reset_gesture_state(*impl);
        break;

    default:
        break;
    }
}

void prime_visible_tiles(RuntimeImpl& impl, const char* reason)
{
    if (!is_runtime_alive(impl) || !impl.model.focus_point.valid)
    {
        MAP_VIEWPORT_LOG("prime_visible_tiles skipped reason=%s alive=%d focus=%d\n",
                         reason ? reason : "<none>",
                         impl.alive ? 1 : 0,
                         impl.model.focus_point.valid ? 1 : 0);
        return;
    }

    MAP_VIEWPORT_LOG("prime_visible_tiles begin reason=%s map_data=%d visible_map=%d\n",
                     reason ? reason : "<none>",
                     impl.has_map_data ? 1 : 0,
                     impl.has_visible_map_data ? 1 : 0);

    for (int attempt = 0; attempt < 2 && !impl.has_visible_map_data; ++attempt)
    {
        tile_loader_step(impl.tile_ctx);
        MAP_VIEWPORT_LOG("prime_visible_tiles step=%d visible_map=%d map_data=%d\n",
                         attempt + 1,
                         impl.has_visible_map_data ? 1 : 0,
                         impl.has_map_data ? 1 : 0);
    }

    MAP_VIEWPORT_LOG("prime_visible_tiles end reason=%s map_data=%d visible_map=%d\n",
                     reason ? reason : "<none>",
                     impl.has_map_data ? 1 : 0,
                     impl.has_visible_map_data ? 1 : 0);
}

GeoPoint transformed_focus(const Model& model)
{
    GeoPoint out{};
    transform_geo_point(model.focus_point, model.coord_system, out);
    return out;
}

void refresh_tiles(RuntimeImpl& impl, const char* reason, bool prime_visible)
{
    if (!is_runtime_alive(impl))
    {
        MAP_VIEWPORT_LOG("refresh_tiles skipped reason=%s alive=%d root=%p tile=%p\n",
                         reason ? reason : "<none>",
                         impl.alive ? 1 : 0,
                         impl.widgets.root,
                         impl.widgets.tile_layer);
        return;
    }

    if (!impl.model.focus_point.valid)
    {
        MAP_VIEWPORT_LOG("refresh_tiles skipped reason=%s focus=invalid\n",
                         reason ? reason : "<none>");
        cleanup_tiles(impl.tile_ctx);
        impl.anchor.valid = false;
        return;
    }

    GeoPoint focus = transformed_focus(impl.model);
    if (!focus.valid)
    {
        MAP_VIEWPORT_LOG("refresh_tiles skipped reason=%s transformed_focus=invalid\n",
                         reason ? reason : "<none>");
        cleanup_tiles(impl.tile_ctx);
        impl.anchor.valid = false;
        return;
    }

    lv_obj_update_layout(impl.widgets.root);
    set_map_render_options(impl.model.map_source, impl.model.contour_enabled);
    calculate_required_tiles(impl.tile_ctx,
                             focus.lat,
                             focus.lon,
                             impl.model.zoom,
                             impl.model.pan_x,
                             impl.model.pan_y,
                             true);
    if (prime_visible)
    {
        prime_visible_tiles(impl, reason);
    }
    MAP_VIEWPORT_LOG("refresh_tiles reason=%s zoom=%d pan=%d,%d src=%u contour=%d anchor=%d size=%dx%d map_data=%d visible_map=%d\n",
                     reason ? reason : "<none>",
                     impl.model.zoom,
                     impl.model.pan_x,
                     impl.model.pan_y,
                     sanitize_map_source(impl.model.map_source),
                     impl.model.contour_enabled ? 1 : 0,
                     impl.anchor.valid ? 1 : 0,
                     static_cast<int>(lv_obj_get_width(impl.widgets.tile_layer)),
                     static_cast<int>(lv_obj_get_height(impl.widgets.tile_layer)),
                     impl.has_map_data ? 1 : 0,
                     impl.has_visible_map_data ? 1 : 0);
}

lv_color_t overlay_color(::ui::map::MapOverlayStyle style)
{
    switch (style)
    {
    case ::ui::map::MapOverlayStyle::OwnPosition:
        return lv_color_hex(0x2563EB);
    case ::ui::map::MapOverlayStyle::Team:
        return lv_color_hex(0x16A34A);
    case ::ui::map::MapOverlayStyle::Route:
        return lv_color_hex(0xF59E0B);
    case ::ui::map::MapOverlayStyle::Track:
        return lv_color_hex(0x7C3AED);
    case ::ui::map::MapOverlayStyle::Warning:
        return lv_color_hex(0xDC2626);
    case ::ui::map::MapOverlayStyle::Default:
    default:
        return lv_color_hex(0x111827);
    }
}

void clear_overlay_layer(RuntimeImpl& impl)
{
    if (impl.widgets.overlay_layer && lv_obj_is_valid(impl.widgets.overlay_layer))
    {
        lv_obj_clean(impl.widgets.overlay_layer);
    }
}

uint32_t child_count(lv_obj_t* obj)
{
    if (!obj)
    {
        return 0;
    }
#if LVGL_VERSION_MAJOR >= 9
    return lv_obj_get_child_count(obj);
#else
    return static_cast<uint32_t>(lv_obj_get_child_cnt(obj));
#endif
}

void translate_children(lv_obj_t* parent, int dx, int dy)
{
    if (!parent || !lv_obj_is_valid(parent) || (dx == 0 && dy == 0))
    {
        return;
    }

    const uint32_t count = child_count(parent);
    for (uint32_t i = 0; i < count; ++i)
    {
        lv_obj_t* child = lv_obj_get_child(parent, static_cast<int32_t>(i));
        if (!child || !lv_obj_is_valid(child))
        {
            continue;
        }
        lv_obj_set_pos(child,
                       static_cast<lv_coord_t>(lv_obj_get_x(child) + dx),
                       static_cast<lv_coord_t>(lv_obj_get_y(child) + dy));
    }
}

void translate_loaded_tiles(RuntimeImpl& impl, int dx, int dy)
{
    if (dx == 0 && dy == 0)
    {
        return;
    }

    const int anchor_pan_x = impl.anchor.gps_tile_screen_x + impl.anchor.gps_offset_x -
                             lv_obj_get_width(impl.widgets.tile_layer) / 2;
    const int anchor_pan_y = impl.anchor.gps_tile_screen_y + impl.anchor.gps_offset_y -
                             lv_obj_get_height(impl.widgets.tile_layer) / 2;
    for (auto& tile : impl.tiles)
    {
        if (!tile.img_obj || !lv_obj_is_valid(tile.img_obj) || tile.z != impl.model.zoom || tile.map_source != impl.model.map_source)
        {
            continue;
        }
        int screen_x = 0, screen_y = 0;
        if (!tile_screen_pos_xyz(impl.tile_ctx, tile.x, tile.y, tile.z, screen_x, screen_y))
            continue;
        // Objects can have been placed by different asynchronous callbacks.
        // Reproject their tile identity instead of accumulating their position.
        screen_x += impl.model.pan_x - anchor_pan_x;
        screen_y += impl.model.pan_y - anchor_pan_y;
        lv_obj_set_pos(tile.img_obj, static_cast<lv_coord_t>(screen_x), static_cast<lv_coord_t>(screen_y));
        // Prefetched descriptors already own pixels. Reveal them immediately
        // when a lightweight drag brings them into view, without new SD I/O.
        const bool visible = tile_in_rect(lv_obj_get_x(tile.img_obj), lv_obj_get_y(tile.img_obj),
                                          lv_obj_get_width(impl.widgets.tile_layer), lv_obj_get_height(impl.widgets.tile_layer), 0);
        if (visible) lv_obj_clear_flag(tile.img_obj, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(tile.img_obj, LV_OBJ_FLAG_HIDDEN);
    }
}

bool project_geo_point(const RuntimeImpl& impl, const GeoPoint& point, lv_point_t& out_screen_point)
{
    if (!is_runtime_alive(impl) || !impl.anchor.valid || !point.valid)
    {
        return false;
    }

    GeoPoint transformed{};
    if (!transform_geo_point(point, impl.model.coord_system, transformed) || !transformed.valid)
    {
        return false;
    }

    int screen_x = 0;
    int screen_y = 0;
    if (!gps_screen_pos(impl.tile_ctx, transformed.lat, transformed.lon, screen_x, screen_y))
    {
        return false;
    }

    out_screen_point.x = static_cast<lv_coord_t>(screen_x);
    out_screen_point.y = static_cast<lv_coord_t>(screen_y);
    return true;
}

bool screen_center_from_model_pan(const RuntimeImpl& impl, double& lat, double& lon)
{
    if (!impl.anchor.valid)
    {
        return false;
    }

    const int32_t world_px = static_cast<int32_t>(impl.anchor.n * TILE_SIZE);
    if (world_px <= 0)
    {
        return false;
    }

    const int64_t cx =
        static_cast<int64_t>(impl.anchor.gps_global_pixel_x) - static_cast<int64_t>(impl.model.pan_x);
    const int64_t cy =
        static_cast<int64_t>(impl.anchor.gps_global_pixel_y) - static_cast<int64_t>(impl.model.pan_y);

    int64_t x = cx % world_px;
    if (x < 0)
    {
        x += world_px;
    }

    int64_t y = cy;
    if (y < 0)
    {
        y = 0;
    }
    if (y >= world_px)
    {
        y = world_px - 1;
    }

    lon = (static_cast<double>(x) / static_cast<double>(world_px)) * 360.0 - 180.0;
    const double y_ratio = static_cast<double>(y) / static_cast<double>(world_px);
    const double lat_rad = std::atan(std::sinh(kCoordPi * (1.0 - 2.0 * y_ratio)));
    lat = lat_rad * 180.0 / kCoordPi;

    constexpr double kMaxMercatorLat = 85.05112878;
    if (lat > kMaxMercatorLat)
    {
        lat = kMaxMercatorLat;
    }
    if (lat < -kMaxMercatorLat)
    {
        lat = -kMaxMercatorLat;
    }
    return true;
}

void collect_marker(const ui::map::MapMarker& marker, void* context)
{
    auto& impl = *static_cast<RuntimeImpl*>(context);
    auto& session = *impl.markers;
    lv_point_t point{};
    if (!project_geo_point(impl, {true, marker.latitude_e7 / 1e7, marker.longitude_e7 / 1e7}, point)) return;
    constexpr int margin = 64;
    if (point.x < -margin || point.y < -margin || point.x > session.width + margin || point.y > session.height + margin) return;
    const int64_t dx = point.x - session.width / 2;
    const int64_t dy = point.y - session.height / 2;
    uint64_t distance = static_cast<uint64_t>(dx * dx + dy * dy);
    // Visible markers always precede candidates kept only for the pan margin.
    if (point.x < 0 || point.y < 0 || point.x > session.width || point.y > session.height) distance += uint64_t{1} << 48;
    session.cache.offer(marker, distance);
}

void refresh_markers(RuntimeImpl& impl)
{
    const auto* binding = impl.marker_binding;
    if (!binding || !binding->source || !binding->allocate || !binding->release || !is_runtime_alive(impl)) return;
    const auto status = binding->source->markerStatus();
    if (!status.ready)
    {
        if (impl.markers)
        {
            impl.markers->~MarkerSession();
            binding->release(impl.markers);
            impl.markers = nullptr;
            lv_obj_invalidate(impl.widgets.overlay_layer);
        }
        return;
    }
    const auto now = lv_tick_get();
    if (!impl.markers)
    {
        if (impl.marker_retry_at && static_cast<int32_t>(now - impl.marker_retry_at) < 0) return;
        void* memory = binding->allocate(sizeof(MarkerSession));
        if (!memory)
        {
            impl.marker_retry_at = now + 3000;
            return;
        }
        impl.markers = new (memory) MarkerSession{};
        impl.marker_retry_at = 0;
    }
    auto& session = *impl.markers;
    if (session.retry_at && static_cast<int32_t>(now - session.retry_at) < 0 &&
        session.cache.seen.revision == status.revision) return;
    const int width = lv_obj_get_width(impl.widgets.root);
    const int height = lv_obj_get_height(impl.widgets.root);
    if (!impl.anchor.valid || width <= 0 || height <= 0) return;
    lv_point_t reference{};
    const int margin = session.cache.truncated ? 0 : 64;
    const bool moved = session.zoom != impl.model.zoom || session.coord_system != impl.model.coord_system ||
                       session.width != width || session.height != height ||
                       !project_geo_point(impl, session.reference, reference) ||
                       std::abs(reference.x - session.reference_pixel.x) > margin ||
                       std::abs(reference.y - session.reference_pixel.y) > margin;
    if (!moved && !session.cache.stale(status)) return;
    session.cache.reset();
    session.width = width;
    session.height = height;
    session.zoom = impl.model.zoom;
    session.coord_system = impl.model.coord_system;
    session.reference = impl.model.focus_point;
    project_geo_point(impl, session.reference, session.reference_pixel);
    if (!binding->source->visitMarkers(collect_marker, &impl, session.cache.scratch, sizeof(session.cache.scratch)))
    {
        session.cache.reset(); // Never display a partially read card/session.
        session.cache.seen = status;
        session.retry_at = now + 3000;
    }
    else
    {
        session.cache.commit(status);
        session.retry_at = 0;
    }
    lv_obj_invalidate(impl.widgets.overlay_layer);
}

void draw_overlay_paths(lv_event_t* event, const RuntimeImpl& impl)
{
    if (!impl.overlay.header.valid) return;
    auto* layer = lv_event_get_layer(event);
    auto* object = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    if (!layer || !object) return;
    lv_area_t origin;
    lv_obj_get_coords(object, &origin);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width = 2;
    line.opa = LV_OPA_COVER;
    ::ui::support::visitOverlayPathSegments(
        impl.overlay,
        [&](const ::ui::map::MapGeoPoint& point, lv_point_t& output)
        { return project_geo_point(impl, {point.valid, point.lat, point.lon}, output); },
        [&](const lv_point_t& a, const lv_point_t& b, ::ui::map::MapOverlayStyle style)
        {
            line.p1 = {static_cast<lv_value_precise_t>(a.x + origin.x1), static_cast<lv_value_precise_t>(a.y + origin.y1)};
            line.p2 = {static_cast<lv_value_precise_t>(b.x + origin.x1), static_cast<lv_value_precise_t>(b.y + origin.y1)};
            line.color = overlay_color(style);
            lv_draw_line(layer, &line);
        });
}

void draw_markers(lv_event_t* event)
{
    const auto& impl = *static_cast<RuntimeImpl*>(lv_event_get_user_data(event));
    draw_overlay_paths(event, impl);
    if (!impl.markers || !impl.markers->cache.valid || !impl.marker_binding) return;
    const auto status = impl.marker_binding->source->markerStatus();
    if (!status.ready || status.revision != impl.markers->cache.seen.revision) return;
    auto* layer = lv_event_get_layer(event);
    lv_area_t origin{};
    lv_obj_get_coords(impl.widgets.overlay_layer, &origin);
    const auto* font = lv_obj_get_style_text_font(impl.widgets.overlay_layer, LV_PART_MAIN);
    for (std::size_t i = 0; i < impl.markers->cache.count; ++i)
    {
        const auto& marker = impl.markers->cache.entries[i].marker;
        lv_point_t point{};
        if (!project_geo_point(impl, {true, marker.latitude_e7 / 1e7, marker.longitude_e7 / 1e7}, point)) continue;
        point.x += impl.marker_drag_dx;
        point.y += impl.marker_drag_dy;
        if (point.x < -8 || point.y < -8 || point.x >= lv_area_get_width(&origin) || point.y >= lv_area_get_height(&origin)) continue;
        const auto color = lv_color_hex(status.clock_valid && status.now <= marker.active_until ? 0xDC2626 : 0x808080);
        lv_draw_rect_dsc_t dot;
        lv_draw_rect_dsc_init(&dot);
        dot.bg_color = color;
        dot.bg_opa = LV_OPA_COVER;
        dot.radius = LV_RADIUS_CIRCLE;
        lv_area_t area{origin.x1 + point.x - 3, origin.y1 + point.y - 3,
                       origin.x1 + point.x + 3, origin.y1 + point.y + 3};
        lv_draw_rect(layer, &dot, &area);
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.font = ui::fonts::content_font(marker.title, font);
        label.text = marker.title;
        label.text_local = 1;
        label.color = color;
        area = {origin.x1 + point.x + 6, origin.y1 + point.y - 8, origin.x2, origin.y1 + point.y - 8 + label.font->line_height};
        if (area.x1 <= area.x2) lv_draw_label(layer, &label, &area);
    }
}

void render_overlay(RuntimeImpl& impl)
{
    if (!is_runtime_alive(impl) ||
        !impl.widgets.overlay_layer ||
        !lv_obj_is_valid(impl.widgets.overlay_layer))
    {
        return;
    }

    clear_overlay_layer(impl);
    impl.marker_drag_dx = 0;
    impl.marker_drag_dy = 0;
    refresh_markers(impl);
    // Paths have no child objects to invalidate their old or new pixels.
    lv_obj_invalidate(impl.widgets.overlay_layer);
    if (!impl.overlay.header.valid)
    {
        return;
    }

    for (std::size_t i = 0; i < impl.overlay.item_count; ++i)
    {
        const auto& item = impl.overlay.items[i];
        if (item.path_flags & 1) continue; // existing draw callback renders paths
        if (!item.visible || !item.point.valid)
        {
            continue;
        }

        lv_point_t point{};
        GeoPoint geo{item.point.valid, item.point.lat, item.point.lon};
        if (!project_geo_point(impl, geo, point))
        {
            continue;
        }

        lv_obj_t* marker = lv_obj_create(impl.widgets.overlay_layer);
        make_plain(marker);
        lv_obj_set_size(marker, 8, 8);
        lv_obj_set_style_radius(marker, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(marker, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(marker, overlay_color(item.style), 0);
#if defined(TRAIL_MATE_THEME_RUNTIME)
        if (::ui::skin::design()) ::ui::skin::mark_data_color(marker);
#endif
        lv_obj_set_style_border_width(marker, 1, 0);
        lv_obj_set_style_border_color(marker, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_pos(marker,
                       static_cast<lv_coord_t>(point.x - 4),
                       static_cast<lv_coord_t>(point.y - 4));

        if (!item.label.empty())
        {
            lv_obj_t* label = lv_label_create(impl.widgets.overlay_layer);
            lv_label_set_text(label, item.label.c_str());
            ::ui::i18n::log_direct_text_route("map_overlay", label, item.label.c_str());
            lv_obj_set_style_text_color(label, overlay_color(item.style), 0);
#if defined(TRAIL_MATE_THEME_RUNTIME)
            if (const auto* design = ::ui::skin::design())
            {
                // Raster tiles have variable luminance. Keep the marker's
                // data color and give its text a validated, opaque pair.
                ::ui::skin::mark_data_color(label);
                lv_obj_set_style_text_color(label, ::ui::skin::pigment(design->map.ink), 0);
                lv_obj_set_style_bg_color(label, ::ui::skin::pigment(design->map.fill), 0);
                lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
            }
#endif
            if (::ui::skin::console())
            {
                // Console ink needs a dark backing over light raster tiles.
                lv_obj_set_style_bg_color(label, lv_color_black(), 0);
                lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
            }
            lv_obj_set_pos(label,
                           static_cast<lv_coord_t>(point.x + 6),
                           static_cast<lv_coord_t>(point.y - 8));
        }
    }
}

#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
void refresh_poi_overlay(RuntimeImpl& impl, bool force)
{
    if (!force && impl.poi_seen_revision == impl.tile_ctx.poi_revision &&
        impl.poi_font_signature == impl.poi_overlay.font_signature()) return;
    ui::map::MapPoiSnapshot metadata;
    map_poi_snapshot(impl.tile_ctx, metadata);
    if (!metadata.enabled || (metadata.candidate_count == 0 && !metadata.loading))
    {
        impl.poi_overlay.clear();
        impl.annotation_frame.clear();
        impl.poi_seen_revision = impl.tile_ctx.poi_revision;
        impl.poi_font_signature = impl.poi_overlay.font_signature();
        return;
    }
    const bool same_view = impl.annotation_frame.same_view(metadata);
    if (!same_view) impl.poi_overlay.clear();
    if (metadata.candidate_count == 0) return;
    const uint32_t now = lv_tick_get();
    if (impl.poi_allocation_retry_ms && static_cast<int32_t>(impl.poi_allocation_retry_ms - now) > 0) return;
    if (!impl.annotation_frame.begin(metadata.candidate_count, metadata))
    {
        impl.poi_allocation_retry_ms = now + 1000U;
        return;
    }
    visit_map_annotations(
        impl.tile_ctx, [](void* context, const ui::map_poi::AnnotationCandidate& candidate)
        { static_cast<ui::map_poi::AnnotationFrame*>(context)->add(candidate); },
        &impl.annotation_frame);
    impl.poi_overlay.prepare_text("");
    for (std::size_t i = 0; i < impl.annotation_frame.candidate_count(); ++i)
        impl.poi_overlay.prepare_text(impl.annotation_frame.candidates()[i].name);
    ui::map_poi::AnnotationLayoutOptions options;
    options.width = metadata.width;
    options.height = metadata.height;
    const int zoom = impl.anchor.z;
    options.max_labels = ui::map_poi::annotation_label_budget(zoom);
    options.road_reservation = zoom <= 6 ? 0 : zoom <= 11 ? 3
                                                          : 8;
    options.place_reservation = zoom <= 11 ? 6 : 2;
    if (!impl.annotation_frame.finish(options, PoiOverlay::measure_text, &impl.poi_overlay)) return;
    impl.poi_overlay.update(impl.annotation_frame.snapshot());
    impl.poi_font_signature = impl.poi_overlay.font_signature();
    impl.poi_allocation_retry_ms = 0;
    impl.poi_seen_revision = impl.tile_ctx.poi_revision;
}
#endif

#if defined(ARDUINO_ARCH_ESP32)
void completion_timer_cb(lv_timer_t* timer)
{
    auto* impl = static_cast<RuntimeImpl*>(lv_timer_get_user_data(timer));
    if (!impl || !is_runtime_alive(*impl) || impl->loader_paused ||
        !impl->model.focus_point.valid || !map_tile_completions_pending()) return;
    // Only committed results trigger the bounded UI work. Idle checks do not
    // resubmit requests, visit SD, refresh markers, or invalidate the display.
    // Lightweight dragging moves existing objects immediately, while the
    // planning anchor advances only on the regular loader tick. Position new
    // images in the same current preview frame, then restore the planning
    // anchor so its next boundary comparison still sees the full movement.
    const int anchor_x = impl->anchor.gps_tile_screen_x;
    const int anchor_y = impl->anchor.gps_tile_screen_y;
    if (impl->drag_preview_active && impl->anchor.valid)
    {
        impl->anchor.gps_tile_screen_x += impl->model.pan_x - impl->tile_ctx.previous_pan_x;
        impl->anchor.gps_tile_screen_y += impl->model.pan_y - impl->tile_ctx.previous_pan_y;
    }
    tile_loader_step(impl->tile_ctx);
    impl->anchor.gps_tile_screen_x = anchor_x;
    impl->anchor.gps_tile_screen_y = anchor_y;
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    if (!impl->gesture_pressed && !impl->gesture_dragging && !impl->drag_preview_active)
        refresh_poi_overlay(*impl, false);
#endif
}
#endif

void loader_timer_cb(lv_timer_t* timer)
{
    auto* impl = static_cast<RuntimeImpl*>(lv_timer_get_user_data(timer));
#if TRAIL_MATE_MAP_DIAGNOSTICS
    static uint32_t last_diagnostic_ms = 0;
    if (impl && lv_tick_get() - last_diagnostic_ms >= 2000U)
    {
        last_diagnostic_ms = lv_tick_get();
        MAP_DIAG("[MAPD][heartbeat] t=%lu alive=%d focus=%d pressed=%d dragging=%d preview=%d paused=%d z=%d pan=%d,%d records=%u\n",
                 static_cast<unsigned long>(last_diagnostic_ms), is_runtime_alive(*impl), impl->model.focus_point.valid,
                 impl->gesture_pressed, impl->gesture_dragging, impl->drag_preview_active, impl->loader_paused,
                 impl->model.zoom, impl->model.pan_x, impl->model.pan_y, static_cast<unsigned>(impl->tiles.size()));
    }
#endif
    if (!impl || !is_runtime_alive(*impl) || !impl->model.focus_point.valid)
    {
        return;
    }

    tile_loader_maintenance(impl->tile_ctx);
    if (impl->gesture_pressed || impl->gesture_dragging || impl->drag_preview_active)
    {
#if defined(ARDUINO_ARCH_ESP32)
        // Bounded viewport planning and async event application continue while
        // dragging. The UI never performs SD I/O; existing overlays translate.
        const auto focus = transformed_focus(impl->model);
        if (focus.valid)
        {
            calculate_required_tiles(impl->tile_ctx, focus.lat, focus.lon, impl->model.zoom,
                                     impl->model.pan_x, impl->model.pan_y, true);
            tile_loader_step(impl->tile_ctx);
        }
#endif
        return;
    }
    refresh_markers(*impl);

    const uint32_t now_ms = lv_tick_get();
    if (impl->last_loader_active_log_ms == 0 ||
        now_ms - impl->last_loader_active_log_ms >= 5000U)
    {
        impl->last_loader_active_log_ms = now_ms;
        std::printf("[UI][Lifecycle] map tile_loader active root=%p interval_ms=%lu focus=%.6f,%.6f zoom=%d visible=%d data=%d paused=%d\n",
                    impl->widgets.root,
                    static_cast<unsigned long>(impl->loader_interval_ms),
                    impl->model.focus_point.lat,
                    impl->model.focus_point.lon,
                    impl->model.zoom,
                    impl->has_visible_map_data ? 1 : 0,
                    impl->has_map_data ? 1 : 0,
                    impl->loader_paused ? 1 : 0);
    }

    if (!impl->loader_paused)
    {
        tile_loader_step(impl->tile_ctx);
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
        refresh_poi_overlay(*impl, false);
#endif
    }

    uint8_t missing_source = 0;
    if (::take_missing_tile_notice(&missing_source))
    {
        MAP_VIEWPORT_LOG("missing_tiles source=%u label=%s\n",
                         static_cast<unsigned>(missing_source),
                         map_source_label(missing_source));
    }
}

const Widgets& empty_widgets()
{
    static Widgets kEmpty{};
    return kEmpty;
}

void clear_layer_notice(LayerNotice* notice)
{
    if (!notice)
    {
        return;
    }

    notice->has_message = false;
    notice->message[0] = '\0';
    notice->duration_ms = 0;
}

void set_layer_notice(LayerNotice* notice, const char* message, uint32_t duration_ms)
{
    clear_layer_notice(notice);
    if (!notice || !message || message[0] == '\0')
    {
        return;
    }

    notice->has_message = true;
    std::snprintf(notice->message, sizeof(notice->message), "%s", message);
    notice->duration_ms = duration_ms;
}

} // namespace

Runtime::~Runtime()
{
    destroy(*this);
}

Runtime::Runtime(Runtime&& other) noexcept
    : impl_(other.impl_)
{
    other.impl_ = nullptr;
}

Runtime& Runtime::operator=(Runtime&& other) noexcept
{
    if (this != &other)
    {
        destroy(*this);
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}

Widgets create(Runtime& runtime, lv_obj_t* parent, uint32_t loader_interval_ms)
{
    destroy(runtime);

    if (!runtime.impl_)
    {
        runtime.impl_ = new RuntimeImpl();
        runtime.impl_->tiles.reserve(TILE_RECORD_LIMIT);
    }
    RuntimeImpl* impl = runtime.impl_;
    impl->loader_interval_ms = loader_interval_ms;

    impl->widgets.root = lv_obj_create(parent);
    lv_obj_set_size(impl->widgets.root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(impl->widgets.root, 0, 0);
    make_plain(impl->widgets.root);
#ifdef LV_OBJ_FLAG_CLIP_CHILDREN
    lv_obj_add_flag(impl->widgets.root, LV_OBJ_FLAG_CLIP_CHILDREN);
#endif

    impl->widgets.tile_layer = lv_obj_create(impl->widgets.root);
    lv_obj_set_size(impl->widgets.tile_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(impl->widgets.tile_layer, 0, 0);
    make_plain(impl->widgets.tile_layer);

#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    impl->poi_overlay.create(impl->widgets.root);
#endif
    impl->widgets.overlay_layer = lv_obj_create(impl->widgets.root);
    lv_obj_add_event_cb(impl->widgets.overlay_layer, draw_markers, LV_EVENT_DRAW_MAIN, impl);
    lv_obj_set_size(impl->widgets.overlay_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(impl->widgets.overlay_layer, 0, 0);
    make_plain(impl->widgets.overlay_layer);

    impl->widgets.gesture_surface = lv_obj_create(impl->widgets.root);
    lv_obj_set_size(impl->widgets.gesture_surface, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(impl->widgets.gesture_surface, 0, 0);
    make_plain(impl->widgets.gesture_surface);
    lv_obj_add_flag(impl->widgets.gesture_surface, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(impl->widgets.gesture_surface, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(impl->widgets.gesture_surface, gesture_surface_event_cb, LV_EVENT_ALL, impl);

    init_tile_context(impl->tile_ctx,
                      impl->widgets.tile_layer,
                      &impl->anchor,
                      &impl->tiles,
                      &impl->render_queue,
                      &impl->has_map_data,
                      &impl->has_visible_map_data);

    impl->loader_timer = lv_timer_create(loader_timer_cb, loader_interval_ms, impl);
#if defined(ARDUINO_ARCH_ESP32)
    impl->completion_timer = lv_timer_create(completion_timer_cb, 30, impl);
#endif
    impl->loader_interval_ms = loader_interval_ms;
    impl->alive = true;
#if defined(TRAIL_MATE_LINUX_APRS)
    impl->aprs_layer = std::make_unique<::ui::aprs_runtime::MapLayer>(impl->widgets.root, impl,
                                                                      [](void* context, double latitude, double longitude, lv_point_t& point)
                                                                      { return project_geo_point(*static_cast<RuntimeImpl*>(context), {true, latitude, longitude}, point); });
#endif
    std::printf("[UI][Lifecycle] map runtime create root=%p tile=%p loader=%p interval_ms=%lu\n",
                impl->widgets.root,
                impl->widgets.tile_layer,
                impl->loader_timer,
                static_cast<unsigned long>(loader_interval_ms));

    MAP_VIEWPORT_LOG("create root=%p tile=%p overlay=%p loader_timer=%p interval=%u\n",
                     impl->widgets.root,
                     impl->widgets.tile_layer,
                     impl->widgets.overlay_layer,
                     impl->loader_timer,
                     static_cast<unsigned>(loader_interval_ms));
    return impl->widgets;
}

void destroy(Runtime& runtime)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl)
    {
        return;
    }
    // LVGL deletion can synchronously dispatch callbacks into the same owner.
    runtime.impl_ = nullptr;

    MAP_VIEWPORT_LOG("destroy begin root=%p timer=%p alive=%d\n",
                     impl->widgets.root,
                     impl->loader_timer,
                     impl->alive ? 1 : 0);
    std::printf("[UI][Lifecycle] map runtime destroy root=%p loader=%p alive=%d visible=%d data=%d\n",
                impl->widgets.root,
                impl->loader_timer,
                impl->alive ? 1 : 0,
                impl->has_visible_map_data ? 1 : 0,
                impl->has_map_data ? 1 : 0);
    impl->alive = false;
#if defined(TRAIL_MATE_LINUX_APRS)
    impl->aprs_layer.reset();
#endif

#if defined(ARDUINO_ARCH_ESP32)
    if (impl->completion_timer)
    {
        lv_timer_del(impl->completion_timer);
        impl->completion_timer = nullptr;
    }
#endif

    if (impl->loader_timer)
    {
        lv_timer_del(impl->loader_timer);
        impl->loader_timer = nullptr;
    }

    cleanup_tiles(impl->tile_ctx);
    release_tile_context(impl->tile_ctx);

    if (impl->widgets.root && lv_obj_is_valid(impl->widgets.root))
    {
        lv_obj_del(impl->widgets.root);
    }

    if (impl->markers)
    {
        impl->markers->~MarkerSession();
        impl->marker_binding->release(impl->markers);
    }
    delete impl;
    MAP_VIEWPORT_LOG("destroy end\n");
}

const Widgets& widgets(const Runtime& runtime)
{
    const RuntimeImpl* impl = runtime.impl_;
    return impl ? impl->widgets : empty_widgets();
}

void set_size(Runtime& runtime, lv_coord_t width, lv_coord_t height)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl || !impl->alive) return;
    if (!impl->widgets.root)
    {
        return;
    }

    lv_obj_set_size(impl->widgets.root, width, height);
    lv_obj_set_size(impl->widgets.tile_layer, width, height);
    lv_obj_set_size(impl->widgets.overlay_layer, width, height);
    lv_obj_set_size(impl->widgets.gesture_surface, width, height);
    MAP_VIEWPORT_LOG("set_size root=%p size=%dx%d\n",
                     impl->widgets.root,
                     static_cast<int>(width),
                     static_cast<int>(height));
}

void apply_model(Runtime& runtime, const Model& model)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl || !impl->alive) return;
    impl->drag_preview_active = false;
    MAP_DIAG("[MAPD][commit-view] t=%lu focus=%.7f,%.7f z=%d pan=%d,%d source=%u\n",
             static_cast<unsigned long>(lv_tick_get()), model.focus_point.lat, model.focus_point.lon,
             model.zoom, model.pan_x, model.pan_y, static_cast<unsigned>(model.map_source));
    impl->model = model;
    impl->model.map_source = sanitize_map_source(impl->model.map_source);
    MAP_VIEWPORT_LOG("apply_model focus_valid=%d lat=%.7f lon=%.7f zoom=%d pan=%d,%d src=%u contour=%d coord=%u\n",
                     impl->model.focus_point.valid ? 1 : 0,
                     impl->model.focus_point.lat,
                     impl->model.focus_point.lon,
                     impl->model.zoom,
                     impl->model.pan_x,
                     impl->model.pan_y,
                     static_cast<unsigned>(impl->model.map_source),
                     impl->model.contour_enabled ? 1 : 0,
                     static_cast<unsigned>(impl->model.coord_system));
    refresh_tiles(*impl, "apply_model", true);
    render_overlay(*impl);
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    refresh_poi_overlay(*impl, true);
#endif
}

void apply_model_lightweight(Runtime& runtime, const Model& model)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl || !impl->alive) return;
    const int dx = model.pan_x - impl->model.pan_x;
    const int dy = model.pan_y - impl->model.pan_y;
    if (!impl->drag_preview_active)
        MAP_DIAG("[MAPD][preview-begin] t=%lu z=%d pan=%d,%d\n",
                 static_cast<unsigned long>(lv_tick_get()), model.zoom, model.pan_x, model.pan_y);
    impl->model = model;
    impl->model.map_source = sanitize_map_source(impl->model.map_source);
    MAP_VIEWPORT_LOG("apply_model_lightweight focus_valid=%d lat=%.7f lon=%.7f zoom=%d pan=%d,%d src=%u contour=%d coord=%u\n",
                     impl->model.focus_point.valid ? 1 : 0,
                     impl->model.focus_point.lat,
                     impl->model.focus_point.lon,
                     impl->model.zoom,
                     impl->model.pan_x,
                     impl->model.pan_y,
                     static_cast<unsigned>(impl->model.map_source),
                     impl->model.contour_enabled ? 1 : 0,
                     static_cast<unsigned>(impl->model.coord_system));
    translate_loaded_tiles(*impl, dx, dy);
    translate_children(impl->widgets.overlay_layer, dx, dy);
    impl->marker_drag_dx += dx;
    impl->marker_drag_dy += dy;
    if (impl->markers) lv_obj_invalidate(impl->widgets.overlay_layer);
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    impl->poi_overlay.translate(dx, dy);
#endif
    impl->drag_preview_active = true;
}

void set_marker_binding(Runtime& runtime, const ui::map::MapMarkerBinding* binding)
{
    auto* impl = runtime.impl_;
    if (!impl || !is_runtime_alive(*impl) || impl->marker_binding == binding) return;
    if (impl->markers)
    {
        impl->markers->~MarkerSession();
        impl->marker_binding->release(impl->markers);
        impl->markers = nullptr;
    }
    lv_obj_remove_event_cb(impl->widgets.overlay_layer, draw_markers);
    impl->marker_binding = binding;
    impl->marker_retry_at = 0;
    lv_obj_add_event_cb(impl->widgets.overlay_layer, draw_markers, LV_EVENT_DRAW_MAIN, impl);
    if (binding)
    {
        refresh_markers(*impl);
    }
    lv_obj_invalidate(impl->widgets.overlay_layer);
}

void apply_overlay(Runtime& runtime, const ui::map::MapOverlaySnapshot& overlay)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl || !impl->alive) return;
    impl->overlay = overlay;
    render_overlay(*impl);
}

void clear(Runtime& runtime)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl)
    {
        return;
    }

    impl->model.focus_point = GeoPoint{};
    // The 32-item overlay belongs to the viewport, never stage a copy on the UI stack.
    impl->overlay.~MapOverlaySnapshot();
    new (&impl->overlay) ui::map::MapOverlaySnapshot{};
    clear_overlay_layer(*impl);
#if defined(TRAIL_MATE_MAP_POI_AVAILABLE)
    impl->poi_overlay.clear();
    impl->annotation_frame.clear();
#endif
    cleanup_tiles(impl->tile_ctx);
    impl->anchor.valid = false;
    impl->drag_preview_active = false;
    reset_gesture_state(*impl);
    MAP_VIEWPORT_LOG("clear root=%p\n", impl->widgets.root);
}

bool project_point(const Runtime& runtime, const GeoPoint& point, lv_point_t& out_screen_point)
{
    const RuntimeImpl* impl = runtime.impl_;
    return impl != nullptr && project_geo_point(*impl, point, out_screen_point);
}

bool screen_center(const Runtime& runtime, GeoPoint& out_center)
{
    out_center = GeoPoint{};
    const RuntimeImpl* impl = runtime.impl_;
    if (!impl || !is_runtime_alive(*impl) || !impl->anchor.valid)
    {
        return false;
    }

    double lat = 0.0;
    double lon = 0.0;
    if (!screen_center_from_model_pan(*impl, lat, lon))
    {
        return false;
    }
    if (!std::isfinite(lat) || !std::isfinite(lon))
    {
        return false;
    }

    out_center.valid = true;
    out_center.lat = lat;
    out_center.lon = lon;
    return true;
}

bool preview_project_point(lv_obj_t* viewport_root, const Model& model, const GeoPoint& point, lv_point_t& out_screen_point)
{
    if (!viewport_root || !lv_obj_is_valid(viewport_root) || !model.focus_point.valid || !point.valid)
    {
        return false;
    }

    GeoPoint transformed_focus{};
    GeoPoint transformed_point{};
    if (!transform_geo_point(model.focus_point, model.coord_system, transformed_focus) || !transformed_focus.valid)
    {
        return false;
    }
    if (!transform_geo_point(point, model.coord_system, transformed_point) || !transformed_point.valid)
    {
        return false;
    }

    MapAnchor anchor{};
    TileContext ctx{};
    ctx.map_container = viewport_root;
    ctx.anchor = &anchor;
    update_map_anchor(ctx,
                      transformed_focus.lat,
                      transformed_focus.lon,
                      model.zoom,
                      model.pan_x,
                      model.pan_y,
                      true);
    if (!anchor.valid)
    {
        return false;
    }

    int screen_x = 0;
    int screen_y = 0;
    if (!gps_screen_pos(ctx, transformed_point.lat, transformed_point.lon, screen_x, screen_y))
    {
        return false;
    }

    out_screen_point.x = static_cast<lv_coord_t>(screen_x);
    out_screen_point.y = static_cast<lv_coord_t>(screen_y);
    return true;
}

bool focus_tile_available(const Model& model)
{
    if (!model.focus_point.valid)
    {
        return false;
    }

    GeoPoint transformed{};
    if (!transform_geo_point(model.focus_point, model.coord_system, transformed) || !transformed.valid)
    {
        return false;
    }

    int tile_x = 0;
    int tile_y = 0;
    latLngToTile(transformed.lat, transformed.lon, model.zoom, tile_x, tile_y);
    normalize_tile(model.zoom, tile_x, tile_y);

    return base_tile_available(model.zoom,
                               tile_x,
                               tile_y,
                               sanitize_map_source(model.map_source));
}

Status status(const Runtime& runtime)
{
    Status out{};
    const RuntimeImpl* impl = runtime.impl_;
    if (!impl)
    {
        return out;
    }

    out.alive = impl->alive;
    out.has_focus = impl->model.focus_point.valid;
    out.anchor_valid = impl->anchor.valid;
    out.has_map_data = impl->has_map_data;
    out.has_visible_map_data = impl->has_visible_map_data;
    out.zoom = impl->model.zoom;
    out.pan_x = impl->model.pan_x;
    out.pan_y = impl->model.pan_y;
    return out;
}

bool take_missing_tile_notice(Runtime& runtime, uint8_t* out_map_source)
{
    (void)runtime;
    return ::take_missing_tile_notice(out_map_source);
}

void set_loader_paused(Runtime& runtime, bool paused)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl || impl->loader_paused == paused)
    {
        return;
    }

    impl->loader_paused = paused;
    MAP_VIEWPORT_LOG("loader_paused root=%p paused=%d\n",
                     impl->widgets.root,
                     paused ? 1 : 0);
}

void set_gesture_enabled(Runtime& runtime, bool enabled)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl)
    {
        return;
    }

    impl->gesture_enabled = enabled;
    update_gesture_surface_visibility(*impl);
}

void set_gesture_callback(Runtime& runtime, GestureCallback callback, void* user_data)
{
    RuntimeImpl* impl = runtime.impl_;
    if (!impl)
    {
        return;
    }

    impl->gesture_callback = callback;
    impl->gesture_user_data = user_data;
    update_gesture_surface_visibility(*impl);
}

bool transform_geo_point(const GeoPoint& point, uint8_t coord_system, GeoPoint& out_point)
{
    out_point = {};
    if (!point.valid)
    {
        return false;
    }

    out_point.valid = ::ui::map_geo::transform(point.lat, point.lon, coord_system, out_point.lat, out_point.lon);
    return out_point.valid;
}

LayerState current_layer_state()
{
    auto state = ::ui::presentation_sources::readMapLayers();
    state.map_source = sanitize_map_source(state.map_source);
    return state;
}

const char* layer_map_source_label_key(uint8_t map_source)
{
    return map_source_label(sanitize_map_source(map_source));
}

const char* layer_contour_status_key(bool contour_enabled)
{
    return contour_enabled ? "Contour: ON" : "Contour: OFF";
}

std::string layer_base_summary_text(uint8_t map_source)
{
    return ::ui::i18n::format("Base: %s",
                              ::ui::i18n::tr(layer_map_source_label_key(map_source)));
}

bool set_layer_map_source(uint8_t map_source, LayerNotice* out_notice)
{
    clear_layer_notice(out_notice);

    const auto layers = current_layer_state();
    const uint8_t previous = layers.map_source;
    const uint8_t normalized = sanitize_map_source(map_source);
    const bool changed = previous != normalized;

    MAP_VIEWPORT_LOG("set_layer_map_source from=%u to=%u contour=%d changed=%d\n",
                     static_cast<unsigned>(previous),
                     static_cast<unsigned>(normalized),
                     layers.contour_enabled ? 1 : 0,
                     changed ? 1 : 0);

    if (changed)
    {
        using namespace ::ui::presentation_sources;
        if (!setMapLayer(MapLayerField::Source, normalized).ok) return false;
    }

    if (!platform::ui::device::sd_ready())
    {
        set_layer_notice(out_notice, ::ui::i18n::tr("No SD Card"), 1200);
    }
    else if (!map_source_directory_available(normalized))
    {
        const std::string message = ::ui::i18n::format(
            "%s layer missing",
            ::ui::i18n::tr(layer_map_source_label_key(normalized)));
        set_layer_notice(out_notice, message.c_str(), 1600);
    }

    return changed;
}

bool toggle_layer_contour(LayerNotice* out_notice)
{
    clear_layer_notice(out_notice);

    const auto layers = current_layer_state();
    const bool previous = layers.contour_enabled;
    const bool enabled = !previous;

    MAP_VIEWPORT_LOG("toggle_layer_contour from=%d to=%d src=%u\n",
                     previous ? 1 : 0,
                     enabled ? 1 : 0,
                     static_cast<unsigned>(layers.map_source));

    using namespace ::ui::presentation_sources;
    if (!setMapLayer(MapLayerField::Contour, enabled).ok) return false;

    if (enabled)
    {
        if (!platform::ui::device::sd_ready())
        {
            set_layer_notice(out_notice, ::ui::i18n::tr("No SD Card"), 1200);
        }
        else if (!contour_directory_available())
        {
            set_layer_notice(out_notice, ::ui::i18n::tr("Contour data missing"), 1600);
        }
    }

    return true;
}

} // namespace ui::widgets::map
