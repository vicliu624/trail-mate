#include "../../../modules/ui_shared/src/ui/screens/gps/gps_page_runtime.cpp"
#include <cassert>

void route_fixture()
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
    assert(lv_obj_is_visible(s_route_elevation_profile.panel) && lv_obj_is_visible(s_route_image_strip.root));
}
