// Mount a tiny in-memory route in the production map view. Avoid GPX file,
// thumbnail and tile I/O while testing the same view refresh as a user toggle.
#include "../../modules/ui_shared/src/ui/screens/gps/gps_page_runtime.cpp"
#include <cassert>

void check_route_controls(bool reverse, int gap)
{
    s_track_overlay_active = true;
    s_track_overlay_kind = TrackOverlayFileKind::Route;
    s_track_elevation_metrics.altitude_count = 2;
    s_track_elevation_metrics.min_altitude_m = 10;
    s_track_elevation_metrics.max_altitude_m = 20;
    assert(s_route_elevation_samples.push_back({10, 0, true}));
    assert(s_route_elevation_samples.push_back({20, 100, true}));
    assert(s_route_images.push_back(RouteImagePoint{}));
    s_route_image_strip_visible = s_route_elevation_profile_visible = true;
    sync_route_elevation_profile();
    sync_map_route_image_strip();
    lv_obj_update_layout(s_map_viewport);
    auto* elevation = s_route_elevation_profile.panel;
    auto* images = s_route_image_strip.root;
    assert(lv_obj_is_visible(elevation) && lv_obj_is_visible(images));
    if (!::ui::skin::layout(::ui::skin::Route::RouteDetail).native())
    {
        const auto* first = reverse ? images : elevation;
        const auto* second = reverse ? elevation : images;
        assert(lv_obj_get_y(first) + lv_obj_get_height(first) + gap == lv_obj_get_y(second));
        assert(lv_obj_get_y(second) + lv_obj_get_height(second) <= lv_obj_get_y(s_map_control_bar));
    }
    s_route_image_strip_visible = s_route_elevation_profile_visible = false;
    sync_route_elevation_profile();
    sync_map_route_image_strip();
    assert(!lv_obj_is_visible(images) && !lv_obj_is_visible(elevation));
}
