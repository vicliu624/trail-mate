#include "../../../modules/ui_shared/src/ui/screens/gps/gps_page_runtime.cpp"
#include <cassert>

extern "C" void native_preview_gps_fix(int valid);

namespace
{
::ui::map::MapViewport initial_view{};
int initial_zoom = 0;

lv_point_t control_center(lv_obj_t* obj)
{
    assert(obj && lv_obj_is_visible(obj) && lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE));
    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    const lv_point_t center{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
    assert(lv_obj_hit_test(obj, &center));
    return center;
}
} // namespace

// Supply only route data. Both layers must be opened by real input.
void populate_route_detail()
{
    assert(s_projection == Projection::Map && route_view() != RouteView::Native);
    assert(!s_track_overlay_active && s_route_images.empty() && s_route_asset_id.empty());
    s_track_overlay_active = true;
    s_track_overlay_kind = TrackOverlayFileKind::Route;
    s_track_elevation_metrics.altitude_count = 7;
    s_track_elevation_metrics.min_altitude_m = 812;
    s_track_elevation_metrics.max_altitude_m = 875;
    s_track_elevation_metrics.ascent_m = 98;
    s_track_elevation_metrics.descent_m = 68;
    for (double altitude : {812., 832., 824., 865., 838., 875., 842.})
        assert(s_route_elevation_samples.push_back({altitude, s_route_elevation_samples.size() * 100.0, true}));
    // Exercise the real unsaved-image path without supplying storage or a URL.
    assert(s_route_images.push_back(RouteImagePoint{}));
    assert(s_route_images.push_back(RouteImagePoint{}));
    initial_view = map_workspace_model().viewport();
    initial_zoom = current_map_zoom();
    assert(!s_map_pan_x && !s_map_pan_y);
    request_refresh_view();
}

lv_point_t route_switch_position(int layer)
{
    assert(layer == 1 || layer == 2);
    auto* bar = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_map_viewport));
    assert(bar && lv_obj_is_visible(bar));
    return control_center(lv_obj_get_child(bar, layer - 1));
}

int route_detail_state()
{
    assert(s_projection == Projection::Map && s_map_viewport && !s_map_pan_x && !s_map_pan_y);
    const auto viewport = map_workspace_model().viewport();
    assert(viewport.center_lat == initial_view.center_lat && viewport.center_lon == initial_view.center_lon);
    assert(viewport.zoom == initial_view.zoom && current_map_zoom() == initial_zoom);
    const bool profile = lv_obj_is_visible(s_route_elevation_profile.panel);
    const bool images = s_route_image_strip.root && lv_obj_is_visible(s_route_image_strip.root);
    assert(profile == s_route_elevation_profile_visible && images == s_route_image_strip_visible);
    auto* bar = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_map_viewport));
    assert(bar && lv_obj_is_visible(bar));
    assert(lv_obj_has_state(lv_obj_get_child(bar, 0), LV_STATE_CHECKED) == profile);
    assert(lv_obj_has_state(lv_obj_get_child(bar, 1), LV_STATE_CHECKED) == images);
    return (profile ? 1 : 0) | (images ? 2 : 0);
}

int gps_status_state()
{
    assert(s_projection == Projection::GpsStatus && s_gps_status_label && lv_obj_is_visible(s_gps_status_label));
    assert(lv_group_get_focused(app_g) == gps_panel());
    const int current = gps_selection();
    int index = 0;
    for (auto* value : {s_gps_coord_label, s_gps_sat_label, s_gps_alt_label,
                        s_gps_motion_label, s_gps_time_label, s_gps_diag_label})
    {
        ++index;
        const bool visible = gps_view() == GpsView::Console || index == 5 ||
                             (index <= 2 ? gps_view() == GpsView::Inspect || current == index
                                         : current == (index == 6 ? 2 : 1));
        assert(lv_obj_is_visible(value) == visible);
        assert(lv_obj_has_state(lv_obj_get_parent(value), LV_STATE_CHECKED) == (index == current));
    }
    return current;
}

lv_point_t gps_instrument_position(int index)
{
    assert(index == 1 || index == 2);
    return control_center(lv_obj_get_parent(index == 1 ? s_gps_coord_label : s_gps_sat_label));
}

void gps_status_fix(bool valid)
{
    const auto current = gps_status_state();
    native_preview_gps_fix(valid ? 1 : 0);
    refresh_gps_status_view();
    assert(gps_status_state() == current);
    assert(std::strcmp(lv_label_get_text(s_gps_status_label), valid ? "FIX" : "NO FIX") == 0);
    assert(std::strcmp(lv_label_get_text(s_gps_coord_label), valid ? "31.23040, 121.47370" : "--") == 0);
    assert(std::strcmp(lv_label_get_text(s_gps_time_label), valid ? "SYNCED" : "UNSYNCED") == 0);
}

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
