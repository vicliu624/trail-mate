#include "ui/screens/gps/gps_page_runtime.h"
#include "ui/screens/geocaching/geocaching_page_shell.h"
#include "ui/support/deferred_ui_call.h"
#include "ui/ux_build_config.h"

using Host = gps::ui::shell::Host;
using Projection = gps::ui::shell::Projection;

#include "gps/domain/gps_diagnostics.h"
#include "gps/gpx/attribute_reader.h"
#include "gps/kml/image_sources.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/navigation_runtime.h"
#include "platform/ui/route_storage.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "platform/ui/tracker_runtime.h"
#include "sys/clock.h"
#include "track_sharing/installed_package_path.h"
#include "ui/app_runtime.h"
#include "ui/components/bottom_bar.h"
#include "ui/components/dialog_frame.h"
#include "ui/components/map_poi_search.h"
#include "ui/formatters.h"
#include "ui/input/cardputer_softkeys.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/presentation_sources/communication_overlays.h"
#include "ui/presentation_sources/runtime_gps_status_source.h"
#include "ui/presentation_sources/runtime_map_workspace_source.h"
#include "ui/presentation_sources/runtime_peer_source.h"
#include "ui/presentation_sources/runtime_position_settings.h"
#include "ui/presentation_sources/team_map_overlay_source.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/gps/gps_constants.h"
#include "ui/support/kml_navigation_match.h"
#include "ui/support/kml_route_projection.h"
#include "ui/support/lvgl_fs_utils.h"
#include "ui/support/native_navigation_controls.h"
#include "ui/support/native_navigation_session.h"
#include "ui/support/route_following_session.h"
#include "ui/support/route_image_kml_reader.h"
#include "ui/support/route_image_memory.h"
#include "ui/support/route_image_source_state.h"
#include "ui/support/route_segment_sampling.h"
#include "ui/support/tmroute_map.h"
#include "ui/team_presentation/team_member_label.h"
#include "ui/theme/design_style.h"
#include "ui/theme/layout.h"
#include "ui/ui_common.h"
#include "ui/widgets/map/map_viewport.h"
#include "ui/widgets/route_elevation_profile.h"
#include "ui/widgets/route_image_operation_presenter.h"
#include "ui/widgets/route_image_strip.h"
#include "ui/widgets/top_bar.h"
#include "ui_gps_runtime/gps_page_runtime_pump.h"
#include "ui_map_runtime/map_geo_coordinates.h"
#include "ui_map_runtime/map_overlay_snapshot_source.h"
#include "ui_presentation/geocaching/local_map_overlay.h"
#include "ui_presentation/gps/gps_status_model.h"
#include "ui_presentation/map/map_location_request.h"
#include "ui_presentation/map/map_overlay_snapshot.h"
#include "ui_presentation/map/map_target_request.h"
#include "ui_presentation/map/map_workspace_model.h"
#include "ui_presentation/position/position_policy.h"

#include "ui/menu/dashboard/dashboard_style.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#if !defined(LV_FONT_MONTSERRAT_10) || !LV_FONT_MONTSERRAT_10
#define lv_font_montserrat_10 lv_font_montserrat_12
#endif

#if !defined(LV_FONT_MONTSERRAT_12) || !LV_FONT_MONTSERRAT_12
#define lv_font_montserrat_12 lv_font_montserrat_14
#endif

#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#endif

bool isGPSLoadingTiles()
{
    return false;
}

void show_toast(const char* message, uint32_t duration_ms)
{
    ::ui::feedback::show_notice(message ? message : "", duration_ms);
}

namespace
{

constexpr int kCardputerZeroMapDefaultZoom = gps_ui::kDefaultZoom;
constexpr lv_coord_t kMapControlBarHeight = ::ui::components::bottom_bar::kHeight;
constexpr lv_coord_t kMapControlButtonHeight = ::ui::components::bottom_bar::kButtonHeight;
constexpr lv_coord_t kMapControlButtonSmallWidth = 26;
constexpr lv_coord_t kMapControlButtonMediumWidth = 36;
constexpr lv_coord_t kMapControlButtonWideWidth = 44;
constexpr lv_coord_t kMapControlButtonContourWidth = 36;
constexpr lv_coord_t kMapSideRailWidth = 72;
constexpr lv_coord_t kMapAltitudePanelHeight = 18;
constexpr lv_coord_t kMapAltitudePanelWidth = 82;
constexpr lv_coord_t kRouteElevationPanelHeight = 54;
constexpr lv_coord_t kRouteElevationPanelInset = 4;
constexpr double kEarthRadiusM = 6371000.0;
constexpr double kRouteDeviationThresholdM = 10.0;
constexpr double kRouteDeviationClearThresholdM = 7.0;
constexpr std::uint32_t kLvglFunctionKeyF1 = 0x110001U;
constexpr std::uint32_t kInvalidMemberId = 0xFFFFFFFFU;
constexpr std::size_t kMaxTrackOverlayPoints = 96;
constexpr std::size_t kTrackFileReadBufferBytes = 256;
constexpr std::size_t kMaxTrackFileLineBytes = 2048;
constexpr std::size_t kMaxRouteImagePoints = 64;
constexpr int kDefaultTrackerZoom = 16;

struct TrackOverlayPoint
{
    double lat = 0.0;
    double lon = 0.0;
    double altitude_m = 0.0;
    bool has_altitude = false;
    bool break_before = false;
};
static_assert(sizeof(TrackOverlayPoint) <= 32, "Route segment flag uses existing point padding");
using TrackPointBuffer = ::ui::support::RouteImageVector<TrackOverlayPoint, kMaxTrackOverlayPoints>;
using ElevationSampleBuffer = ::ui::support::RouteImageVector<::ui::widgets::route_elevation_profile::Sample, kMaxTrackOverlayPoints>;

struct TrackElevationMetrics
{
    std::size_t altitude_count = 0;
    double min_altitude_m = 0.0;
    double max_altitude_m = 0.0;
    double ascent_m = 0.0;
    double descent_m = 0.0;
    double previous_altitude_m = 0.0;
    bool has_previous_altitude = false;
};

struct RouteImagePoint
{
    uint8_t source_hash[32]{};
    bool source_hash_valid = false;
    double lat = 0.0;
    double lon = 0.0;
    bool has_position = false;
    bool downloaded = false;
    bool preview_ready = false;
    bool view_ready = false;
    std::string local_path{};
    std::string preview_path{};
    std::string view_path{};
};

enum class TrackOverlayFileKind : uint8_t
{
    Track,
    Route,
};

enum class MapControlAction : uint8_t
{
    ZoomOut = 0,
    ZoomIn,
    Center,
    Layer,
    Contour,
    Tracker,
    Help,
    Route,
    TeamMember,
    PickLocation,
    CancelLocation,
    Search,
    Menu,
    Navigation,
    Team,
    LayerBack,
    LayerOsm,
    LayerTerrain,
    LayerSatellite,
    Tools,
};

enum class MapTools : uint8_t
{
    Default,
    Floating,
    Palette,
    Rail,
};

const Host* s_host = nullptr;
::ui::map::MapLocationRequest* s_location_request = nullptr;
::ui::map::MapTargetRequest* s_target_request = nullptr;
lv_obj_t* s_map_pick_btn = nullptr;
lv_obj_t* s_map_cancel_btn = nullptr;
lv_obj_t* s_root = nullptr;
lv_timer_t* s_timer = nullptr;
::ui::widgets::TopBar s_top_bar;
::ui::widgets::map::Runtime s_map_runtime;
::ui::presentation_sources::CommunicationOverlays<::ui::presentation_sources::ProductCommunication> s_network_layers;
lv_obj_t* s_map_viewport = nullptr;
int s_map_zoom = kCardputerZeroMapDefaultZoom;
int s_map_pan_x = 0;
int s_map_pan_y = 0;
bool s_map_view_initialized = false;
bool s_search_center_valid = false;
int32_t s_search_target_latitude_e7 = 0;
int32_t s_search_target_longitude_e7 = 0;
bool s_map_info_visible = true;
::ui::map::MapOverlaySnapshot* s_overlay_snapshot = nullptr;
const ::gps::ui::runtime::MapTarget* s_map_target = nullptr;
Projection s_projection = Projection::Map;
bool s_gps_power_lease_active = false;
lv_obj_t* s_gps_status_label = nullptr;
lv_obj_t* s_gps_coord_label = nullptr;
lv_obj_t* s_gps_sat_label = nullptr;
lv_obj_t* s_gps_alt_label = nullptr;
lv_obj_t* s_gps_motion_label = nullptr;
lv_obj_t* s_gps_time_label = nullptr;
lv_obj_t* s_gps_diag_label = nullptr;
lv_obj_t* s_map_control_bar = nullptr;
lv_obj_t* s_map_zoom_label = nullptr;
lv_obj_t* s_map_zoom_out_btn = nullptr;
lv_obj_t* s_map_zoom_in_btn = nullptr;
lv_obj_t* s_map_center_btn = nullptr;
lv_obj_t* s_map_search_btn = nullptr;
lv_obj_t* s_map_layer_btn = nullptr;
lv_obj_t* s_map_contour_btn = nullptr;
lv_obj_t* s_map_help_btn = nullptr;
lv_obj_t* s_map_tracker_btn = nullptr;
lv_obj_t* s_map_menu_btn = nullptr;
lv_obj_t* s_map_menu = nullptr;
::ui::components::bottom_bar::Menu s_map_popup{};
lv_obj_t* s_map_navigation_btn = nullptr;
bool s_select_navigation = false;
bool s_team_panel_visible = false;
bool s_layer_menu_visible = false;
lv_obj_t* s_map_team_btn = nullptr;
lv_obj_t* s_map_altitude_panel = nullptr;
lv_obj_t* s_map_altitude_label = nullptr;
::ui::widgets::route_elevation_profile::Widget s_route_elevation_profile;
::ui::widgets::route_image_strip::Widget s_route_image_strip;
lv_obj_t* s_map_notice_panel = nullptr;
lv_obj_t* s_map_notice_label = nullptr;
lv_obj_t* s_map_context_rail = nullptr;
lv_obj_t* s_map_route_btn = nullptr;
lv_obj_t* s_map_help_modal = nullptr;
lv_obj_t* s_map_help_previous_focus = nullptr;
lv_obj_t* s_tracker_modal = nullptr;
bool s_map_drag_active = false;
bool s_map_tile_loader_paused = false;
uint8_t s_map_context_mask = 0xFF;
char s_map_notice_text[64]{};
uint32_t s_map_notice_until_ms = 0;
int s_map_drag_start_pan_x = 0;
int s_map_drag_start_pan_y = 0;
TrackPointBuffer s_track_points;
::ui::support::RouteImageVector<RouteImagePoint> s_route_images;
std::vector<::ui::widgets::route_image_strip::Item> s_route_image_strip_items;
ElevationSampleBuffer s_route_elevation_samples;
ElevationSampleBuffer s_route_elevation_work_samples;
TrackElevationMetrics s_track_elevation_metrics;
std::vector<std::string> s_track_modal_names;
std::string s_track_file;
std::string s_route_asset_id;
bool s_track_overlay_active = false;
TrackOverlayFileKind s_track_overlay_kind = TrackOverlayFileKind::Track;
bool s_route_elevation_profile_visible = false;
bool s_route_image_strip_visible = false;
bool s_route_image_saved_state_known = false;
bool s_route_image_cache_state_known = false;
bool s_route_image_cache_build_running = false;
::ui::support::RouteFollowingSession s_route_following;
::ui::support::KmlNavigationMatch* s_route_navigation = nullptr;
::ui::support::TmRouteMap* s_native_route = nullptr;
::ui::support::TmRouteMap* s_native_candidate = nullptr;
::ui::support::NativeNavigationSession* s_native_session = nullptr;
std::string s_native_candidate_path;
uint32_t s_native_candidate_started = 0;
::ui::support::NativeNavigationControls s_native_controls;
bool s_native_center_pending = false;
std::size_t s_route_selected_image = 0;
uint32_t s_route_image_strip_items_hash = 0;
std::vector<lv_obj_t*> s_member_buttons;
std::vector<uint32_t> s_member_button_ids;
uint32_t s_member_list_hash = 0;
uint32_t s_selected_member_id = kInvalidMemberId;
uint32_t s_member_panel_last_ms = 0;

void refresh_view();
void root_key_event_cb(lv_event_t* e);
void open_map_help_modal();
::ui::support::DeferredUiCall<open_map_help_modal> s_map_help_open;
::ui::support::DeferredUiCall<refresh_view> s_map_refresh;
void open_tracker_modal(bool navigation = false);
void open_map_management(MapControlAction action);
void close_map_menu();
void open_map_menu(bool team = false, bool layers = false);
void refresh_map_menu_labels();
void on_map_control_clicked(lv_event_t* event);
void add_map_controls_to_group(lv_group_t* group);
void request_refresh_view();
void consume_key_event(lv_event_t* e);
void sync_map_tile_loader_pause();
void sync_map_chrome_visibility();
void rebuild_map_control_group();
bool load_map_track_file_impl(const char* path, bool show_fail_toast);
void clear_map_track_overlay();

void clear_native_session()
{
    ::ui::support::RouteUiMemory::destroy(s_native_candidate);
    ::ui::support::RouteUiMemory::destroy(s_native_session);
    s_native_candidate_path.clear();
}

void sync_native_controls()
{
    if (!s_tracker_modal || !s_native_controls.status) return;
    using Session = ::ui::support::NativeNavigationSession;
    ::ui::support::NativeNavigationControls::View view;
    const auto route = ::ui::presentation_sources::readRouteSelection();
    const auto phase = s_native_session ? s_native_session->phase() : Session::Phase::Stopped;
    view.active = route.enabled && s_track_file == route.path;
    view.ready = s_native_route && s_native_route->ready();
    view.session = s_native_session != nullptr;
    view.replanning = phase == Session::Phase::Replanning || phase == Session::Phase::Applying;
    view.failed = phase == Session::Phase::Failed;
    view.arrived = phase == Session::Phase::Arrived;
    view.automatic = !s_native_session || s_native_session->automatic();
    view.storage = platform::ui::device::sd_ready();
    view.planning_supported = ::ui::support::RouteFollowingSession::capabilities(
                                  ::ui::support::RouteFollowingSession::Format::Native, platform::ui::navigation::supported())
                                  .can_replan;
    s_native_controls.update(view, s_track_file.c_str());
}

::ui::map::MapOverlaySnapshot* allocate_overlay_snapshot()
{
#if defined(ESP_PLATFORM)
    void* storage = heap_caps_malloc(sizeof(::ui::map::MapOverlaySnapshot),
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void* storage = std::malloc(sizeof(::ui::map::MapOverlaySnapshot));
#endif
    if (!storage)
    {
        return nullptr;
    }
    return new (storage)::ui::map::MapOverlaySnapshot{};
}

bool ensure_overlay_snapshot()
{
    if (s_overlay_snapshot)
    {
        return true;
    }

    s_overlay_snapshot = allocate_overlay_snapshot();
    if (!s_overlay_snapshot)
    {
        std::printf("[GPS][MAP] enter denied reason=psram_overlay_alloc bytes=%u\n",
                    static_cast<unsigned>(sizeof(::ui::map::MapOverlaySnapshot)));
        return false;
    }

    std::printf("[GPS][MAP] overlay allocated memory=psram bytes=%u\n",
                static_cast<unsigned>(sizeof(::ui::map::MapOverlaySnapshot)));
    return true;
}

void release_overlay_snapshot()
{
    if (!s_overlay_snapshot)
    {
        return;
    }

    s_overlay_snapshot->~MapOverlaySnapshot();
#if defined(ESP_PLATFORM)
    heap_caps_free(s_overlay_snapshot);
#else
    std::free(s_overlay_snapshot);
#endif
    s_overlay_snapshot = nullptr;
}

void downsample_track_points(TrackPointBuffer& points);
void append_track_point_raw(TrackPointBuffer& out,
                            double lat,
                            double lon,
                            double altitude_m = 0.0,
                            bool has_altitude = false);
void append_track_point(TrackPointBuffer& out,
                        double lat,
                        double lon,
                        double altitude_m = 0.0,
                        bool has_altitude = false);
void build_route_elevation_samples(
    const TrackPointBuffer& points,
    ElevationSampleBuffer& out);
::ui::presentation_sources::TeamMapOverlaySource& team_map_overlay_source();
void apply_map_drag_preview();
lv_obj_t* create_map_control_button(lv_obj_t* parent,
                                    lv_coord_t width,
                                    const char* text,
                                    MapControlAction action);
void sync_map_route_image_strip();
void refresh_route_image_storage_state(bool include_cache_state);

::ui::map::MapWorkspaceModel& map_workspace_model();

void request_exit()
{
    if (s_location_request)
    {
        auto& model = map_workspace_model();
        if (model.locationSelection().state == ::ui::map::MapLocationSelectionState::Selecting &&
            !model.cancelLocationSelection().ok) return;
        s_location_request->result = model.locationSelection();
    }
    if (s_host)
    {
        ::ui::page::request_exit(s_host);
        return;
    }
    ui_request_exit_to_menu();
}

::ui::map::MapWorkspaceModel& map_workspace_model()
{
    static ::ui::presentation_sources::RuntimeMapWorkspaceSource source(
        ::ui::presentation_sources::runtime_gps_status_source(),
        ::ui::presentation_sources::runtime_map_workspace_state(),
        &::team::ui::team_ui_snapshot_store());
    static ::ui::presentation_sources::RuntimeMapActionSink sink(
        ::ui::presentation_sources::runtime_gps_status_source(),
        ::ui::presentation_sources::runtime_map_workspace_state());
    static ::ui::map::MapWorkspaceModel model(source, sink);
    return model;
}

class RuntimeMapOverlayGpsSource final : public ::ui::map_overlay::IMapOverlayGpsSource
{
  public:
    bool currentFix(double& lat, double& lon, bool& valid) const override
    {
        ::ui::gps::GpsStatusSnapshot gps;
        if (!::ui::presentation_sources::runtime_gps_status_source().buildGpsStatusSnapshot(gps))
        {
            return false;
        }

        const auto fix = ::platform::ui::gps::get_data();
        valid = gps.header.valid && gps.receiver_ready && ::ui::position::currentDevice(fix);
        lat = valid ? fix.lat : 0.0;
        lon = valid ? fix.lng : 0.0;
        return true;
    }
};

::ui::map::IMapOverlayPresentationSource& map_overlay_source()
{
    static RuntimeMapOverlayGpsSource gps;
    static ::ui::map_overlay::MapOverlaySnapshotSource source(&gps, &team_map_overlay_source());
    return source;
}

::ui::presentation_sources::TeamMapOverlaySource& team_map_overlay_source()
{
    static ::ui::presentation_sources::TeamMapOverlaySource team(
        ::team::ui::team_ui_snapshot_store());
    return team;
}

uint8_t current_map_zoom()
{
    return static_cast<uint8_t>(
        std::max(::ui::widgets::map::kMinZoom,
                 std::min(s_map_zoom, ::ui::widgets::map::kMaxZoom)));
}

bool has_valid_viewport_center(const ::ui::map::MapViewport& viewport)
{
    return std::isfinite(viewport.center_lat) &&
           std::isfinite(viewport.center_lon) &&
           (s_search_center_valid || s_map_target || viewport.center_lat != 0.0 || viewport.center_lon != 0.0);
}

void sync_workspace_layers_from_renderer()
{
    auto& state = ::ui::presentation_sources::runtime_map_workspace_state();
    const auto layers = ::ui::widgets::map::current_layer_state();
    state.layers.osm = layers.map_source == 0;
    state.layers.terrain = layers.map_source == 1;
    state.layers.satellite = layers.map_source == 2;
    state.layers.contour = layers.contour_enabled;
}

void sync_workspace_viewport_from_renderer()
{
    auto& model = map_workspace_model();
    auto viewport = model.viewport();
    viewport.zoom = current_map_zoom();
    if (has_valid_viewport_center(viewport))
    {
        (void)model.setViewport(viewport);
    }
    (void)model.setActiveTool(::ui::map::MapToolKind::Pan);
}

bool sync_workspace_center_from_screen()
{
    const auto coordinate_system = ::ui::presentation_sources::readMapLayers().coord_system;
    if (coordinate_system != 0 && !s_location_request && !s_target_request && !s_map_target)
    {
        return false;
    }

    ::ui::widgets::map::GeoPoint center{};
    if (!::ui::widgets::map::screen_center(s_map_runtime, center) || !center.valid)
    {
        return false;
    }

    if ((s_location_request || s_target_request || s_map_target) && !::ui::map_geo::inverse(center.lat, center.lon, coordinate_system, center.lat, center.lon))
        return false;

    auto& model = map_workspace_model();
    auto viewport = model.viewport();
    viewport.center_lat = center.lat;
    viewport.center_lon = center.lon;
    viewport.zoom = current_map_zoom();
    return model.setViewport(viewport).ok;
}

bool commit_pending_map_pan_from_screen()
{
    if (s_map_pan_x == 0 && s_map_pan_y == 0)
    {
        return false;
    }

    if (!sync_workspace_center_from_screen())
    {
        return false;
    }

    s_map_pan_x = 0;
    s_map_pan_y = 0;
    sync_workspace_viewport_from_renderer();
    return true;
}

::ui::widgets::map::Model build_map_model(
    const ::ui::map::MapWorkspaceSnapshot& snapshot)
{
    ::ui::widgets::map::Model model{};
    const bool has_viewport_center = has_valid_viewport_center(snapshot.viewport) ||
                                     ((s_location_request || s_target_request) && snapshot.viewport.zoom != 0 &&
                                      ::ui::map_geo::valid(snapshot.viewport.center_lat, snapshot.viewport.center_lon));
    model.focus_point.valid = true;
    model.focus_point.lat = has_viewport_center
                                ? snapshot.viewport.center_lat
                                : (snapshot.self.valid ? snapshot.self.lat
                                                       : gps_ui::kDefaultLat);
    model.focus_point.lon = has_viewport_center
                                ? snapshot.viewport.center_lon
                                : (snapshot.self.valid ? snapshot.self.lon
                                                       : gps_ui::kDefaultLng);
    model.zoom = snapshot.viewport.zoom == 0 ? s_map_zoom : snapshot.viewport.zoom;
    model.pan_x = s_map_pan_x;
    model.pan_y = s_map_pan_y;
    const auto layers = ::ui::presentation_sources::readMapLayers();
    model.map_source = layers.map_source;
    model.contour_enabled = snapshot.layers.contour;
    model.coord_system = layers.coord_system;
    return model;
}

const char* diagnostic_label()
{
    const auto diagnostics = ::platform::ui::gps::diagnostics();
    return ::gps::gpsDiagnosticCodeName(diagnostics.code);
}

::ui::gps::GpsStatusModel& gps_status_model()
{
    static ::ui::gps::GpsStatusModel model(
        ::ui::presentation_sources::runtime_gps_status_source());
    return model;
}

void set_compact_label(lv_obj_t* label, const char* text)
{
    if (!label || !lv_obj_is_valid(label))
    {
        return;
    }
    lv_label_set_text(label, text ? text : "");
}

bool format_current_gps_map_title(char* out, size_t out_len)
{
    if (!out || out_len == 0)
    {
        return false;
    }
    out[0] = '\0';

    const auto gps = ::platform::ui::gps::get_data();
    if (!gps.valid || !std::isfinite(gps.lat) || !std::isfinite(gps.lng))
    {
        return false;
    }

    char coord_buf[64]{};
    ui_format_coords(gps.lat,
                     gps.lng,
                     ::ui::presentation_sources::readMapLayers().coord_format,
                     coord_buf,
                     sizeof(coord_buf));
    if (coord_buf[0] == '\0')
    {
        return false;
    }

    std::snprintf(out, out_len, "%s - %.48s", ::ui::i18n::tr("Map"), coord_buf);
    return true;
}

void update_map_top_bar_title()
{
    char title[64]{};
    const bool coordinates = !s_location_request && s_projection == Projection::Map &&
                             format_current_gps_map_title(title, sizeof(title));
    auto* label = s_top_bar.title_label;
    const auto mode = coordinates ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT;
    if (label && lv_obj_is_valid(label) && lv_label_get_long_mode(label) != mode)
    {
        lv_label_set_long_mode(label, mode);
        lv_obj_set_style_anim_duration(label, coordinates ? 12000U : 0U, 0);
    }

    if (s_location_request)
    {
        ::ui::widgets::top_bar_set_title(s_top_bar, ::ui::i18n::tr("Choose on map"));
        return;
    }
    if (s_projection != Projection::Map)
    {
        ::ui::widgets::top_bar_set_title(s_top_bar, ::ui::i18n::tr("GPS"));
        return;
    }

    if (coordinates)
    {
        ::ui::widgets::top_bar_set_title(s_top_bar, title);
        return;
    }

    ::ui::widgets::top_bar_set_title(s_top_bar, ::ui::i18n::tr("Map"));
}

void set_map_notice(const char* text, uint32_t duration_ms)
{
    s_map_notice_text[0] = '\0';
    s_map_notice_until_ms = 0;
    if (!text || text[0] == '\0')
    {
        return;
    }

    size_t bytes = std::min(std::strlen(text), sizeof(s_map_notice_text) - 1);
    while (bytes && (static_cast<uint8_t>(text[bytes]) & 0xc0) == 0x80) --bytes;
    std::memcpy(s_map_notice_text, text, bytes);
    s_map_notice_text[bytes] = '\0';
    s_map_notice_until_ms = sys::millis_now() + duration_ms;
}

const char* compact_map_source_label(uint8_t map_source)
{
    switch (map_source)
    {
    case 1:
        return "Ter";
    case 2:
        return "Sat";
    case 0:
    default:
        return "OSM";
    }
}

void set_button_label(lv_obj_t* btn, const char* text, const char* prefix = "", const char* suffix = "")
{
    if (!btn || !lv_obj_is_valid(btn))
    {
        return;
    }
    auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(btn));
    if (label) lv_label_set_text_fmt(label, "%s%s%s", prefix, text, suffix);
}

void clear_map_controls()
{
    clear_native_session();
    s_map_popup.reset();
    if (s_route_navigation) s_route_navigation->cancel();
    if (s_native_route)
    {
        ::ui::support::RouteUiMemory::destroy(s_native_route);
        s_track_overlay_active = false;
    }
    ::ui::components::map_poi_search::close();
    s_map_search_btn = nullptr;
    s_map_pick_btn = s_map_cancel_btn = nullptr;
    s_map_viewport = nullptr;
    s_map_control_bar = nullptr;
    s_map_zoom_label = nullptr;
    s_map_zoom_out_btn = nullptr;
    s_map_zoom_in_btn = nullptr;
    s_map_center_btn = nullptr;
    s_map_layer_btn = nullptr;
    s_map_contour_btn = nullptr;
    s_map_help_btn = nullptr;
    s_map_tracker_btn = nullptr;
    s_map_menu_btn = s_map_menu = s_map_navigation_btn = nullptr;
    s_select_navigation = false;
    s_team_panel_visible = false;
    s_layer_menu_visible = false;
    s_map_team_btn = nullptr;
    s_map_altitude_panel = nullptr;
    s_map_altitude_label = nullptr;
    ::ui::widgets::route_elevation_profile::reset(s_route_elevation_profile);
    ::ui::widgets::route_image_strip::destroy(s_route_image_strip);
    ::ui::widgets::route_image_strip::reset(s_route_image_strip);
    s_route_elevation_samples.clear();
    s_route_elevation_work_samples.clear();
    s_route_images.clear();
    s_route_image_strip_items.clear();
    s_route_asset_id.clear();
    s_map_notice_panel = nullptr;
    s_map_notice_label = nullptr;
    s_map_context_rail = nullptr;
    s_map_route_btn = nullptr;
    s_map_help_modal = nullptr;
    s_native_controls.reset();
    s_tracker_modal = nullptr;
    s_map_help_previous_focus = nullptr;
    s_map_help_open.cancel();
    s_map_refresh.cancel();
    s_map_drag_active = false;
    s_map_context_mask = 0xFF;
    s_map_notice_text[0] = '\0';
    s_map_notice_until_ms = 0;
    s_route_elevation_profile_visible = false;
    s_route_image_strip_visible = false;
    s_route_image_saved_state_known = false;
    s_route_image_cache_state_known = false;
    s_route_image_cache_build_running = false;
    s_route_following.stop();
    s_route_selected_image = 0;
    s_route_image_strip_items_hash = 0;
    s_member_buttons.clear();
    s_member_button_ids.clear();
    s_member_list_hash = 0;
    s_member_panel_last_ms = 0;
}

void set_hidden(lv_obj_t* obj, bool hidden)
{
    if (!obj || !lv_obj_is_valid(obj))
    {
        return;
    }

    if (hidden)
    {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

bool map_control_visible(lv_obj_t* obj)
{
    return obj && lv_obj_is_valid(obj) && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

MapTools map_tools()
{
    // The picker owns a separate action set and must keep its confirmation row.
    return s_location_request ? MapTools::Default : static_cast<MapTools>(::ui::skin::layout(::ui::skin::Route::Map).interaction());
}

bool map_tools_foldable(MapTools mode)
{
    return mode == MapTools::Floating || mode == MapTools::Palette;
}

bool map_tools_open()
{
    return map_control_visible(s_map_center_btn);
}

bool map_team_visible(bool available)
{
    return available && (map_tools() != MapTools::Palette || map_tools_open());
}

lv_coord_t map_control_bottom_inset()
{
    return map_tools() == MapTools::Floating && s_map_control_bar
               ? lv_obj_get_height(s_map_control_bar) + 4
               : kMapControlBarHeight;
}

lv_coord_t map_control_side_inset()
{
    const auto mode = map_tools();
    return (mode == MapTools::Rail || mode == MapTools::Palette) && s_map_control_bar
               ? lv_obj_get_width(s_map_control_bar) + 4
               : 0;
}

enum class RouteView : uint8_t
{
    Native,
    Inline,
    Atlas,
    Layers
};

RouteView route_view()
{
    return static_cast<RouteView>(::ui::skin::layout(::ui::skin::Route::RouteDetail).interaction());
}

// Leave room for navigation notices and the Route control above the
// detail. A right-hand tool rail does not consume the bottom edge.
constexpr lv_coord_t kDetailTop = 32;
constexpr lv_coord_t kDetailBar = 28;

lv_coord_t detail_bottom(bool reserve_altitude = true)
{
    const auto side = map_control_side_inset();
    const auto bottom = side ? 4 : map_control_bottom_inset() + 4;
    // On narrow faces, stack the altitude readout below the switches.
    if (reserve_altitude && (route_view() == RouteView::Atlas ||
                             lv_obj_get_content_width(s_map_viewport) - side < 224))
        return bottom + kMapAltitudePanelHeight + 2;
    return bottom;
}

lv_coord_t detail_column_width()
{
    // Keep the live map marker and the text just east of it visible.
    return std::min<lv_coord_t>(200, lv_obj_get_content_width(s_map_viewport) / 2 - 10);
}

bool detail_on_top(RouteView mode, bool reverse)
{
    return mode != RouteView::Layers && !reverse;
}

void resize_map_runtime_to_viewport()
{
    if (!s_root || !s_map_viewport || !lv_obj_is_valid(s_map_viewport))
    {
        return;
    }

    lv_obj_update_layout(s_root);
    lv_obj_update_layout(s_map_viewport);
    ::ui::widgets::map::set_size(s_map_runtime,
                                 lv_obj_get_content_width(s_map_viewport),
                                 lv_obj_get_content_height(s_map_viewport));

    const auto& widgets = ::ui::widgets::map::widgets(s_map_runtime);
    if (widgets.root && lv_obj_is_valid(widgets.root))
    {
        lv_obj_align(widgets.root, LV_ALIGN_CENTER, 0, 0);
    }
}

void sync_map_chrome_visibility()
{
    if (s_projection != Projection::Map)
    {
        return;
    }

    const bool show_info = s_map_info_visible;
    set_hidden(s_top_bar.container, !show_info);
    set_hidden(s_map_control_bar, !show_info);

    if (!show_info)
    {
        set_hidden(s_map_altitude_panel, true);
        set_hidden(s_map_context_rail, true);
        set_hidden(s_map_notice_panel, true);
    }

    if (app_g && !(s_map_help_modal && lv_obj_is_valid(s_map_help_modal)) &&
        !(s_tracker_modal && lv_obj_is_valid(s_tracker_modal)))
    {
        if (show_info)
        {
            rebuild_map_control_group();
        }
        else if (s_root && lv_obj_is_valid(s_root))
        {
            lv_group_remove_all_objs(app_g);
            lv_group_add_obj(app_g, s_root);
            lv_group_focus_obj(s_root);
            lv_group_set_editing(app_g, false);
        }
    }

    resize_map_runtime_to_viewport();
}

bool format_map_altitude_label(char* out, size_t out_len)
{
    if (!out || out_len == 0)
    {
        return false;
    }

    const auto snapshot = gps_status_model().snapshot();
    if (snapshot.header.valid &&
        snapshot.fix_valid &&
        snapshot.has_altitude &&
        std::isfinite(snapshot.altitude_m))
    {
        std::snprintf(out, out_len, "Alt %.0f m", static_cast<double>(snapshot.altitude_m));
        return true;
    }

    std::snprintf(out, out_len, "Alt --");
    return false;
}

void sync_map_altitude_overlay()
{
    if (!s_map_altitude_panel || !lv_obj_is_valid(s_map_altitude_panel) ||
        !s_map_altitude_label || !lv_obj_is_valid(s_map_altitude_label))
    {
        return;
    }

    if (!s_map_info_visible)
    {
        set_hidden(s_map_altitude_panel, true);
        return;
    }

    char label[24]{};
    (void)format_map_altitude_label(label, sizeof(label));
    set_compact_label(s_map_altitude_label, label);
    const bool profile_open = s_route_elevation_profile_visible &&
                              s_track_overlay_active &&
                              s_track_overlay_kind == TrackOverlayFileKind::Route;
    const auto detail = ::ui::skin::layout(::ui::skin::Route::RouteDetail);
    const lv_coord_t bottom_offset =
        -(map_control_bottom_inset() + 4 + (profile_open ? kRouteElevationPanelHeight + 4 : 0));
    if (detail.interaction() && s_track_overlay_active && s_track_overlay_kind == TrackOverlayFileKind::Route)
        lv_obj_align(s_map_altitude_panel, LV_ALIGN_BOTTOM_RIGHT, -4 - map_control_side_inset(), -detail_bottom(false));
    else if (detail.native() || !profile_open)
        lv_obj_align(s_map_altitude_panel, LV_ALIGN_BOTTOM_LEFT, 4, bottom_offset);
    else
        lv_obj_align(s_map_altitude_panel, detail.reverse() ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_TOP_RIGHT,
                     -4 - map_control_side_inset(), detail.reverse() ? bottom_offset : kRouteElevationPanelHeight + 8);
    set_hidden(s_map_altitude_panel, false);
    lv_obj_move_foreground(s_map_altitude_panel);
}

void toggle_map_info_visibility()
{
    s_map_info_visible = !s_map_info_visible;
    sync_map_chrome_visibility();
    refresh_view();
}

bool help_uses_f1()
{
#if defined(TRAIL_MATE_PLATFORM_LINUX)
    return false;
#elif defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX) || defined(TRAIL_MATE_UI_P4_TOUCH)
    return true;
#else
    return false;
#endif
}

bool is_help_key(uint32_t key)
{
#if defined(TRAIL_MATE_PLATFORM_LINUX)
    if (key == kLvglFunctionKeyF1) return true;
#endif
    if (help_uses_f1())
    {
        return key == kLvglFunctionKeyF1;
    }
    return key == 'h' || key == 'H';
}

void bind_map_key_handler(lv_obj_t* obj)
{
    if (!obj || !lv_obj_is_valid(obj))
    {
        return;
    }
    lv_obj_remove_event_cb(obj, root_key_event_cb);
    lv_obj_add_event_cb(obj, root_key_event_cb, LV_EVENT_KEY, nullptr);
}

void rebuild_map_control_group()
{
    if (!app_g || (s_map_help_modal && lv_obj_is_valid(s_map_help_modal)) ||
        (s_tracker_modal && lv_obj_is_valid(s_tracker_modal)))
    {
        return;
    }

    auto* focused = map_tools() != MapTools::Default ? lv_group_get_focused(app_g) : nullptr;
    lv_group_remove_all_objs(app_g);
    if (s_top_bar.back_btn)
    {
        lv_group_add_obj(app_g, s_top_bar.back_btn);
    }
    add_map_controls_to_group(app_g);
    if (map_control_visible(focused) && lv_obj_get_group(focused) == app_g) lv_group_focus_obj(focused);
}

bool route_context_available()
{
    return ::ui::presentation_sources::readRouteSelection().enabled;
}

std::string route_file_path_for_name(const std::string& route_name)
{
    return std::string(platform::ui::route_storage::route_dir()) + "/" + route_name;
}

std::string route_path_basename(const std::string& path)
{
    const char* base = std::strrchr(path.c_str(), '/');
    if (base && base[1] != '\0')
    {
        return std::string(base + 1);
    }
    return path;
}

std::string route_asset_id_for_path(const std::string& path)
{
    if (track_sharing::isInstalledPackageRouteAtRoot(path, platform::ui::route_storage::route_dir())) return path.substr(path.size() - 70, 66);
    const std::string name = route_path_basename(path);
    std::uint32_t hash = 2166136261U;
    for (unsigned char ch : name)
    {
        hash ^= static_cast<std::uint32_t>(ch);
        hash *= 16777619U;
    }
    char text[16];
    std::snprintf(text, sizeof(text), "kml-%08lx", static_cast<unsigned long>(hash));
    return std::string(text);
}

std::string route_asset_root_for_id(const std::string& asset_id)
{
    return std::string(platform::ui::route_storage::route_dir()) + "/.trailmate/" + asset_id;
}

bool resolve_configured_route_path(std::string& out_path, bool show_fail_toast)
{
    const auto route = ::ui::presentation_sources::readRouteSelection();
    if (!route.enabled)
    {
        out_path.clear();
        return false;
    }

    out_path = route.path;
    if (!route.degraded())
    {
        return true;
    }

    std::vector<std::string> routes;
    if (platform::ui::device::sd_ready() &&
        platform::ui::route_storage::list_routes(routes, 2) &&
        routes.size() == 1)
    {
        out_path = route_file_path_for_name(routes.front());
        return ::ui::presentation_sources::setActiveRoute(out_path).ok;
    }

    if (show_fail_toast)
    {
        show_toast("Route path invalid", 1500);
    }
    return false;
}

bool load_configured_route_overlay(bool show_fail_toast)
{
    std::string route_path;
    if (!resolve_configured_route_path(route_path, show_fail_toast))
    {
        return false;
    }
    if (s_track_overlay_active &&
        s_track_overlay_kind == TrackOverlayFileKind::Route &&
        s_track_file == route_path)
    {
        return true;
    }
    return load_map_track_file_impl(route_path.c_str(), show_fail_toast);
}

double degrees_to_radians(double degrees)
{
    return degrees * 0.017453292519943295;
}

double route_point_distance_m(const TrackOverlayPoint& a, const TrackOverlayPoint& b)
{
    const double lat1 = degrees_to_radians(a.lat);
    const double lat2 = degrees_to_radians(b.lat);
    const double dlat = degrees_to_radians(b.lat - a.lat);
    const double dlon = degrees_to_radians(b.lon - a.lon);
    const double sin_lat = std::sin(dlat / 2.0);
    const double sin_lon = std::sin(dlon / 2.0);
    const double h = (sin_lat * sin_lat) +
                     std::cos(lat1) * std::cos(lat2) * (sin_lon * sin_lon);
    return 2.0 * kEarthRadiusM * std::atan2(std::sqrt(h), std::sqrt(std::max(0.0, 1.0 - h)));
}

bool current_fix_lat_lon(double& lat, double& lon)
{
    const auto fix = platform::ui::gps::get_data();
    if (!::gps::isFreshGpsState(fix, ::ui::support::RouteFollowingSession::kMaximumFixAgeMs)) return false;
    lat = fix.lat;
    lon = fix.lng;
    return true;
}

bool route_deviation_mode_active()
{
    return s_track_overlay_active &&
           s_track_overlay_kind == TrackOverlayFileKind::Route &&
           (!s_track_points.empty() || s_native_route);
}

bool project_native_route(void*, tmap::GeoPoint point, tmap::ScreenPoint& output)
{
    lv_point_t screen;
    if (!::ui::widgets::map::project_point(s_map_runtime, {true, point.latitude / 1e7, point.longitude / 1e7}, screen)) return false;
    output.x = static_cast<float>(screen.x);
    output.y = static_cast<float>(screen.y);
    return true;
}

void sync_native_viewport()
{
    if (!s_native_route || !s_map_viewport || !lv_obj_is_valid(s_map_viewport)) return;
    ::ui::widgets::map::GeoPoint center;
    if (!::ui::widgets::map::screen_center(s_map_runtime, center)) return;
    tmap::MapViewport viewport;
    viewport.center = {static_cast<int32_t>(std::llround(center.lat * 1e7)), static_cast<int32_t>(std::llround(center.lon * 1e7))};
    viewport.zoom = static_cast<uint8_t>(current_map_zoom());
    viewport.width = static_cast<float>(lv_obj_get_content_width(s_map_viewport));
    viewport.height = static_cast<float>(lv_obj_get_content_height(s_map_viewport));
    if (viewport.width <= 0 || viewport.height <= 0 || viewport.width > 32000 || viewport.height > 32000) return;
    // In China the renderer can transform WGS coordinates. Expand only the
    // index query; projection/clipping uses the exact existing renderer.
    const auto padding = ::ui::presentation_sources::readMapLayers().coord_system ? 200000 : 0;
    s_native_route->setViewport(viewport, project_native_route, nullptr, padding);
    s_native_route->attach(::ui::widgets::map::widgets(s_map_runtime).overlay_layer);
}

void advance_native_session(tmap::GeoPoint point, bool valid, uint32_t age, uint32_t now, bool following)
{
    using Session = ::ui::support::NativeNavigationSession;
    if (!s_native_route || !s_native_route->ready()) return;
    if (!following)
    {
        if (s_native_session && s_native_session->phase() != Session::Phase::Arrived) clear_native_session();
        return;
    }
    if (!s_native_session)
    {
        s_native_session = ::ui::support::RouteUiMemory::create<Session>();
        if (!s_native_session)
        {
            set_map_notice("Not enough PSRAM for navigation", 3000);
            return;
        }
        s_native_session->destination(s_native_route->destination());
    }
    const auto action = s_native_session->tick(s_native_route->guidance(now), point, valid, age, now);
    if (action == Session::Action::Finish) s_route_following.arrived();
    if (action == Session::Action::ApplyCandidate)
    {
        s_native_candidate_path = s_native_session->candidatePath();
        s_native_candidate = ::ui::support::RouteUiMemory::create<::ui::support::TmRouteMap>();
        s_native_candidate_started = now;
        if (!s_native_candidate || !s_native_candidate->begin(s_native_candidate_path.c_str()))
        {
            ::ui::support::RouteUiMemory::destroy(s_native_candidate);
            s_native_session->applied(false);
        }
    }
    if (s_native_candidate)
    {
        s_native_candidate->poll(false, {}, now, 6000, false, sys::millis_now);
        if (s_native_candidate->ready())
        {
            const auto swap_route = []()
            {
                auto* previous = s_native_route;
                s_native_route = s_native_candidate;
                s_native_candidate = nullptr;
                s_track_file = s_native_candidate_path;
                s_native_candidate_path.clear();
                s_native_session->destination(s_native_route->destination());
                s_native_session->applied(true);
                ::ui::support::RouteUiMemory::destroy(previous);
            };
            if (::ui::presentation_sources::setActiveRoute(s_native_candidate_path, swap_route).ok)
            {
                set_map_notice("New route active", 1500);
                request_refresh_view();
                return;
            }
        }
        if (now - s_native_candidate_started > 15000 ||
            (s_native_candidate->error() != tmap::Result::More && s_native_candidate->error() != tmap::Result::Ok))
        {
            ::ui::support::RouteUiMemory::destroy(s_native_candidate);
            s_native_candidate_path.clear();
            s_native_session->applied(false);
            request_refresh_view();
        }
    }
    // Arrival is latched. Retry a temporarily busy config edit without
    // recalculating or replaying arrival, then retain the completed summary.
    if (s_native_session->phase() == Session::Phase::Arrived)
    {
        ::ui::support::RouteUiMemory::destroy(s_native_candidate);
        s_native_candidate_path.clear();
        if (::ui::presentation_sources::clearActiveRoute().ok)
        {
            set_map_notice("Arrived at destination", 2000);
            request_refresh_view();
        }
    }
}

void advance_route_navigation()
{
    using Following = ::ui::support::RouteFollowingSession;
    using Session = ::ui::support::NativeNavigationSession;
    if (!s_native_route && !s_route_navigation)
    {
        s_route_following.stop();
        return;
    }
    const auto fix = platform::ui::gps::get_data();
    const uint32_t now = sys::millis_now();
    const auto route = ::ui::presentation_sources::readRouteSelection();
    Following::Input input;
    input.format = s_native_route ? Following::Format::Native : s_route_navigation ? Following::Format::Kml
                                                                                   : Following::Format::None;
    input.loaded = route_deviation_mode_active();
    input.ready = s_native_route ? s_native_route->ready() : s_route_navigation != nullptr;
    input.active = route.enabled && s_track_file == route.path;
    input.visible = s_root && s_projection == Projection::Map;
    input.blocked = s_location_request || s_map_target;
    input.storage = platform::ui::device::sd_ready();
    input.arrived = s_native_session && s_native_session->phase() == Session::Phase::Arrived;
    s_route_following.update(input, fix);
    if (s_native_route && input.visible)
    {
        if (!input.storage)
        {
            clear_native_session();
            s_native_route->storageLost();
            request_refresh_view();
            return;
        }
        sync_native_viewport();
        const bool valid = ::gps::isFreshGpsState(fix, Following::kMaximumFixAgeMs);
        const bool following = s_route_following.view().following;
        const tmap::GeoPoint point{valid ? static_cast<int32_t>(std::llround(fix.lat * 1e7)) : 0,
                                   valid ? static_cast<int32_t>(std::llround(fix.lng * 1e7)) : 0};
        const bool changed = s_native_route->poll(valid, point, now, fix.age, following, sys::millis_now);
        if (s_native_center_pending && s_native_route->ready())
        {
            auto viewport = map_workspace_model().viewport();
            const auto center = valid && following ? point : s_native_route->destination();
            viewport.center_lat = center.latitude / 1e7;
            viewport.center_lon = center.longitude / 1e7;
            viewport.zoom = kDefaultTrackerZoom;
            (void)map_workspace_model().setViewport(viewport);
            s_map_zoom = kDefaultTrackerZoom;
            s_map_pan_x = s_map_pan_y = 0;
            s_native_center_pending = false;
            request_refresh_view();
        }
        if (changed) request_refresh_view();
        input.ready = s_native_route->ready();
        s_route_following.update(input, fix);
        advance_native_session(point, valid, fix.age, now, following);
        return;
    }
    if (!s_route_navigation) return;
    if (!s_route_following.view().can_match)
    {
        s_route_navigation->cancel();
        return;
    }
    s_route_navigation->poll(s_track_file.c_str(), fix.lat, fix.lng, now, sys::millis_now);
}

void update_route_deviation_state()
{
    double lat = 0.0, lon = 0.0, lower = 0.0, upper = 0.0;
    if (!s_route_following.view().can_match || !s_route_navigation ||
        !platform::ui::device::sd_ready() || !current_fix_lat_lon(lat, lon) ||
        !s_route_navigation->bounds(lat, lon, sys::millis_now(), lower, upper))
    {
        s_route_following.clearDeviation();
        return;
    }
    s_route_following.deviationBounds(lower, upper, kRouteDeviationThresholdM, kRouteDeviationClearThresholdM);
}

bool route_elevation_profile_available()
{
    if (!s_track_overlay_active ||
        s_track_overlay_kind != TrackOverlayFileKind::Route)
    {
        return false;
    }
    return s_track_elevation_metrics.altitude_count >= 2;
}

::ui::widgets::route_elevation_profile::Config route_elevation_profile_config()
{
    ::ui::widgets::route_elevation_profile::Config config{};
    config.height = kRouteElevationPanelHeight;
    config.inset = kRouteElevationPanelInset;
    return config;
}

::ui::widgets::route_elevation_profile::Metrics route_elevation_profile_metrics(double distance_m)
{
    ::ui::widgets::route_elevation_profile::Metrics metrics{};
    metrics.altitude_count = s_track_elevation_metrics.altitude_count;
    metrics.min_altitude_m = s_track_elevation_metrics.min_altitude_m;
    metrics.max_altitude_m = s_track_elevation_metrics.max_altitude_m;
    metrics.ascent_m = s_track_elevation_metrics.ascent_m;
    metrics.descent_m = s_track_elevation_metrics.descent_m;
    metrics.distance_m = distance_m;
    return metrics;
}

void sync_route_elevation_profile()
{
    if (!s_route_elevation_profile.panel ||
        !lv_obj_is_valid(s_route_elevation_profile.panel))
    {
        return;
    }

    if (!s_map_info_visible || !s_route_elevation_profile_visible ||
        !route_elevation_profile_available())
    {
        ::ui::widgets::route_elevation_profile::set_hidden(s_route_elevation_profile, true);
        return;
    }
    if (!s_map_viewport || !lv_obj_is_valid(s_map_viewport))
    {
        ::ui::widgets::route_elevation_profile::set_hidden(s_route_elevation_profile, true);
        return;
    }

    const auto* samples = &s_route_elevation_samples;
    if (samples->empty())
    {
        s_route_elevation_work_samples.clear();
        build_route_elevation_samples(s_track_points, s_route_elevation_work_samples);
        samples = &s_route_elevation_work_samples;
    }
    double distance_m = 0.0;
    if (!samples->empty())
    {
        distance_m = samples->back().distance_m;
        if (!std::isfinite(distance_m))
        {
            distance_m = 0.0;
        }
    }

    const auto metrics = route_elevation_profile_metrics(distance_m);
    const auto detail = ::ui::skin::layout(::ui::skin::Route::RouteDetail);
    const auto mode = static_cast<RouteView>(detail.interaction());
    const bool custom = mode != RouteView::Native;
    const bool top = !detail.native() && detail_on_top(mode, detail.reverse());
    const auto bottom = custom ? detail_bottom() + (mode == RouteView::Atlas ? 0 : kDetailBar)
                               : map_control_bottom_inset() + kRouteElevationPanelInset;
    const auto top_offset = custom ? kDetailTop + (mode == RouteView::Atlas ? kDetailBar : 0) : kRouteElevationPanelInset;
    auto config = route_elevation_profile_config();
    if (mode == RouteView::Atlas) config.height += 16;
    // The profile computes its plot width from two equal margins. Place the
    // resulting narrower plot against the left edge, clear of the tools.
    auto side = map_control_side_inset();
    if (mode == RouteView::Atlas && lv_obj_get_content_width(s_map_viewport) >= 300)
        side = std::max<lv_coord_t>(side, lv_obj_get_content_width(s_map_viewport) - detail_column_width() - 8);
    config.inset += (side + 1) / 2;
    const bool visible = ::ui::widgets::route_elevation_profile::update(
        s_route_elevation_profile,
        config,
        samples->data(),
        samples->size(),
        metrics,
        true,
        bottom);
    if (visible && side)
        lv_obj_align(s_route_elevation_profile.panel, top ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_LEFT,
                     kRouteElevationPanelInset, top ? top_offset : -bottom);
    else if (visible && top)
        lv_obj_align(s_route_elevation_profile.panel, LV_ALIGN_TOP_MID, 0, top_offset);
}

void toggle_route_elevation_profile()
{
    if (!s_route_elevation_profile_visible)
    {
        if (!s_track_overlay_active ||
            s_track_overlay_kind != TrackOverlayFileKind::Route)
        {
            if (!load_configured_route_overlay(true))
            {
                set_map_notice("No route", 1200);
                request_refresh_view();
                return;
            }
        }
        if (!route_elevation_profile_available())
        {
            set_map_notice("No route altitude", 1500);
            request_refresh_view();
            return;
        }
    }

    s_route_elevation_profile_visible = !s_route_elevation_profile_visible;
    if (s_route_elevation_profile_visible)
    {
        const auto mode = route_view();
        if (mode == RouteView::Atlas || mode == RouteView::Layers) s_route_image_strip_visible = false;
        if (mode == RouteView::Inline && s_route_elevation_profile.panel)
            lv_obj_add_state(s_route_elevation_profile.panel, LV_STATE_USER_1);
    }
    set_map_notice(s_route_elevation_profile_visible ? "Elevation shown" : "Elevation hidden", 900);
    request_refresh_view();
}

bool route_image_context_active()
{
    return s_track_overlay_active &&
           s_track_overlay_kind == TrackOverlayFileKind::Route &&
           !s_route_images.empty();
}

::ui::widgets::route_image_strip::Config map_route_image_strip_config()
{
    ::ui::widgets::route_image_strip::Config config{};
    config.width = 200;
    config.item_height = ::ui::page_profile::current().dense ? 104 : 120;
    return config;
}

uint32_t map_route_image_hash_byte(uint32_t hash, uint8_t value)
{
    hash ^= value;
    hash *= 16777619U;
    return hash;
}

uint32_t map_route_image_hash_string(uint32_t hash, const std::string& value)
{
    for (unsigned char ch : value)
    {
        hash = map_route_image_hash_byte(hash, ch);
    }
    return map_route_image_hash_byte(hash, 0);
}

uint32_t map_route_image_strip_items_hash()
{
    uint32_t hash = 2166136261U;
    hash = map_route_image_hash_string(hash, s_route_asset_id);
    for (const auto& image : s_route_images)
    {
        hash = map_route_image_hash_byte(hash, image.downloaded ? 1U : 0U);
        hash = map_route_image_hash_byte(hash, image.preview_ready ? 1U : 0U);
        hash = map_route_image_hash_byte(hash, image.view_ready ? 1U : 0U);
    }
    return hash;
}

void rebuild_map_route_image_strip_items()
{
    s_route_image_strip_items.clear();
    s_route_image_strip_items.reserve(s_route_images.size());
    for (const auto& image : s_route_images)
    {
        ::ui::widgets::route_image_strip::Item item{};
        item.local_path = image.local_path;
        item.preview_path = image.preview_ready ? image.preview_path : std::string{};
        item.view_path = image.view_ready ? image.view_path : std::string{};
        item.downloaded = image.downloaded;
        s_route_image_strip_items.push_back(std::move(item));
    }
}

void center_map_on_route_image(const RouteImagePoint& image)
{
    if (!image.has_position)
    {
        return;
    }

    auto& model = map_workspace_model();
    auto viewport = model.viewport();
    viewport.center_lat = image.lat;
    viewport.center_lon = image.lon;
    (void)model.setViewport(viewport);
    s_map_pan_x = 0;
    s_map_pan_y = 0;
    sync_workspace_viewport_from_renderer();
}

void on_map_route_image_strip_selected(std::size_t index, void*)
{
    if (index >= s_route_images.size())
    {
        return;
    }
    s_route_selected_image = index;
    center_map_on_route_image(s_route_images[index]);
    request_refresh_view();
}

void maybe_refresh_finished_route_image_cache()
{
    if (!s_route_image_cache_build_running || s_route_asset_id.empty())
    {
        return;
    }
    const auto status = platform::ui::route_storage::route_image_download_status();
    if (status.asset_id != s_route_asset_id || status.busy)
    {
        return;
    }
    if (status.phase == platform::ui::route_storage::RouteImageDownloadPhase::Done ||
        status.phase == platform::ui::route_storage::RouteImageDownloadPhase::Failed)
    {
        refresh_route_image_storage_state(true);
        s_route_image_cache_build_running = false;
        s_route_image_strip_items_hash = 0;
    }
}

void ensure_map_route_image_cache_build()
{
    if (s_route_asset_id.empty() || s_route_images.empty())
    {
        return;
    }
    if (!s_route_image_cache_state_known)
    {
        refresh_route_image_storage_state(true);
    }
    const auto status = platform::ui::route_storage::route_image_download_status();
    if (status.busy)
    {
        return;
    }

    const bool package = track_sharing::isInstalledPackageRouteAtRoot(s_track_file, platform::ui::route_storage::route_dir());
    if (package && status.asset_id == s_route_asset_id && status.phase == platform::ui::route_storage::RouteImageDownloadPhase::Failed) return;

    std::vector<platform::ui::route_storage::RouteImageCacheItem> items;
    items.reserve(s_route_images.size());
    for (const auto& image : s_route_images)
    {
        if ((!image.downloaded && !package) || (image.preview_ready && image.view_ready))
        {
            continue;
        }
        platform::ui::route_storage::RouteImageCacheItem item{};
        item.source_path = image.local_path;
        item.preview_path = image.preview_path;
        item.view_path = image.view_path;
        std::memcpy(item.source_hash, image.source_hash, 32);
        item.source_hash_valid = image.source_hash_valid;
        items.push_back(std::move(item));
    }
    if (items.empty())
    {
        return;
    }

    std::string error;
    if (platform::ui::route_storage::start_route_image_cache_build(
            s_route_asset_id,
            std::move(items),
            error,
            platform::ui::route_storage::RouteImageTaskPresentation::PageOnly,
            package ? s_track_file : std::string{}))
    {
        s_route_image_cache_build_running = true;
    }
}

void toggle_map_route_image_strip();

void route_switch_clicked(lv_event_t* event)
{
    if (s_map_menu || s_location_request || s_route_image_strip.fullscreen_visible) return;
    if (!lv_event_get_user_data(event))
        toggle_route_elevation_profile();
    else toggle_map_route_image_strip();
}

void sync_route_switch(RouteView mode)
{
    if (mode == RouteView::Native || !s_map_viewport || !lv_obj_is_valid(s_map_viewport)) return;
    // Owned by the viewport. Avoid permanent object pointers or extra
    // allocations on pages without route data, including location pickers.
    auto* bar = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_map_viewport));
    const bool available = route_elevation_profile_available() || route_image_context_active();
    if (!available)
    {
        if (!bar) return;
        lv_obj_set_user_data(s_map_viewport, nullptr);
        lv_obj_delete(bar);
        if (s_map_notice_panel) lv_obj_set_style_bg_opa(s_map_notice_panel, LV_OPA_70, 0);
        if (s_map_altitude_panel) lv_obj_set_style_bg_opa(s_map_altitude_panel, LV_OPA_70, 0);
        return;
    }
    if (!s_map_info_visible || s_map_menu || s_location_request)
    {
        set_hidden(bar, true);
        return;
    }
    if (!bar)
    {
        if (s_map_notice_panel) lv_obj_set_style_bg_opa(s_map_notice_panel, LV_OPA_COVER, 0);
        if (s_map_altitude_panel) lv_obj_set_style_bg_opa(s_map_altitude_panel, LV_OPA_COVER, 0);
        if (s_route_elevation_profile.panel) lv_obj_set_style_bg_opa(s_route_elevation_profile.panel, LV_OPA_COVER, 0);
        bar = lv_obj_create(s_map_viewport);
        lv_obj_set_user_data(s_map_viewport, bar);
        lv_obj_remove_style_all(bar);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(bar, 2, 0);
        for (unsigned i = 0; i < 2; ++i)
        {
            auto* button = lv_obj_create(bar);
            lv_obj_remove_style_all(button);
            lv_obj_set_flex_grow(button, 1);
            lv_obj_set_height(button, LV_PCT(100));
            lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
            lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_clear_flag(button, LV_OBJ_FLAG_CLICK_FOCUSABLE);
            lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
            ::ui::skin::mark_card(button);
            // The image toggle owns a non-null tag even if the bar is reordered.
            lv_obj_set_user_data(button, i ? bar : nullptr);
            lv_obj_add_event_cb(button, route_switch_clicked, LV_EVENT_CLICKED, i ? bar : nullptr);
            auto* label = lv_label_create(button);
            const char* text = i ? "P Images" : "V Elev";
            if (mode == RouteView::Atlas) text = i ? "2/2 Pics " LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT " 1/2 Elev";
            if (mode == RouteView::Layers) text = i ? "2 PHOTO" : "1 ELEV";
            lv_label_set_text_static(label, text);
            lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
            lv_obj_center(label);
        }
    }
    auto width = lv_obj_get_content_width(s_map_viewport) - map_control_side_inset() - 8;
    if (mode == RouteView::Atlas) width = std::min<lv_coord_t>(width, std::max<lv_coord_t>(150, detail_column_width()));
    else if (width >= 216) width -= kMapAltitudePanelWidth + 4;
    lv_obj_set_size(bar, std::min<lv_coord_t>(200, width), kDetailBar - 3);
    if (mode == RouteView::Atlas) lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 4, kDetailTop);
    else lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 4, -detail_bottom());
    for (uint32_t index = 0; index < lv_obj_get_child_count(bar); ++index)
    {
        auto* toggle = lv_obj_get_child(bar, index);
        const bool checked = lv_obj_get_user_data(toggle) ? s_route_image_strip_visible
                                                          : s_route_elevation_profile_visible;
        lv_obj_set_state(toggle, LV_STATE_CHECKED, checked);
    }
    set_hidden(bar, false);
}

void sync_map_route_image_strip()
{
    maybe_refresh_finished_route_image_cache();
    const auto mode = route_view();
    sync_route_switch(mode);
    if (!s_map_viewport || !lv_obj_is_valid(s_map_viewport) ||
        !route_image_context_active())
    {
        s_route_image_strip_visible = false;
        ::ui::widgets::route_image_strip::destroy(s_route_image_strip);
        s_route_image_strip_items_hash = 0;
        return;
    }

    if (!s_route_image_strip_visible && !s_route_image_strip.root)
    {
        return;
    }

    auto config = map_route_image_strip_config();
    const auto detail = ::ui::skin::layout(::ui::skin::Route::RouteDetail);
    lv_coord_t reserve = 0;
    lv_coord_t viewport_height = 0;
    lv_coord_t y = 0;
    if (!detail.native())
    {
        // Keep the touch strip out of the control bar and the graph. Reserve
        // the same space when the graph is toggled so the live slot stays put.
        lv_obj_update_layout(s_map_viewport);
        reserve = kRouteElevationPanelHeight + kRouteElevationPanelInset + detail.gap();
        viewport_height = std::max<lv_coord_t>(
            1, lv_obj_get_content_height(s_map_viewport) - reserve - map_control_bottom_inset());
        y = detail.reverse() ? 0 : reserve;
        if (mode != RouteView::Native)
        {
            // Inline can show both layers, even if the user opened the
            // image first. Keep a stable slot to avoid rebuilding its image.
            const bool both = mode == RouteView::Inline && route_elevation_profile_available();
            reserve = both ? kRouteElevationPanelHeight + kRouteElevationPanelInset : 0;
            y = kDetailTop + (mode == RouteView::Atlas ? kDetailBar : 0) + (detail.reverse() ? 0 : reserve);
            viewport_height = std::max<lv_coord_t>(
                1, lv_obj_get_content_height(s_map_viewport) - kDetailTop - kDetailBar - reserve - detail_bottom());
            config.width = std::min<lv_coord_t>(mode == RouteView::Layers ? 138 : 184, detail_column_width());
        }
        config.item_height = std::min<lv_coord_t>(config.item_height,
                                                  std::max<lv_coord_t>(54, viewport_height - 2 * config.inset - 2));
    }
    ::ui::widgets::route_image_strip::create(s_map_viewport, s_route_image_strip, config);
    if (!detail.native() && s_route_image_strip.root)
    {
        lv_obj_set_height(s_route_image_strip.root, viewport_height);
        lv_obj_align(s_route_image_strip.root, LV_ALIGN_TOP_LEFT, 0, y);
    }
    ::ui::widgets::route_image_strip::set_selection_callback(
        s_route_image_strip,
        on_map_route_image_strip_selected,
        nullptr);
    bind_map_key_handler(s_route_image_strip.root);

    const uint32_t next_items_hash = map_route_image_strip_items_hash();
    if (next_items_hash != s_route_image_strip_items_hash ||
        s_route_image_strip.items.empty())
    {
        rebuild_map_route_image_strip_items();
        ::ui::widgets::route_image_strip::set_items(
            s_route_image_strip,
            s_route_image_strip_items.data(),
            s_route_image_strip_items.size());
        s_route_image_strip_items_hash = next_items_hash;
    }

    const std::size_t selected =
        s_route_images.empty()
            ? 0
            : std::min<std::size_t>(s_route_selected_image, s_route_images.size() - 1);
    ::ui::widgets::route_image_strip::set_selected(s_route_image_strip, selected, false);
    ::ui::widgets::route_image_strip::set_hidden(
        s_route_image_strip,
        !s_route_image_strip_visible || (mode != RouteView::Native && !s_map_info_visible));
}

void toggle_map_route_image_strip()
{
    if (!s_track_overlay_active ||
        s_track_overlay_kind != TrackOverlayFileKind::Route)
    {
        if (!load_configured_route_overlay(true))
        {
            set_map_notice("No route", 1200);
            request_refresh_view();
            return;
        }
    }
    if (s_route_images.empty())
    {
        set_map_notice(s_route_images.failed() ? ::ui::i18n::tr("Image memory unavailable") : "No route images", 1200);
        s_route_image_strip_visible = false;
        sync_map_route_image_strip();
        request_refresh_view();
        return;
    }

    s_route_image_strip_visible = !s_route_image_strip_visible;
    if (s_route_image_strip_visible)
    {
        const auto mode = route_view();
        if (mode == RouteView::Atlas || mode == RouteView::Layers) s_route_elevation_profile_visible = false;
        if (mode == RouteView::Inline && s_route_elevation_profile.panel)
            lv_obj_remove_state(s_route_elevation_profile.panel, LV_STATE_USER_1);
        refresh_route_image_storage_state(true);
        ensure_map_route_image_cache_build();
    }
    set_map_notice(s_route_image_strip_visible && ::ui::support::routeImagesNeedSourceReview(s_route_images)
                       ? ::ui::i18n::tr("Image cache needs checking. Download again.")
                   : s_route_image_strip_visible ? "Images shown"
                                                 : "Images hidden",
                   1800);
    sync_map_route_image_strip();
    request_refresh_view();
}

bool load_team_snapshot(::team::ui::TeamUiSnapshot& out)
{
    return ::team::ui::team_ui_snapshot_store().load(out) &&
           out.in_team &&
           out.has_team_id;
}

uint32_t member_id_for_button(const ::team::ui::TeamMemberUi& member)
{
    if (member.node_id != 0)
    {
        return member.node_id;
    }
    return ::ui::presentation_sources::selfNodeId();
}

uint32_t member_color(const ::team::ui::TeamMemberUi& member)
{
    uint8_t color_index = member.color_index;
    if (color_index >= ::team::ui::kTeamMaxMembers)
    {
        color_index = ::team::ui::team_color_index_from_node_id(member_id_for_button(member));
    }
    return ::team::ui::team_color_from_index(color_index);
}

std::string member_label(const ::team::ui::TeamMemberUi& member)
{
    if (member.node_id == 0)
    {
        return member.name.empty() ? std::string("You") : member.name;
    }
    return ::ui::team_presentation::shortTeamMemberLabel(
        member_id_for_button(member));
}

void style_member_button_selected(lv_obj_t* btn, bool selected)
{
    if (!btn || !lv_obj_is_valid(btn))
    {
        return;
    }
    lv_obj_set_style_outline_width(btn, selected ? 2 : 0, LV_PART_MAIN);
    lv_obj_set_style_outline_color(btn, lv_color_hex(0x111827), LV_PART_MAIN);
    lv_obj_set_style_outline_pad(btn, 0, LV_PART_MAIN);
}

void update_member_button_states()
{
    for (std::size_t index = 0; index < s_member_buttons.size(); ++index)
    {
        const bool selected = index < s_member_button_ids.size() &&
                              s_member_button_ids[index] == s_selected_member_id;
        style_member_button_selected(s_member_buttons[index], selected);
    }
}

void clear_member_buttons()
{
    for (lv_obj_t* btn : s_member_buttons)
    {
        if (btn && lv_obj_is_valid(btn))
        {
            lv_obj_del(btn);
        }
    }
    s_member_buttons.clear();
    s_member_button_ids.clear();
}

void select_member(uint32_t member_id)
{
    if (member_id == 0 || member_id == kInvalidMemberId)
    {
        return;
    }

    s_selected_member_id = member_id;
    update_member_button_states();

    ::team::ui::TeamUiSnapshot snapshot;
    bool has_location = false;
    if (load_team_snapshot(snapshot))
    {
        std::string track_path;
        if (::team::ui::team_ui_get_member_track_path(snapshot.team_id, member_id, track_path))
        {
            has_location = load_map_track_file_impl(track_path.c_str(), false);
        }
    }

    // A received location can exist before its first track file is written.
    // Focus the same latest sample that supplies the member's map marker.
    ::ui::presentation_sources::TeamMapLocation location;
    if (team_map_overlay_source().loadMemberLocation(member_id, location))
    {
        const double lat = static_cast<double>(location.lat_e7) / 10000000.0;
        const double lon = static_cast<double>(location.lon_e7) / 10000000.0;
        if (::ui::map_geo::valid(lat, lon))
        {
            auto& model = map_workspace_model();
            auto viewport = model.viewport();
            viewport.center_lat = lat;
            viewport.center_lon = lon;
            viewport.zoom = current_map_zoom();
            if (model.setViewport(viewport).ok)
            {
                s_map_pan_x = 0;
                s_map_pan_y = 0;
                has_location = true;
            }
        }
    }

    char text[40]{};
    std::snprintf(text,
                  sizeof(text),
                  "Member %04lX",
                  static_cast<unsigned long>(member_id & 0xFFFFU));
    set_map_notice(has_location ? text : "No position yet", 1200);
    request_refresh_view();
}

void member_button_event_cb(lv_event_t* e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_KEY)
    {
        const uint32_t key = lv_event_get_key(e);
        if (key != LV_KEY_ENTER)
        {
            return;
        }
        consume_key_event(e);
    }
    else if (code != LV_EVENT_CLICKED)
    {
        return;
    }

    const uint32_t member_id = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    select_member(member_id);
    close_map_menu();
}

lv_obj_t* create_member_button(const ::team::ui::TeamMemberUi& member, lv_obj_t* parent = nullptr)
{
    if (!parent) parent = s_map_context_rail;
    if (!parent || !lv_obj_is_valid(parent))
    {
        return nullptr;
    }

    const uint32_t member_id = member_id_for_button(member);
    lv_obj_t* btn = create_map_control_button(parent,
                                              kMapSideRailWidth - 10,
                                              "",
                                              MapControlAction::TeamMember);
    lv_obj_set_height(btn, kMapControlButtonHeight);
    if (parent != s_map_context_rail) lv_obj_remove_event_cb(btn, on_map_control_clicked);
    lv_obj_set_style_pad_left(btn, 3, LV_PART_MAIN);
    lv_obj_set_style_pad_right(btn, 3, LV_PART_MAIN);
    lv_obj_add_event_cb(btn,
                        member_button_event_cb,
                        LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<uintptr_t>(member_id)));
    lv_obj_add_event_cb(btn,
                        member_button_event_cb,
                        LV_EVENT_KEY,
                        reinterpret_cast<void*>(static_cast<uintptr_t>(member_id)));

    lv_obj_t* dot = lv_obj_create(btn);
    lv_obj_set_size(dot, 7, 7);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(dot, lv_color_hex(member_color(member)), LV_PART_MAIN);
    lv_obj_set_style_border_width(dot, 0, LV_PART_MAIN);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

    auto* label = static_cast<lv_obj_t*>(lv_obj_get_user_data(btn));
    const std::string text = member_label(member);
    if (label && lv_obj_is_valid(label))
    {
        lv_label_set_text(label, text.c_str());
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_set_style_pad_left(label, 12, LV_PART_MAIN);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }

    return btn;
}

void sync_map_notice_overlay()
{
    if (!s_map_notice_panel || !lv_obj_is_valid(s_map_notice_panel) ||
        !s_map_notice_label || !lv_obj_is_valid(s_map_notice_label))
    {
        return;
    }

    if (!s_map_info_visible)
    {
        set_hidden(s_map_notice_panel, true);
        return;
    }

    const uint32_t now = sys::millis_now();
    if (s_map_notice_text[0] != '\0' && now < s_map_notice_until_ms)
    {
        ::ui::i18n::set_content_label_text_raw(s_map_notice_label, s_map_notice_text);
        lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x25170D), 0);
        lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_map_notice_panel);
        return;
    }

    s_map_notice_text[0] = '\0';
    s_map_notice_until_ms = 0;
    if (s_native_route)
    {
        char text[128]{};
        const char* message = ::ui::i18n::tr("Loading saved route...");
        const auto route = ::ui::presentation_sources::readRouteSelection();
        const auto guide = s_native_route->guidance(now);
        using Session = ::ui::support::NativeNavigationSession;
        if (!platform::ui::device::sd_ready()) message = ::ui::i18n::tr("Route storage unavailable");
        else if (s_native_route->error() != tmap::Result::Ok && s_native_route->error() != tmap::Result::More)
            message = ::ui::i18n::tr("Route file unavailable or damaged; reload route");
        else if (!s_native_route->ready())
        {
        }
        else if (s_native_session && (s_native_session->phase() == Session::Phase::Replanning || s_native_session->phase() == Session::Phase::Applying))
            message = ::ui::i18n::tr("Replanning route... | Menu to cancel");
        else if (s_native_session && s_native_session->phase() == Session::Phase::Failed)
            message = ::ui::i18n::tr("Replan failed; original route kept | Menu to retry");
        else if (s_native_session && s_native_session->phase() == Session::Phase::Arrived)
            message = ::ui::i18n::tr("Arrived | Navigation finished");
        else if (s_native_route->dense()) message = ::ui::i18n::tr("Zoom in to show route detail");
        else if (!route.enabled || s_track_file != route.path)
        {
            std::snprintf(text, sizeof(text), ::ui::i18n::tr("Route preview | %.1f km"), s_native_route->lengthM() / 1000.0);
            message = text;
        }
        else if (guide.status == ::navigation::GuidanceStatus::OffRoute)
        {
            std::snprintf(text, sizeof(text), ::ui::i18n::tr("Off route %.0fm"), guide.deviation_m);
            message = text;
        }
        else if (guide.status == ::navigation::GuidanceStatus::Arrived) message = ::ui::i18n::tr("Arrived at destination");
        else if (guide.status == ::navigation::GuidanceStatus::Ambiguous) message = ::ui::i18n::tr("Route position ambiguous");
        else if (guide.status == ::navigation::GuidanceStatus::NoFix) message = ::ui::i18n::tr("Route: waiting for GPS");
        else if (guide.status == ::navigation::GuidanceStatus::Following)
        {
            char remaining[20]{}, turn[20]{};
            ::ui::menu::dashboard::format_distance(guide.remaining_m, remaining, sizeof(remaining));
            ::ui::menu::dashboard::format_distance(guide.turn_m, turn, sizeof(turn));
            const char* pattern = guide.turn == ::navigation::Turn::Left ? "Left in %s | %s left" : guide.turn == ::navigation::Turn::Right ? "Right in %s | %s left"
                                                                                                : guide.turn == ::navigation::Turn::UTurn   ? "U-turn in %s | %s left"
                                                                                                                                            : nullptr;
            if (pattern) std::snprintf(text, sizeof(text), ::ui::i18n::tr(pattern), turn, remaining);
            else std::snprintf(text, sizeof(text), ::ui::i18n::tr("Continue | %s left"), remaining);
            message = text;
        }
        else message = ::ui::i18n::tr("Matching route...");
        ::ui::i18n::set_content_label_text_raw(s_map_notice_label, message);
        lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(guide.status == ::navigation::GuidanceStatus::OffRoute ? 0x8F2E1D : 0x25170D), 0);
        lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_map_notice_panel);
        return;
    }
    if (s_route_following.view().deviation_active && std::isfinite(s_route_following.view().deviation_distance_m))
    {
        char notice[40]{};
        std::snprintf(notice,
                      sizeof(notice),
                      ::ui::i18n::tr("Off route %.0fm"),
                      s_route_following.view().deviation_distance_m);
        ::ui::i18n::set_content_label_text_raw(s_map_notice_label, notice);
        lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x8F2E1D), 0);
        lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_map_notice_panel);
        return;
    }
    if (s_map_target)
    {
        char notice[64]{};
        double lat = 0.0, lon = 0.0;
        if (current_fix_lat_lon(lat, lon))
        {
            const double target_lat = s_map_target->latitude_e7 / 10000000.0;
            const double target_lon = s_map_target->longitude_e7 / 10000000.0;
            const double meters = ::ui::menu::dashboard::haversine_m(lat, lon, target_lat, target_lon);
            const float bearing = ::ui::menu::dashboard::bearing_between(lat, lon, target_lat, target_lon);
            char distance[20]{};
            ::ui::menu::dashboard::format_distance(meters, distance, sizeof(distance));
            if (meters < 1.0) std::snprintf(notice, sizeof(notice), "Cache: <1 m (straight line)");
            else std::snprintf(notice, sizeof(notice), "Cache: %s  %s %.0f deg N", distance,
                               ::ui::menu::dashboard::compass_rose(bearing), static_cast<double>(bearing));
        }
        else std::snprintf(notice, sizeof(notice), "Cache: waiting for GPS fix");
        set_compact_label(s_map_notice_label, notice);
        lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x25170D), 0);
        lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_map_notice_panel);
        return;
    }
    if (route_deviation_mode_active() && s_route_navigation)
    {
        char notice[96]{};
        double lat = 0, lon = 0;
        const char* message = ::ui::i18n::tr("Route position unavailable");
        if (!platform::ui::device::sd_ready()) message = ::ui::i18n::tr("Route storage unavailable");
        else if (!current_fix_lat_lon(lat, lon)) message = ::ui::i18n::tr("Route: waiting for GPS");
        else
        {
            const auto view = s_route_navigation->navigation(lat, lon, now);
            if (view.status == track_sharing::RouteNavigationStatus::Ambiguous) message = ::ui::i18n::tr("Route position ambiguous");
            else if (view.status == track_sharing::RouteNavigationStatus::Arrived) message = ::ui::i18n::tr("Route end (estimated)");
            else if (view.status == track_sharing::RouteNavigationStatus::Position)
            {
                char distance[20]{};
                ::ui::menu::dashboard::format_distance(view.remaining_m, distance, sizeof(distance));
                std::snprintf(notice, sizeof(notice), ::ui::i18n::tr("Route %u%% | %s left"), view.percent, distance);
                message = notice;
            }
            else if (s_route_navigation->pending()) message = ::ui::i18n::tr("Matching route...");
        }
        ::ui::i18n::set_content_label_text_raw(s_map_notice_label, message);
        lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x25170D), 0);
        lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_map_notice_panel);
        return;
    }
    lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x25170D), 0);
    lv_obj_add_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
}

void sync_map_context_buttons(const ::ui::map::MapWorkspaceSnapshot& snapshot)
{
    if (s_location_request) return;
    if (!s_map_info_visible)
    {
        set_hidden(s_map_route_btn, true);
        set_hidden(s_map_context_rail, true);
        (void)snapshot;
        return;
    }

    const bool show_route = route_context_available();
    const uint8_t next_mask = show_route ? 0x01 : 0x00;
    bool group_dirty = next_mask != s_map_context_mask;

    set_hidden(s_map_route_btn, !show_route);
    set_hidden(s_map_context_rail, next_mask == 0);

    // Team controls are built only when its taskbar menu is opened.
    if (!s_member_buttons.empty() || s_member_list_hash != 0)
    {
        clear_member_buttons();
        s_member_list_hash = 0;
        group_dirty = true;
    }

    if (group_dirty)
    {
        s_map_context_mask = next_mask;
        rebuild_map_control_group();
    }
    (void)snapshot;
}

void sync_map_zoom_label()
{
    const auto mode = map_tools();
    const char* arrow = "";
    if (mode == MapTools::Floating) arrow = map_tools_open() ? " " LV_SYMBOL_LEFT : " " LV_SYMBOL_RIGHT;
    if (mode == MapTools::Palette) arrow = map_tools_open() ? " " LV_SYMBOL_DOWN : " " LV_SYMBOL_UP;
    char zoom_buf[12]{};
    std::snprintf(zoom_buf, sizeof(zoom_buf), "Z%d%s", static_cast<int>(current_map_zoom()), arrow);
    set_compact_label(s_map_zoom_label, zoom_buf);
}

void sync_map_control_labels(const ::ui::map::MapWorkspaceSnapshot& snapshot)
{
    if (!s_map_control_bar || !lv_obj_is_valid(s_map_control_bar))
    {
        return;
    }

    if (s_location_request)
    {
        sync_map_zoom_label();
        return;
    }

    if (!s_map_info_visible)
    {
        set_hidden(s_map_control_bar, true);
        sync_route_elevation_profile();
        sync_map_altitude_overlay();
        sync_map_context_buttons(snapshot);
        sync_map_notice_overlay();
        return;
    }

    set_hidden(s_map_control_bar, s_map_menu && map_tools() == MapTools::Palette);
    const bool team_was_visible = map_control_visible(s_map_team_btn);
    const bool team_visible = map_team_visible(snapshot.team.available);
    set_hidden(s_map_team_btn, !team_visible);
    if (!snapshot.team.available && s_team_panel_visible) close_map_menu();
    else if (team_was_visible != team_visible) rebuild_map_control_group();
    sync_route_elevation_profile();
    sync_map_altitude_overlay();

    const auto layers = ::ui::widgets::map::current_layer_state();
    (void)layers;
    refresh_map_menu_labels();
    sync_map_context_buttons(snapshot);

    sync_map_zoom_label();

    uint8_t missing_source = 0;
    if (::ui::widgets::map::take_missing_tile_notice(s_map_runtime, &missing_source))
    {
        char notice[48]{};
        std::snprintf(notice,
                      sizeof(notice),
                      "%s tile loading",
                      compact_map_source_label(missing_source));
        set_map_notice(notice, 1400);
    }

    sync_map_notice_overlay();
}

lv_obj_t* create_status_row(lv_obj_t* parent, const char* title, lv_obj_t** out_value)
{
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 18);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row,
                          LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* key = lv_label_create(row);
    lv_label_set_text(key, title);
    lv_obj_set_width(key, 76);
    lv_obj_set_style_text_font(key, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(key, lv_color_hex(0x6D5B43), 0);
    lv_label_set_long_mode(key, LV_LABEL_LONG_DOT);

    lv_obj_t* value = lv_label_create(row);
    lv_label_set_text(value, "--");
    lv_obj_set_width(value, 0);
    lv_obj_set_flex_grow(value, 1);
    lv_obj_set_style_text_font(value, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(value, lv_color_hex(0x1D160F), 0);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);

    if (out_value)
    {
        *out_value = value;
    }
    return row;
}

void refresh_gps_status_view()
{
    if (!s_root || s_projection != Projection::GpsStatus)
    {
        return;
    }

    ui_update_top_bar_battery(s_top_bar);

    const auto snapshot = gps_status_model().snapshot();
    if (!snapshot.header.valid)
    {
        set_compact_label(s_gps_status_label, "Unavailable");
        set_compact_label(s_gps_coord_label, "--");
        set_compact_label(s_gps_sat_label, "--");
        set_compact_label(s_gps_alt_label, "--");
        set_compact_label(s_gps_motion_label, "--");
        set_compact_label(s_gps_time_label, "--");
        set_compact_label(s_gps_diag_label, "No status source");
        return;
    }

    set_compact_label(s_gps_status_label, snapshot.fix_label.c_str());
    set_compact_label(s_gps_coord_label, snapshot.coordinate_label.c_str());
    set_compact_label(s_gps_sat_label, snapshot.satellite_label.c_str());

    char line[48]{};
    if (snapshot.fix_valid && snapshot.has_altitude && std::isfinite(snapshot.altitude_m))
    {
        std::snprintf(line, sizeof(line), "%.0f m", static_cast<double>(snapshot.altitude_m));
    }
    else
    {
        std::snprintf(line, sizeof(line), "--");
    }
    set_compact_label(s_gps_alt_label, line);

    if (snapshot.fix_valid)
    {
        std::snprintf(line,
                      sizeof(line),
                      "%.1f m/s %.0f deg",
                      static_cast<double>(snapshot.speed_mps),
                      static_cast<double>(snapshot.course_deg));
    }
    else
    {
        std::snprintf(line, sizeof(line), "--");
    }
    set_compact_label(s_gps_motion_label, line);
    set_compact_label(s_gps_time_label, snapshot.time_label.c_str());
    set_compact_label(s_gps_diag_label, diagnostic_label());
}

std::string trim_copy(std::string value)
{
    const auto is_space = [](unsigned char ch)
    {
        return std::isspace(ch) != 0;
    };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), [&](char ch)
                                            { return !is_space(static_cast<unsigned char>(ch)); }));
    value.erase(std::find_if(value.rbegin(), value.rend(), [&](char ch)
                             { return !is_space(static_cast<unsigned char>(ch)); })
                    .base(),
                value.end());
    return value;
}

bool ends_with_ignore_case(const std::string& value, const char* suffix)
{
    if (!suffix)
    {
        return false;
    }
    const std::size_t suffix_len = std::strlen(suffix);
    if (value.size() < suffix_len)
    {
        return false;
    }

    const std::size_t start = value.size() - suffix_len;
    for (std::size_t index = 0; index < suffix_len; ++index)
    {
        const unsigned char lhs = static_cast<unsigned char>(value[start + index]);
        const unsigned char rhs = static_cast<unsigned char>(suffix[index]);
        if (std::tolower(lhs) != std::tolower(rhs))
        {
            return false;
        }
    }
    return true;
}

bool parse_double_token(const std::string& token, double& out)
{
    char* end = nullptr;
    out = std::strtod(token.c_str(), &end);
    return end != token.c_str();
}

bool parse_attr_double(const std::string& line, const char* key, double& out)
{
    return key && ::gps::gpx::readDoubleAttribute(line, key, out);
}

std::size_t find_case_insensitive(const std::string& text,
                                  const char* needle,
                                  std::size_t start = 0)
{
    if (!needle || needle[0] == '\0')
    {
        return std::string::npos;
    }
    const std::size_t needle_len = std::strlen(needle);
    if (needle_len > text.size())
    {
        return std::string::npos;
    }
    for (std::size_t pos = start; pos + needle_len <= text.size(); ++pos)
    {
        bool match = true;
        for (std::size_t index = 0; index < needle_len; ++index)
        {
            const unsigned char lhs = static_cast<unsigned char>(text[pos + index]);
            const unsigned char rhs = static_cast<unsigned char>(needle[index]);
            if (std::tolower(lhs) != std::tolower(rhs))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return pos;
        }
    }
    return std::string::npos;
}

void extract_img_srcs(const std::string& text, std::vector<std::string>& out_urls)
{
    if (out_urls.size() >= kMaxRouteImagePoints) return;
    gps::kml::forEachImageSource(text, [&](std::string_view source)
                                 {
                                   out_urls.push_back(gps::kml::decodeImageSource(source));
                                   return out_urls.size() < kMaxRouteImagePoints; });
}

bool extract_tag_text(const std::string& line, const char* tag, std::string& out_text)
{
    out_text.clear();
    std::string open = "<";
    open += tag;
    const std::size_t open_pos = find_case_insensitive(line, open.c_str());
    if (open_pos == std::string::npos)
    {
        return false;
    }
    const std::size_t body_start = line.find('>', open_pos);
    if (body_start == std::string::npos)
    {
        return false;
    }
    std::string close = "</";
    close += tag;
    close += ">";
    const std::size_t close_pos = find_case_insensitive(line, close.c_str(), body_start + 1);
    if (close_pos == std::string::npos || close_pos <= body_start)
    {
        return false;
    }
    out_text = line.substr(body_start + 1, close_pos - body_start - 1);
    return true;
}

bool append_route_images(std::string_view url,
                         double lat,
                         double lon,
                         bool has_position)
{
    if (s_route_images.size() >= kMaxRouteImagePoints) return false;
    if (url.empty()) return true;
    RouteImagePoint image{};
    image.source_hash_valid = platform::ui::route_storage::route_image_reference_hash(url, image.source_hash);
    image.lat = lat;
    image.lon = lon;
    image.has_position = has_position && std::isfinite(lat) && std::isfinite(lon);
    return s_route_images.push_back(std::move(image));
}

void assign_route_image_paths()
{
    if (s_route_asset_id.empty())
    {
        return;
    }
    const std::string asset_root = route_asset_root_for_id(s_route_asset_id);
    for (std::size_t index = 0; index < s_route_images.size(); ++index)
    {
        char local_name[32];
        char preview_name[36];
        char view_name[34];
        const unsigned display_index = static_cast<unsigned>(index + 1);
        std::snprintf(local_name, sizeof(local_name), "/images/img-%04u.jpg", display_index);
        std::snprintf(preview_name, sizeof(preview_name), "/thumbs/thumb-%04u.bmp", display_index);
        std::snprintf(view_name, sizeof(view_name), "/views/view-%04u.bmp", display_index);
        s_route_images[index].local_path = asset_root + local_name;
        s_route_images[index].preview_path = asset_root + preview_name;
        s_route_images[index].view_path = asset_root + view_name;
    }
}

void refresh_route_image_storage_state(bool include_cache_state)
{
    assign_route_image_paths();
    for (RouteImagePoint& image : s_route_images)
    {
        ::ui::support::refreshRouteImageSourceState(image, include_cache_state);
    }
    s_route_image_saved_state_known = true;
    s_route_image_cache_state_known = include_cache_state;
}

template <typename ChunkHandler>
bool read_track_file_chunks(const char* path, ChunkHandler on_chunk)
{
    const std::string normalized = ::ui::fs::normalize_path(path);
    if (normalized.empty())
    {
        return false;
    }

    lv_fs_file_t file;
    if (lv_fs_open(&file, normalized.c_str(), LV_FS_MODE_RD) != LV_FS_RES_OK)
    {
        return false;
    }

    char buffer[kTrackFileReadBufferBytes];
    bool ok = true;
    while (true)
    {
        uint32_t bytes_read = 0;
        if (lv_fs_read(&file, buffer, sizeof(buffer), &bytes_read) != LV_FS_RES_OK)
        {
            ok = false;
            break;
        }
        if (bytes_read == 0)
        {
            break;
        }

        on_chunk(buffer, bytes_read);
    }

    lv_fs_close(&file);
    return ok;
}

template <typename LineHandler>
bool read_track_file_lines(const char* path, LineHandler on_line)
{
    std::string line;
    bool discard_line = false;
    const bool ok = read_track_file_chunks(path, [&](const char* buffer, uint32_t bytes_read)
                                           {
        for (uint32_t index = 0; index < bytes_read; ++index)
        {
            const char ch = buffer[index];
            if (ch == '\n')
            {
                if (!discard_line)
                {
                    if (!line.empty() && line.back() == '\r')
                    {
                        line.pop_back();
                    }
                    on_line(line);
                }
                line.clear();
                discard_line = false;
                continue;
            }

            if (discard_line)
            {
                continue;
            }
            if (line.size() >= kMaxTrackFileLineBytes)
            {
                line.clear();
                discard_line = true;
                continue;
            }
            line.push_back(ch);
        } });

    if (ok && !discard_line && !line.empty())
    {
        if (line.back() == '\r')
        {
            line.pop_back();
        }
        on_line(line);
    }
    return ok;
}

bool load_kml_route_images(const char* path)
{
    s_route_images.clear();
    s_route_image_strip_items.clear();
    s_route_image_strip_items_hash = 0;
    s_route_selected_image = 0;
    s_route_image_saved_state_known = false;
    s_route_image_cache_state_known = false;
    s_route_image_cache_build_running = false;
    if (!path || path[0] == '\0' || !platform::ui::device::sd_ready()) return false;

    size_t feature_start = 0;
    const track_sharing::KmlImageCallbacks callbacks{
        &feature_start,
        [](void* context)
        { *static_cast<size_t*>(context) = s_route_images.size(); },
        [](void*, std::string_view source)
        {
            if (s_route_images.size() >= kMaxRouteImagePoints || s_route_images.failed()) return false;
            return append_route_images(gps::kml::decodeImageSource(source), 0, 0, false);
        },
        [](void* context, bool located, double lat, double lon)
        {
            for (size_t i = *static_cast<size_t*>(context); i < s_route_images.size(); ++i)
            {
                s_route_images[i].has_position = located;
                s_route_images[i].lat = lat;
                s_route_images[i].lon = lon;
            }
        }};
    const bool read_ok = ::ui::support::readRouteImageKml(path, callbacks);
    if (!read_ok)
    {
        s_route_images.clear(); // incomplete XML cannot expose a partial list
        return false;
    }
    assign_route_image_paths();
    return true;
}

void build_route_elevation_samples(
    const TrackPointBuffer& points,
    ElevationSampleBuffer& out)
{
    out.clear();
    if (!out.reserve(points.size())) return;
    double distance_m = 0.0;
    const TrackOverlayPoint* previous = nullptr;
    for (const auto& point : points)
    {
        if (point.break_before) previous = nullptr;
        if (previous)
        {
            const double step = route_point_distance_m(*previous, point);
            if (std::isfinite(step))
            {
                distance_m += step;
            }
        }
        previous = &point;
        ::ui::widgets::route_elevation_profile::Sample sample{};
        sample.altitude_m = point.altitude_m;
        sample.distance_m = distance_m;
        sample.has_altitude = point.has_altitude;
        sample.break_before = point.break_before;
        out.push_back(sample);
    }
}

void downsample_track_points(TrackPointBuffer& points)
{
    if (points.size() <= kMaxTrackOverlayPoints)
    {
        return;
    }

    const std::size_t total = points.size();
    for (std::size_t index = 0; index < kMaxTrackOverlayPoints; ++index)
    {
        const std::size_t src = (index * (total - 1)) / (kMaxTrackOverlayPoints - 1);
        points[index] = points[src];
    }
    points.resize(kMaxTrackOverlayPoints);
}

void append_track_point_raw(TrackPointBuffer& out,
                            double lat,
                            double lon,
                            double altitude_m,
                            bool has_altitude)
{
    TrackOverlayPoint point{};
    point.lat = lat;
    point.lon = lon;
    point.altitude_m = altitude_m;
    point.has_altitude = has_altitude;
    out.push_back(point);
}

void append_track_point(TrackPointBuffer& out,
                        double lat,
                        double lon,
                        double altitude_m,
                        bool has_altitude)
{
    if (out.size() == kMaxTrackOverlayPoints)
    {
        // Legacy GPX/CSV readers also remain bounded, retaining both endpoints.
        for (size_t i = 1; i < kMaxTrackOverlayPoints / 2; ++i) out[i] = out[i * 2];
        out[kMaxTrackOverlayPoints / 2] = out.back();
        out.resize(kMaxTrackOverlayPoints / 2 + 1);
    }
    append_track_point_raw(out, lat, lon, altitude_m, has_altitude);
    downsample_track_points(out);
}

bool load_gpx_track_points(const char* path, TrackPointBuffer& out)
{
    out.clear();
    if (!platform::ui::device::sd_ready())
    {
        return false;
    }

    if (!out.reserve(kMaxTrackOverlayPoints)) return false;
    const bool read_ok = read_track_file_lines(path, [&out](const std::string& line)
                                               {
        if (line.find("<trkpt") != std::string::npos)
        {
            double lat = 0.0;
            double lon = 0.0;
            if (parse_attr_double(line, "lat", lat) && parse_attr_double(line, "lon", lon))
            {
                append_track_point(out, lat, lon);
            }
        } });
    return read_ok && !out.empty();
}

bool load_csv_track_points(const char* path, TrackPointBuffer& out)
{
    out.clear();
    if (!platform::ui::device::sd_ready())
    {
        return false;
    }

    if (!out.reserve(kMaxTrackOverlayPoints)) return false;
    const bool read_ok = read_track_file_lines(path, [&out](std::string line)
                                               {
        line = trim_copy(std::move(line));
        if (!line.empty())
        {
            const char first = line.front();
            if ((first >= '0' && first <= '9') || first == '-')
            {
                const std::size_t comma1 = line.find(',');
                if (comma1 != std::string::npos && comma1 > 0)
                {
                    const std::size_t comma2 = line.find(',', comma1 + 1);
                    const std::string lat_str = line.substr(0, comma1);
                    const std::string lon_str = comma2 != std::string::npos
                                                    ? line.substr(comma1 + 1, comma2 - comma1 - 1)
                                                    : line.substr(comma1 + 1);

                    double lat = 0.0;
                    double lon = 0.0;
                    if (parse_double_token(lat_str, lat) && parse_double_token(lon_str, lon))
                    {
                        append_track_point(out, lat, lon);
                    }
                }
            }
        } });
    return read_ok && !out.empty();
}

void append_route_image_overlay(::ui::map::MapOverlaySnapshot& snapshot)
{
    if (!s_route_image_strip_visible || !route_image_context_active())
    {
        return;
    }

    for (std::size_t index = 0; index < s_route_images.size(); ++index)
    {
        if (snapshot.item_count >= ::ui::map::MapOverlaySnapshot::kMaxItems)
        {
            snapshot.truncated = true;
            return;
        }

        const auto& image = s_route_images[index];
        if (!image.has_position)
        {
            continue;
        }
        auto& item = snapshot.items[snapshot.item_count++];
        item = ::ui::map::MapOverlayItem{};
        const bool selected = index == s_route_selected_image;
        item.kind = selected ? ::ui::map::MapOverlayKind::SelectedTarget
                             : ::ui::map::MapOverlayKind::RoutePoint;
        item.style = selected ? ::ui::map::MapOverlayStyle::Warning
                              : ::ui::map::MapOverlayStyle::Route;
        item.point.valid = true;
        item.point.lat = image.lat;
        item.point.lon = image.lon;
        item.selected = selected;
        item.stable_id = static_cast<uint32_t>(0x494D0000U + index);
        if (selected)
        {
            char label[24]{};
            std::snprintf(label,
                          sizeof(label),
                          "%u/%u",
                          static_cast<unsigned>(index + 1),
                          static_cast<unsigned>(s_route_images.size()));
            ::ui::copyText(item.label, label);
        }
        item.visible = true;
    }
}

void append_track_overlay(::ui::map::MapOverlaySnapshot& snapshot)
{
    if (!s_track_overlay_active || s_track_points.empty())
    {
        return;
    }

    const std::size_t available =
        snapshot.item_count < ::ui::map::MapOverlaySnapshot::kMaxItems
            ? ::ui::map::MapOverlaySnapshot::kMaxItems - snapshot.item_count
            : 0;
    if (available == 0)
    {
        snapshot.truncated = true;
        return;
    }

    const std::size_t total = s_track_points.size();
    const auto count = ::ui::support::sampleRouteSegments(
        s_track_points.data(), total, available,
        [](const TrackOverlayPoint& p)
        { return std::isfinite(p.lat) && std::isfinite(p.lon); },
        [&](const TrackOverlayPoint& point, bool connected)
        {
            auto& item = snapshot.items[snapshot.item_count++];
            item = ::ui::map::MapOverlayItem{};
            const bool is_route = s_track_overlay_kind == TrackOverlayFileKind::Route;
            item.kind = is_route ? ::ui::map::MapOverlayKind::RoutePoint
                                 : ::ui::map::MapOverlayKind::TrackPoint;
            item.style = is_route ? ::ui::map::MapOverlayStyle::Route
                                  : ::ui::map::MapOverlayStyle::Track;
            item.point.valid = true;
            item.point.lat = point.lat;
            item.point.lon = point.lon;
            item.stable_id = static_cast<uint32_t>((is_route ? 0x52540000U : 0x54520000U) + snapshot.item_count);
            item.visible = true;
            item.path_flags = uint8_t(1 | (connected ? 0 : 2));
            return true;
        });

    if (count < total)
    {
        snapshot.truncated = true;
    }
}

void keep_only_current_position_overlay(::ui::map::MapOverlaySnapshot& snapshot)
{
    const bool keep_route_points =
        s_track_overlay_active &&
        s_track_overlay_kind == TrackOverlayFileKind::Route;
    const bool keep_selected_route_image =
        keep_route_points && s_route_image_strip_visible;
    std::size_t write = 0;
    for (std::size_t read = 0; read < snapshot.item_count; ++read)
    {
        const auto& item = snapshot.items[read];
        const bool keep_item =
            item.kind == ::ui::map::MapOverlayKind::CurrentPosition ||
            // Saved places remain visible like Agenda markers and POIs when
            // map chrome is hidden; this toggle only hides transient info.
            item.kind == ::ui::map::MapOverlayKind::Geocache ||
            (item.kind == ::ui::map::MapOverlayKind::SelectedTarget &&
             item.stable_id == ::ui::map::kSearchTargetOverlayId) ||
            (keep_route_points && item.kind == ::ui::map::MapOverlayKind::RoutePoint) ||
            (keep_selected_route_image &&
             item.kind == ::ui::map::MapOverlayKind::SelectedTarget);
        if (!keep_item)
        {
            continue;
        }
        if (write != read)
        {
            snapshot.items[write] = item;
        }
        ++write;
    }
    snapshot.item_count = write;
    snapshot.truncated = false;
}

void clear_map_track_overlay()
{
    s_route_following.stop();
    clear_native_session();
    ::ui::support::RouteUiMemory::destroy(s_native_route);
    s_native_center_pending = false;
    ::ui::support::KmlNavigationMatch::destroy(s_route_navigation);
    s_track_overlay_active = false;
    s_track_points.clear();
    s_track_file.clear();
    s_track_overlay_kind = TrackOverlayFileKind::Track;
    s_track_elevation_metrics = TrackElevationMetrics{};
    s_route_elevation_samples.clear();
    s_route_elevation_work_samples.clear();
    s_route_images.clear();
    s_route_image_strip_items.clear();
    s_route_asset_id.clear();
    s_route_elevation_profile_visible = false;
    s_route_image_strip_visible = false;
    s_route_image_saved_state_known = false;
    s_route_image_cache_state_known = false;
    s_route_image_cache_build_running = false;
    s_route_selected_image = 0;
    s_route_image_strip_items_hash = 0;
    ::ui::widgets::route_image_strip::destroy(s_route_image_strip);
}

bool load_map_track_file_impl(const char* path, bool show_fail_toast)
{
    if (!path || path[0] == '\0')
    {
        return false;
    }

    TrackPointBuffer points;
    TrackElevationMetrics elevation_metrics;
    ElevationSampleBuffer elevation_samples;
    const std::string normalized = ::ui::fs::normalize_path(path);
    TrackOverlayFileKind file_kind = TrackOverlayFileKind::Track;
    s_route_following.stop();
    clear_native_session();
    ::ui::support::RouteUiMemory::destroy(s_native_route);
    ::ui::support::KmlNavigationMatch::destroy(s_route_navigation);
    ::ui::support::KmlNavigationMatch* navigation = nullptr;
    const char* native_error = nullptr;
    bool loaded = false;
    if (ends_with_ignore_case(normalized, ".tmroute"))
    {
        s_native_route = ::ui::support::RouteUiMemory::create<::ui::support::TmRouteMap>();
        loaded = s_native_route && s_native_route->begin(path);
        if (!loaded) native_error = s_native_route ? "Invalid route path" : "Not enough PSRAM for navigation";
        s_native_center_pending = loaded;
        file_kind = TrackOverlayFileKind::Route;
    }
    else if (ends_with_ignore_case(normalized, ".csv"))
    {
        loaded = load_csv_track_points(path, points);
    }
    else if (ends_with_ignore_case(normalized, ".kml"))
    {
        navigation = ::ui::support::KmlNavigationMatch::create();
        loaded = navigation && platform::ui::device::sd_ready() &&
                 ::ui::support::projectKmlRoute(path, points, elevation_samples, elevation_metrics, kMaxTrackOverlayPoints, &navigation->expected) && !points.empty();
        file_kind = TrackOverlayFileKind::Route;
    }
    else
    {
        loaded = load_gpx_track_points(path, points);
    }
    if (!loaded)
    {
        ::ui::support::KmlNavigationMatch::destroy(navigation);
        if (show_fail_toast)
        {
            set_map_notice(native_error ? native_error : "No track yet", 1500);
            request_refresh_view();
        }
        clear_map_track_overlay();
        return false;
    }

    s_track_file = path;
    s_route_navigation = navigation;
    s_track_points = std::move(points);
    s_track_overlay_active = true;
    s_track_overlay_kind = file_kind;
    s_track_elevation_metrics =
        file_kind == TrackOverlayFileKind::Route ? elevation_metrics : TrackElevationMetrics{};
    if (file_kind == TrackOverlayFileKind::Route)
    {
        s_route_elevation_samples = std::move(elevation_samples);
        s_route_asset_id = route_asset_id_for_path(path);
        if (navigation) (void)load_kml_route_images(path);
        else s_route_images.clear();
        if (s_route_images.empty())
        {
            s_route_image_strip_visible = false;
            s_route_image_strip_items_hash = 0;
            ::ui::widgets::route_image_strip::destroy(s_route_image_strip);
        }
    }
    else
    {
        s_route_elevation_samples.clear();
        s_route_images.clear();
        s_route_image_strip_items.clear();
        s_route_asset_id.clear();
        s_route_image_strip_visible = false;
        s_route_image_saved_state_known = false;
        s_route_image_cache_state_known = false;
        s_route_image_cache_build_running = false;
        s_route_selected_image = 0;
        s_route_image_strip_items_hash = 0;
        ::ui::widgets::route_image_strip::destroy(s_route_image_strip);
    }
    s_route_elevation_work_samples.clear();
    if (file_kind != TrackOverlayFileKind::Route || !route_elevation_profile_available())
    {
        s_route_elevation_profile_visible = false;
    }
    if (!s_track_points.empty())
    {
        const auto& last = s_track_points.back();
        auto& model = map_workspace_model();
        auto viewport = model.viewport();
        viewport.center_lat = last.lat;
        viewport.center_lon = last.lon;
        viewport.zoom = kDefaultTrackerZoom;
        (void)model.setViewport(viewport);
        s_map_zoom = kDefaultTrackerZoom;
        s_map_pan_x = 0;
        s_map_pan_y = 0;
    }

    set_map_notice(file_kind == TrackOverlayFileKind::Route ? "Route loaded" : "Track loaded", 1200);
    request_refresh_view();
    return true;
}

bool select_cache_at(lv_point_t point)
{
    if (!s_map_target || !s_map_target->select_overlay || !s_overlay_snapshot) return false;
    const ::ui::map::MapOverlayItem* closest = nullptr;
    int64_t best = 24 * 24 + 1;
    for (size_t index = 0; index < s_overlay_snapshot->item_count; ++index)
    {
        const auto& item = s_overlay_snapshot->items[index];
        if (item.kind != ::ui::map::MapOverlayKind::Geocache || !item.visible || !item.point.valid) continue;
        lv_point_t projected;
        if (!::ui::widgets::map::project_point(s_map_runtime, {true, item.point.lat, item.point.lon}, projected)) continue;
        const int64_t dx = int64_t(point.x) - projected.x, dy = int64_t(point.y) - projected.y;
        const auto distance = dx * dx + dy * dy;
        if (distance < best)
        {
            best = distance;
            closest = &item;
        }
    }
    if (!closest) return false;
    s_map_target->select_overlay(s_map_target->overlay_context, closest->stable_id);
    return true;
}

void map_gesture_callback(const ::ui::widgets::map::GestureEvent& event, void*)
{
    switch (event.phase)
    {
    case ::ui::widgets::map::GesturePhase::Tapped:
    {
        const auto* root = ::ui::widgets::map::widgets(s_map_runtime).root;
        if (!root) break;
        lv_area_t bounds;
        lv_obj_get_coords(root, &bounds);
        (void)select_cache_at({event.point.x - bounds.x1, event.point.y - bounds.y1});
        break;
    }
    case ::ui::widgets::map::GesturePhase::Pressed:
        s_map_drag_start_pan_x = s_map_pan_x;
        s_map_drag_start_pan_y = s_map_pan_y;
        s_map_drag_active = false;
        break;
    case ::ui::widgets::map::GesturePhase::DragBegin:
        s_map_drag_active = true;
        apply_map_drag_preview();
        break;
    case ::ui::widgets::map::GesturePhase::DragUpdate:
        s_map_drag_active = true;
        s_map_pan_x = s_map_drag_start_pan_x + event.total_dx;
        s_map_pan_y = s_map_drag_start_pan_y + event.total_dy;
        apply_map_drag_preview();
        break;
    case ::ui::widgets::map::GesturePhase::DragEnd:
    case ::ui::widgets::map::GesturePhase::Cancel:
        if (s_map_drag_active)
        {
            (void)sync_workspace_center_from_screen();
            s_map_pan_x = 0;
            s_map_pan_y = 0;
            sync_workspace_viewport_from_renderer();
            request_refresh_view();
        }
        s_map_drag_active = false;
        break;
    }
}

void apply_map_drag_preview()
{
    if (!s_root)
    {
        return;
    }

    const auto snapshot = map_workspace_model().snapshot();
    if (!snapshot.header.valid)
    {
        return;
    }

    ::ui::widgets::map::apply_model_lightweight(
        s_map_runtime,
        build_map_model(snapshot));
    sync_native_viewport();
}

void sync_map_tile_loader_pause()
{
    const auto status = platform::ui::route_storage::route_image_download_status();
    ::ui::widgets::route_image_operation::sync(status);
    const bool should_pause = status.busy;
    s_map_tile_loader_paused = should_pause;
    ::ui::widgets::map::set_loader_paused(s_map_runtime, should_pause);
}

void refresh_view()
{
    if (!s_root || s_projection != Projection::Map || !s_overlay_snapshot)
    {
        return;
    }
    sync_map_tile_loader_pause();

    ui_update_top_bar_battery(s_top_bar);
    update_map_top_bar_title();
    if (!s_location_request) update_route_deviation_state();

    sync_workspace_layers_from_renderer();
    auto snapshot = map_workspace_model().snapshot();
    (void)map_overlay_source().buildMapOverlaySnapshot(*s_overlay_snapshot);
    if (s_search_center_valid && !s_map_target && !s_target_request && !s_location_request)
    {
        // Reuse the PSRAM snapshot; reserve a visible marker for the chosen
        // search result even when ordinary POI labels are limited at this zoom.
        if (s_overlay_snapshot->item_count == ::ui::map::MapOverlaySnapshot::kMaxItems)
        {
            --s_overlay_snapshot->item_count;
            s_overlay_snapshot->truncated = true;
        }
        auto& target = s_overlay_snapshot->items[s_overlay_snapshot->item_count++];
        target = ::ui::map::MapOverlayItem{};
        target.kind = ::ui::map::MapOverlayKind::SelectedTarget;
        target.style = ::ui::map::MapOverlayStyle::Warning;
        target.point.valid = true;
        target.point.lat = s_search_target_latitude_e7 / 10000000.0;
        target.point.lon = s_search_target_longitude_e7 / 10000000.0;
        target.stable_id = ::ui::map::kSearchTargetOverlayId;
        target.selected = target.visible = true;
    }
    if (!s_map_target)
        ::geocaching::ui::shell::appendMapOverlays(*s_overlay_snapshot, snapshot.viewport.center_lat, snapshot.viewport.center_lon, current_map_zoom());
    if (s_map_target && s_overlay_snapshot->item_count < ::ui::map::MapOverlaySnapshot::kMaxItems)
    {
        auto& target = s_overlay_snapshot->items[s_overlay_snapshot->item_count++];
        target = ::ui::map::MapOverlayItem{};
        target.kind = ::ui::map::MapOverlayKind::Geocache;
        target.style = ::ui::map::MapOverlayStyle::Warning;
        target.point.valid = true;
        target.point.lat = s_map_target->latitude_e7 / 10000000.0;
        target.point.lon = s_map_target->longitude_e7 / 10000000.0;
        target.selected = target.visible = true;
        ::ui::copyText(target.label, s_map_target->name);
    }
    if (s_map_target && s_map_target->append_overlays)
        s_map_target->append_overlays(s_map_target->overlay_context, *s_overlay_snapshot);
    if (!s_location_request)
    {
        append_route_image_overlay(*s_overlay_snapshot);
        append_track_overlay(*s_overlay_snapshot);
    }
    if (!s_map_info_visible)
    {
        keep_only_current_position_overlay(*s_overlay_snapshot);
    }
    if (s_target_request) s_target_request->appendOverlay(*s_overlay_snapshot);

    if (snapshot.header.valid)
    {
        if (s_map_drag_active)
        {
            ::ui::widgets::map::apply_model_lightweight(
                s_map_runtime,
                build_map_model(snapshot));
        }
        else
        {
            ::ui::widgets::map::apply_model(s_map_runtime, build_map_model(snapshot));
        }
        if (!s_map_drag_active && commit_pending_map_pan_from_screen())
        {
            snapshot = map_workspace_model().snapshot();
            ::ui::widgets::map::apply_model(s_map_runtime, build_map_model(snapshot));
        }
        if (!s_map_drag_active)
        {
            ::ui::widgets::map::apply_overlay(s_map_runtime, *s_overlay_snapshot);
        }
    }
    else
    {
        ::ui::widgets::map::clear(s_map_runtime);
    }
    sync_map_control_labels(snapshot);
    sync_native_viewport();
    sync_native_controls();
    sync_map_route_image_strip();
}

void request_refresh_view()
{
    if (s_root) s_map_refresh.request();
}

class SharedGpsRuntimeRefreshModel final : public ::ui::screens::gps::IGpsStatusRefreshModel
{
  public:
    void refresh() override {}
};

class SharedGpsUiRefreshSink final : public ::ui::screens::gps::IGpsUiRefreshSink
{
  public:
    void onGpsRuntimeUpdated() override
    {
        if (s_projection == Projection::GpsStatus)
        {
            refresh_gps_status_view();
            return;
        }
        if (s_map_drag_active)
        {
            return;
        }
        refresh_view();
    }
};

SharedGpsRuntimeRefreshModel& gps_runtime_refresh_model()
{
    static SharedGpsRuntimeRefreshModel model;
    return model;
}

SharedGpsUiRefreshSink& gps_runtime_refresh_sink()
{
    static SharedGpsUiRefreshSink sink;
    return sink;
}

::ui::screens::gps::GpsPageRuntimePump& gps_runtime_pump()
{
    static ::ui::screens::gps::GpsPageRuntimePump pump(
        gps_runtime_refresh_model(),
        &gps_runtime_refresh_sink(),
        750);
    return pump;
}

void refresh_timer_cb(lv_timer_t* timer)
{
    (void)timer;
    gps_runtime_pump().update(sys::millis_now());
    advance_route_navigation();
    if (s_root && s_projection == Projection::Map && !s_map_target)
    {
        const auto snapshot = map_workspace_model().snapshot();
        if (::geocaching::ui::shell::pollMapOverlays(snapshot.viewport.center_lat, snapshot.viewport.center_lon, current_map_zoom()))
            request_refresh_view();
    }
}

void consume_key_event(lv_event_t* e)
{
    if (!e)
    {
        return;
    }

    lv_event_stop_bubbling(e);
    lv_event_stop_processing(e);
}

void request_open_map_help_modal()
{
    if (s_root) s_map_help_open.request();
}

lv_obj_t* create_map_control_button(lv_obj_t* parent,
                                    lv_coord_t width,
                                    const char* text,
                                    MapControlAction action);
void add_map_controls_to_group(lv_group_t* group);

void adjust_map_zoom(int delta)
{
    const int next_zoom = std::max(::ui::widgets::map::kMinZoom,
                                   std::min(s_map_zoom + delta,
                                            ::ui::widgets::map::kMaxZoom));
    if (next_zoom == s_map_zoom)
    {
        return;
    }

    (void)sync_workspace_center_from_screen();
    s_map_pan_x = 0;
    s_map_pan_y = 0;
    s_map_zoom = next_zoom;
    sync_workspace_viewport_from_renderer();
    request_refresh_view();
}

void center_map_on_self()
{
    const auto result = map_workspace_model().centerOnSelf();
    const auto snapshot = map_workspace_model().snapshot();
    const auto layers = ::ui::presentation_sources::readMapLayers();
    if (result.ok)
    {
        s_map_pan_x = 0;
        s_map_pan_y = 0;
        set_map_notice("Centered", 900);
        std::printf("[MAP][POS] center_on_self ok self_valid=%d self_lat=%.6f self_lon=%.6f viewport_lat=%.6f viewport_lon=%.6f zoom=%u map_coord=%u\n",
                    snapshot.self.valid ? 1 : 0,
                    snapshot.self.lat,
                    snapshot.self.lon,
                    snapshot.viewport.center_lat,
                    snapshot.viewport.center_lon,
                    static_cast<unsigned>(snapshot.viewport.zoom),
                    static_cast<unsigned>(layers.coord_system));
    }
    else
    {
        set_map_notice("No GPS fix", 1200);
        std::printf("[MAP][POS] center_on_self failed self_valid=%d self_lat=%.6f self_lon=%.6f status=%s map_coord=%u\n",
                    snapshot.self.valid ? 1 : 0,
                    snapshot.self.lat,
                    snapshot.self.lon,
                    snapshot.status_line.c_str(),
                    static_cast<unsigned>(layers.coord_system));
    }
    sync_workspace_viewport_from_renderer();
    request_refresh_view();
}

void select_map_layer(uint8_t next_source)
{
    ::ui::widgets::map::LayerNotice notice{};
    (void)::ui::widgets::map::set_layer_map_source(next_source, &notice);
    if (notice.has_message)
    {
        set_map_notice(notice.message, notice.duration_ms > 0 ? notice.duration_ms : 1400);
    }
    else
    {
        char text[40]{};
        std::snprintf(text,
                      sizeof(text),
                      "Base %s",
                      compact_map_source_label(next_source));
        set_map_notice(text, 900);
    }
    sync_workspace_layers_from_renderer();
    request_refresh_view();
}

void cycle_map_layer()
{
    select_map_layer(static_cast<uint8_t>((::ui::widgets::map::current_layer_state().map_source + 1U) % 3U));
}

void toggle_map_contour()
{
    ::ui::widgets::map::LayerNotice notice{};
    (void)::ui::widgets::map::toggle_layer_contour(&notice);
    const auto layer_state = ::ui::widgets::map::current_layer_state();
    if (notice.has_message)
    {
        set_map_notice(notice.message, notice.duration_ms > 0 ? notice.duration_ms : 1400);
    }
    else
    {
        set_map_notice(layer_state.contour_enabled ? "Contour on" : "Contour off", 900);
    }
    sync_workspace_layers_from_renderer();
    request_refresh_view();
}

void close_map_help_modal()
{
    s_map_help_open.cancel();
    if (!s_map_help_modal || !lv_obj_is_valid(s_map_help_modal))
    {
        s_map_help_modal = nullptr;
        s_map_help_previous_focus = nullptr;
        return;
    }

    auto* closing = s_map_help_modal;
    s_map_help_modal = nullptr;
    lv_obj_del(closing);
    if (app_g)
    {
        lv_group_remove_all_objs(app_g);
        if (s_top_bar.back_btn)
        {
            lv_group_add_obj(app_g, s_top_bar.back_btn);
        }
        add_map_controls_to_group(app_g);
        if (s_map_help_previous_focus && lv_obj_is_valid(s_map_help_previous_focus) &&
            lv_obj_get_group(s_map_help_previous_focus) == app_g)
        {
            lv_group_focus_obj(s_map_help_previous_focus);
        }
        else if (s_map_help_btn)
        {
            auto* fallback = map_tools_foldable(map_tools()) && !map_tools_open()
                                 ? lv_obj_get_parent(s_map_zoom_label)
                                 : s_map_help_btn;
            lv_group_focus_obj(fallback);
        }
    }
    s_map_help_previous_focus = nullptr;
}

void on_map_help_modal_key(lv_event_t* e)
{
    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC || key == LV_KEY_ENTER ||
        is_help_key(key))
    {
        consume_key_event(e);
        close_map_help_modal();
        return;
    }

    const bool up = key == LV_KEY_UP || key == 'w' || key == 'W';
    const bool down = key == LV_KEY_DOWN || key == 's' || key == 'S';
    if ((up || down) && s_map_help_modal && lv_obj_is_valid(s_map_help_modal))
    {
        auto* target = static_cast<lv_obj_t*>(lv_obj_get_user_data(s_map_help_modal));
        if (target && lv_obj_is_valid(target))
        {
            lv_obj_scroll_by(target, 0, up ? 18 : -18, LV_ANIM_OFF);
        }
    }

    consume_key_event(e);
}

void open_map_help_modal()
{
    if (s_map_help_modal && lv_obj_is_valid(s_map_help_modal))
    {
        close_map_help_modal();
        return;
    }
    if (!s_root || !lv_obj_is_valid(s_root))
    {
        return;
    }

    s_map_help_previous_focus = app_g ? lv_group_get_focused(app_g) : nullptr;
    const auto frame = ::ui::components::dialog_frame::create(s_root,
                                                              {"Map Help", 304, 216, [](lv_event_t*)
                                                               { close_map_help_modal(); },
                                                               on_map_help_modal_key});
    s_map_help_modal = frame.overlay;
    auto* body = frame.body;
    lv_obj_set_user_data(s_map_help_modal, body);
    auto* close = frame.close;
    lv_obj_set_style_pad_row(body, 2, 0);

    auto add_keycap = [](lv_obj_t* parent, const char* text, lv_coord_t width)
    {
        lv_obj_t* keycap = lv_label_create(parent);
        lv_obj_set_size(keycap, width, 14);
        lv_obj_set_style_bg_color(keycap, lv_color_hex(0xF8E6C3), 0);
        lv_obj_set_style_bg_opa(keycap, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(keycap, 1, 0);
        lv_obj_set_style_border_color(keycap, lv_color_hex(0x8A6E43), 0);
        lv_obj_set_style_radius(keycap, 3, 0);
        lv_obj_set_style_text_font(keycap, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(keycap, lv_color_hex(0x25170D), 0);
        lv_obj_set_style_text_align(keycap, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(keycap, LV_LABEL_LONG_CLIP);
        lv_label_set_text(keycap, text ? text : "");
        return keycap;
    };

    auto add_help_row = [&](const char* primary,
                            const char* secondary,
                            const char* description)
    {
        lv_obj_t* row = lv_obj_create(body);
        lv_obj_set_size(row, LV_PCT(100), 15);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row,
                              LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_all(row, 0, 0);
        lv_obj_set_style_pad_column(row, 3, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* keys = lv_obj_create(row);
        lv_obj_set_size(keys, 76, 15);
        lv_obj_set_flex_flow(keys, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(keys,
                              LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_bg_opa(keys, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(keys, 0, 0);
        lv_obj_set_style_pad_all(keys, 0, 0);
        lv_obj_set_style_pad_column(keys, 2, 0);
        lv_obj_clear_flag(keys, LV_OBJ_FLAG_SCROLLABLE);

        if (secondary && secondary[0] != '\0')
        {
            const lv_coord_t secondary_width =
                std::strlen(secondary) > 4 ? 48 : (std::strlen(secondary) > 2 ? 34 : 22);
            add_keycap(keys, primary, std::strlen(primary) > 2 ? 34 : 22);
            add_keycap(keys, secondary, secondary_width);
        }
        else
        {
            add_keycap(keys, primary, 72);
        }

        lv_obj_t* text = lv_label_create(row);
        lv_obj_set_width(text, 0);
        lv_obj_set_flex_grow(text, 1);
        lv_obj_set_style_text_font(text, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(text, lv_color_hex(0x3E2B18), 0);
        lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
        lv_label_set_text(text, description ? description : "");
    };

    const auto mode = map_tools();
    if (mode == MapTools::Default) add_help_row("WASD", nullptr, "Move map");
    else if (mode == MapTools::Rail) add_help_row("WASD / U", nullptr, "Move map / focus tool rail");
    else if (mode == MapTools::Palette) add_help_row("WASD / U", nullptr, "Move map / toggle tool grid");
    else add_help_row("WASD / U", nullptr, "Move map / toggle tool row");
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    add_help_row("FZXC", nullptr, "Up / left / down / right");
    add_help_row("4/5", "6", "Zoom out / in / current position");
    add_help_row("7/8", nullptr, "Change layer / open Menu");
    add_help_row("Menu", nullptr, "Search for a place");
#else
    add_help_row("C", "Pos", "Center current position");
    add_help_row("F", nullptr, "Find a place");
#endif
    add_help_row("Q", "E", "Zoom map");
    add_help_row("P", nullptr, "Show/hide route photos");
    add_help_row("L", nullptr, "Change base layer");
    add_help_row("O", "Ctr", "Toggle contour overlay");
    add_help_row("T", "Track", "Select track file");
    add_help_row("V", nullptr, "Show/hide elevation profile");
    add_help_row("I", nullptr, "Hide info, keep route");
    add_help_row("Route", nullptr, "Shown when route active");
    add_help_row("Members", nullptr, "Shown when team active");
    add_help_row("X/H", "Back", "Close help");

    lv_obj_move_foreground(s_map_help_modal);
    if (app_g)
    {
        lv_group_remove_all_objs(app_g);
        lv_group_add_obj(app_g, body);
        lv_group_add_obj(app_g, close);
        ::ui::components::dialog_frame::bind_close_shortcuts(frame, app_g);
        lv_group_focus_obj(body);
    }
}

void close_tracker_modal()
{
    s_native_controls.reset();
    if (!s_tracker_modal || !lv_obj_is_valid(s_tracker_modal))
    {
        s_tracker_modal = nullptr;
        return;
    }

    auto* closing = s_tracker_modal;
    s_tracker_modal = nullptr;
    lv_obj_del(closing);
    rebuild_map_control_group();
    if (app_g && s_map_menu_btn && lv_obj_is_valid(s_map_menu_btn))
    {
        lv_group_focus_obj(s_map_menu_btn);
    }
}

void tracker_modal_bg_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }
    if (lv_event_get_target_obj(e) == s_tracker_modal)
    {
        close_tracker_modal();
    }
}

void tracker_modal_close_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED)
    {
        close_tracker_modal();
    }
}

void tracker_modal_key_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY)
    {
        return;
    }

    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC)
    {
        consume_key_event(e);
        close_tracker_modal();
    }
}

void tracker_track_button_event_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }

    const std::uintptr_t index = reinterpret_cast<std::uintptr_t>(lv_event_get_user_data(e));
    if (index >= s_track_modal_names.size())
    {
        return;
    }

    const std::string path =
        std::string(s_select_navigation ? ::platform::ui::navigation::directory() : ::platform::ui::tracker::track_dir()) + "/" + s_track_modal_names[index];
    if (load_map_track_file_impl(path.c_str(), true))
    {
        const auto result = s_select_navigation ? ::ui::presentation_sources::setActiveRoute(path)
                                                : ::ui::presentation_sources::clearActiveRoute();
        if (!result.ok) set_map_notice(result.failure == ::ui::UiActionFailure::InvalidInput ? "Route path invalid" : "Navigation settings busy; retry", 1500);
    }
    close_tracker_modal();
}

lv_obj_t* create_tracker_modal_button(lv_obj_t* parent,
                                      const char* text,
                                      lv_event_cb_t cb,
                                      void* user_data)
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_height(btn, ::ui::page_profile::current().large_touch_hitbox ? 52 : 24);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xF8E6C3), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(0x8A6E43), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_left(btn, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_right(btn, 8, LV_PART_MAIN);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    lv_obj_add_event_cb(btn, tracker_modal_key_event_cb, LV_EVENT_KEY, nullptr);

    lv_obj_t* label = lv_label_create(btn);
    lv_obj_set_user_data(btn, label);
    lv_label_set_text(label, text ? text : "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(0x25170D), LV_PART_MAIN);
    lv_obj_center(label);
    return btn;
}

void open_tracker_modal(bool navigation)
{
    if (s_tracker_modal && lv_obj_is_valid(s_tracker_modal))
    {
        close_tracker_modal();
        return;
    }
    if (!s_root || !lv_obj_is_valid(s_root))
    {
        return;
    }
    if (!platform::ui::device::sd_ready())
    {
        set_map_notice("No SD Card", 1200);
        request_refresh_view();
        return;
    }
    s_select_navigation = navigation;

    const bool touch_layout = ::ui::page_profile::current().large_touch_hitbox;
    const auto size = ::ui::page_profile::resolve_modal_size(touch_layout ? 520 : 300,
                                                             touch_layout ? 520 : 178);
    const auto frame = ::ui::components::dialog_frame::create(s_root,
                                                              {navigation ? "Load navigation" : "Load track", size.width, size.height,
                                                               tracker_modal_close_event_cb, tracker_modal_key_event_cb});
    s_tracker_modal = frame.overlay;
    lv_obj_add_event_cb(s_tracker_modal, tracker_modal_bg_event_cb, LV_EVENT_CLICKED, nullptr);
    auto* list = frame.body;
    lv_obj_set_style_pad_row(list, touch_layout ? 6 : 2, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);

    s_track_modal_names.clear();
    if (navigation) ::platform::ui::navigation::list(s_track_modal_names, 64);
    else ::platform::ui::tracker::list_tracks(s_track_modal_names, 64);
    std::sort(s_track_modal_names.begin(), s_track_modal_names.end());

    lv_obj_t* first_focus = nullptr;
    std::vector<lv_obj_t*> focusables;
    if (s_track_modal_names.empty())
    {
        lv_obj_t* empty = lv_label_create(list);
        ::ui::i18n::set_label_text(empty, navigation ? "No saved navigation" : "No track files");
        lv_obj_set_width(empty, LV_PCT(100));
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_12, LV_PART_MAIN);
        lv_obj_set_style_text_color(empty, lv_color_hex(0x6D5B43), LV_PART_MAIN);
    }
    else
    {
        for (std::size_t index = 0; index < s_track_modal_names.size(); ++index)
        {
            lv_obj_t* btn = create_tracker_modal_button(
                list,
                s_track_modal_names[index].c_str(),
                tracker_track_button_event_cb,
                reinterpret_cast<void*>(index));
            if (!first_focus)
            {
                first_focus = btn;
            }
            focusables.push_back(btn);
        }
    }

    auto* close_btn = frame.close;
    if (!first_focus)
    {
        first_focus = close_btn;
    }
    focusables.push_back(close_btn);

    lv_obj_move_foreground(s_tracker_modal);
    if (app_g)
    {
        lv_group_remove_all_objs(app_g);
        for (lv_obj_t* obj : focusables)
        {
            if (obj)
            {
                lv_group_add_obj(app_g, obj);
            }
        }
        ::ui::components::dialog_frame::bind_close_shortcuts(frame, app_g);
        if (first_focus)
        {
            lv_group_focus_obj(first_focus);
        }
    }
}

void map_management_action(lv_event_t* event)
{
    const auto value = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    const auto action = static_cast<MapControlAction>(value & 0xFF);
    const bool unload = (value & 0x100) != 0;
    close_tracker_modal();
    if (!unload)
    {
        open_tracker_modal(action == MapControlAction::Navigation);
        return;
    }
    const auto route = ::ui::presentation_sources::readRouteSelection();
    if (action == MapControlAction::Navigation)
    {
        const bool clear = s_track_file == route.path;
        if (::ui::presentation_sources::clearActiveRoute().ok && clear) clear_map_track_overlay();
    }
    else if (!route.enabled || s_track_file != route.path) clear_map_track_overlay();
    request_refresh_view();
    open_map_management(action);
}

void native_navigation_action(lv_event_t* event)
{
    using Session = ::ui::support::NativeNavigationSession;
    const auto action = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    close_tracker_modal();
    if (!s_native_route) return;
    if (action == 0) // Replan or cancel the in-flight candidate.
    {
        if (!s_native_session)
        {
            set_map_notice("Navigation is not active", 1500);
            return;
        }
        const auto phase = s_native_session->phase();
        if (phase == Session::Phase::Replanning || phase == Session::Phase::Applying)
        {
            ::ui::support::RouteUiMemory::destroy(s_native_candidate);
            s_native_candidate_path.clear();
            s_native_session->cancelReplan();
            set_map_notice("Replan cancelled; original route kept", 1500);
        }
        else
        {
            const auto fix = platform::ui::gps::get_data();
            const bool valid = ::gps::isFreshGpsState(fix, ::ui::support::RouteFollowingSession::kMaximumFixAgeMs);
            const tmap::GeoPoint point{valid ? static_cast<int32_t>(std::llround(fix.lat * 1e7)) : 0,
                                       valid ? static_cast<int32_t>(std::llround(fix.lng * 1e7)) : 0};
            if (!valid) set_map_notice("No GPS fix", 1500);
            else if (!s_native_session->replan(point, valid, fix.age, sys::millis_now())) set_map_notice("Replan unavailable; retry", 1500);
        }
    }
    else if (action == 1) // Reload after a transient storage/parse failure.
    {
        const std::string path = s_track_file;
        (void)load_map_track_file_impl(path.c_str(), true);
    }
    else // Stop, acknowledge arrival, or close an inactive preview.
    {
        const auto route = ::ui::presentation_sources::readRouteSelection();
        const bool restore = route.enabled && s_track_file != route.path;
        if (!restore && !::ui::presentation_sources::clearActiveRoute().ok)
        {
            set_map_notice("Navigation settings busy; retry", 1500);
            return;
        }
        clear_map_track_overlay();
        if (restore) (void)load_configured_route_overlay(true);
        set_map_notice("Navigation finished", 1500);
    }
    request_refresh_view();
}

void open_map_management(MapControlAction action)
{
    close_tracker_modal();
    const bool contours = action == MapControlAction::Contour;
    const bool navigation = action == MapControlAction::Navigation;
    const auto frame = ::ui::components::dialog_frame::create(s_root,
                                                              {contours ? "Contours" : navigation ? "Navigation"
                                                                                                  : "Tracks",
                                                               304, contours ? 116 : navigation && s_native_route ? 224
                                                                                                                  : 180,
                                                               tracker_modal_close_event_cb, tracker_modal_key_event_cb});
    s_tracker_modal = frame.overlay;
    lv_obj_add_event_cb(s_tracker_modal, tracker_modal_bg_event_cb, LV_EVENT_CLICKED, nullptr);
    if (app_g) lv_group_remove_all_objs(app_g);
    lv_obj_t* first = frame.close;
    if (contours)
    {
        auto* toggle = lv_checkbox_create(frame.body);
        lv_checkbox_set_text(toggle, ::ui::i18n::tr("Show contours"));
        if (::ui::widgets::map::current_layer_state().contour_enabled) lv_obj_add_state(toggle, LV_STATE_CHECKED);
        lv_obj_add_event_cb(
            toggle, [](lv_event_t* event)
            {
                auto* toggle = static_cast<lv_obj_t*>(lv_event_get_target(event));
                if (lv_obj_has_state(toggle, LV_STATE_CHECKED) != ::ui::widgets::map::current_layer_state().contour_enabled) toggle_map_contour();
                if (::ui::widgets::map::current_layer_state().contour_enabled) lv_obj_add_state(toggle, LV_STATE_CHECKED);
                else lv_obj_clear_state(toggle, LV_STATE_CHECKED); },
            LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(toggle, tracker_modal_key_event_cb, LV_EVENT_KEY, nullptr);
        if (app_g) lv_group_add_obj(app_g, toggle);
        first = toggle;
    }
    else
    {
        const auto route = ::ui::presentation_sources::readRouteSelection();
        const bool active = navigation ? route.enabled : s_track_overlay_active && (!route.enabled || s_track_file != route.path);
        auto* label = lv_label_create(frame.body);
        ::ui::support::NativeNavigationControls::setPathLabel(
            label, "Current", navigation ? route.path : s_track_file.c_str(),
            active ? nullptr : navigation ? "No route"
                                          : "No track yet");
        lv_obj_set_width(label, LV_PCT(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        for (const bool unload : {false, true})
        {
            auto* button = create_tracker_modal_button(frame.body, ::ui::i18n::tr(unload ? "Unload" : "Load"), map_management_action,
                                                       reinterpret_cast<void*>(static_cast<uintptr_t>(action) | (unload ? 0x100 : 0)));
            lv_obj_set_height(button, ::ui::page_profile::current().filter_button_height);
            if (unload && !active) lv_obj_add_state(button, LV_STATE_DISABLED);
            else if (app_g) lv_group_add_obj(app_g, button);
            if (!unload) first = button;
        }
        if (navigation && s_native_route)
        {
            s_native_controls.status = label;
            s_native_controls.close = frame.close;
            using Session = ::ui::support::NativeNavigationSession;
            const auto phase = s_native_session ? s_native_session->phase() : Session::Phase::Stopped;
            const bool replanning = phase == Session::Phase::Replanning || phase == Session::Phase::Applying;
            const bool arrived = phase == Session::Phase::Arrived;
            auto* replan = create_tracker_modal_button(frame.body, ::ui::i18n::tr(replanning ? "Cancel replan" : phase == Session::Phase::Failed ? "Retry replan"
                                                                                                                                                 : "Replan from here"),
                                                       native_navigation_action, nullptr);
            s_native_controls.replan = replan;
            if (!s_native_session || arrived) lv_obj_add_state(replan, LV_STATE_DISABLED);
            else if (app_g) lv_group_add_obj(app_g, replan);
            auto* reload = create_tracker_modal_button(frame.body, ::ui::i18n::tr("Reload route"), native_navigation_action, reinterpret_cast<void*>(1));
            s_native_controls.reload = reload;
            if (app_g) lv_group_add_obj(app_g, reload);
            if (s_native_session && !arrived)
            {
                auto* automatic = lv_checkbox_create(frame.body);
                s_native_controls.automatic = automatic;
                lv_checkbox_set_text(automatic, ::ui::i18n::tr("Automatic replan"));
                if (s_native_session->automatic()) lv_obj_add_state(automatic, LV_STATE_CHECKED);
                lv_obj_add_event_cb(
                    automatic, [](lv_event_t* event)
                    {
                    if (s_native_session) s_native_session->setAutomatic(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(event)), LV_STATE_CHECKED)); },
                    LV_EVENT_VALUE_CHANGED, nullptr);
                lv_obj_add_event_cb(automatic, tracker_modal_key_event_cb, LV_EVENT_KEY, nullptr);
                if (app_g) lv_group_add_obj(app_g, automatic);
            }
            // Session stop remains reachable without scrolling the action list.
            auto* stop = s_native_controls.createStop(frame.panel,
                                                      ::ui::i18n::tr(arrived ? "Finish navigation" : active ? "Stop navigation"
                                                                                                            : "Close preview"),
                                                      native_navigation_action, reinterpret_cast<void*>(2), ::ui::page_profile::current().large_touch_hitbox);
            lv_obj_add_event_cb(stop, tracker_modal_key_event_cb, LV_EVENT_KEY, nullptr);
            if (app_g) lv_group_add_obj(app_g, stop);
            sync_native_controls();
        }
    }
    if (app_g)
    {
        lv_group_add_obj(app_g, frame.close);
        ::ui::components::dialog_frame::bind_close_shortcuts(frame, app_g);
        lv_group_focus_obj(first);
    }
    lv_obj_move_foreground(s_tracker_modal);
}

void show_route_context_notice()
{
    if (!route_context_available())
    {
        set_map_notice("No route", 1200);
        request_refresh_view();
        return;
    }

    if (!load_configured_route_overlay(true))
    {
        set_map_notice("Route load failed", 1500);
        request_refresh_view();
        return;
    }
    set_map_notice("Route active", 1200);
    request_refresh_view();
}

void selected_search_location(const platform::ui::map_search::Result& result, void*)
{
    auto& model = map_workspace_model();
    auto viewport = model.viewport();
    // The workspace owns WGS84; the viewport renderer applies the configured
    // display transform once. Avoid converting here and shifting the map twice.
    viewport.center_lat = result.latitude_e7 / 1e7;
    viewport.center_lon = result.longitude_e7 / 1e7;
    int selected_zoom = std::max<int>(result.minimum_zoom, std::min<int>(current_map_zoom(), result.maximum_zoom));
    while (selected_zoom >= 0 && !(result.zoom_mask & (uint32_t{1} << selected_zoom))) --selected_zoom;
    if (selected_zoom < 0)
        for (selected_zoom = 0; selected_zoom <= 18 && !(result.zoom_mask & (uint32_t{1} << selected_zoom)); ++selected_zoom)
        {
        }
    if (selected_zoom > 18) return;
    viewport.zoom = static_cast<uint8_t>(selected_zoom);
    if (!model.setViewport(viewport).ok) return;
    s_map_zoom = selected_zoom;
    s_search_center_valid = true;
    s_search_target_latitude_e7 = result.latitude_e7;
    s_search_target_longitude_e7 = result.longitude_e7;
    s_map_pan_x = s_map_pan_y = 0;
    set_map_notice(result.name, 3000);
    request_refresh_view();
}

void show_map_tools(MapTools mode, bool open)
{
    set_hidden(s_map_center_btn, !open);
    set_hidden(s_map_help_btn, !open);
    if (mode == MapTools::Palette)
    {
        set_hidden(s_map_zoom_out_btn, !open);
        set_hidden(s_map_zoom_in_btn, !open);
        set_hidden(s_map_team_btn, !map_team_visible(map_workspace_model().snapshot().team.available));
    }
    sync_map_zoom_label();
}

void toggle_map_tools(MapTools mode)
{
    const bool open = !map_tools_open();
    show_map_tools(mode, open);
    rebuild_map_control_group();
    if (!app_g) return;
    auto* first = mode == MapTools::Floating ? s_map_center_btn : s_map_zoom_out_btn;
    lv_group_focus_obj(open ? first : lv_obj_get_parent(s_map_zoom_label));
}

bool map_tool_button(lv_obj_t* obj)
{
    return map_control_visible(obj) && lv_obj_has_class(obj, &lv_button_class) &&
           lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_state(obj, LV_STATE_DISABLED);
}

bool handle_map_tool_key(uint32_t key)
{
    const auto mode = map_tools();
    if (mode == MapTools::Default || !s_map_info_visible || !s_map_control_bar) return false;
    auto* focused = app_g ? lv_group_get_focused(app_g) : nullptr;
    const bool inside = focused && lv_obj_get_parent(focused) == s_map_control_bar;
    const bool back = key == LV_KEY_ESC || key == LV_KEY_BACKSPACE;
    const bool toggle = key == 'u' || key == 'U';
    if (mode == MapTools::Rail)
    {
        if (app_g && s_top_bar.back_btn && (toggle || (inside && (back || key == LV_KEY_LEFT))))
        {
            lv_group_focus_obj(inside ? s_top_bar.back_btn : s_map_center_btn);
            return true;
        }
    }
    else if (toggle || (back && map_tools_open()))
    {
        toggle_map_tools(mode);
        return true;
    }

    // Arrows retain map panning until focus enters an active tool surface.
    // WASD always pans. The palette has two columns, the rail a single column.
    if (!inside || !map_tools_open()) return false;
    int stride = 0;
    if (mode != MapTools::Rail && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT))
        stride = key == LV_KEY_LEFT ? -1 : 1;
    if (mode != MapTools::Floating && (key == LV_KEY_UP || key == LV_KEY_DOWN))
        stride = (key == LV_KEY_UP ? -1 : 1) * (mode == MapTools::Palette ? 2 : 1);
    if (!stride) return false;
    const int step = stride < 0 ? -1 : 1;
    const int count = static_cast<int>(lv_obj_get_child_count(s_map_control_bar));
    const int index = lv_obj_get_index(focused);
    if (mode == MapTools::Palette && ((stride == -1 && index % 2 == 0) || (stride == 1 && index % 2 == 1))) return true;
    for (int i = index + step; i >= 0 && i < count; i += step)
    {
        auto* child = lv_obj_get_child(s_map_control_bar, i);
        if (!map_tool_button(child)) continue;
        stride -= step;
        if (stride == 0)
        {
            lv_group_focus_obj(child);
            break;
        }
    }
    return true;
}

void on_map_control_clicked(lv_event_t* e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
    {
        return;
    }

    const auto action = static_cast<MapControlAction>(
        reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    if (action == MapControlAction::Menu || action == MapControlAction::Team)
    {
        const bool team = action == MapControlAction::Team;
        const bool was_same = s_map_menu && s_team_panel_visible == team;
        close_map_menu();
        if (!was_same) open_map_menu(team);
        return;
    }
    if (action == MapControlAction::Layer || action == MapControlAction::LayerBack)
    {
        close_map_menu();
        open_map_menu(false, action == MapControlAction::Layer);
        if (action == MapControlAction::LayerBack && app_g && s_map_layer_btn) lv_group_focus_obj(s_map_layer_btn);
        return;
    }
    close_map_menu();
    const auto mode = map_tools();
    // Floating tools stay out for repeated adjustments. The palette is a
    // one-shot chooser and returns focus to its launcher after a command.
    if (mode == MapTools::Palette && map_tools_open() &&
        (action == MapControlAction::ZoomOut || action == MapControlAction::ZoomIn ||
         action == MapControlAction::Center || action == MapControlAction::Help))
        toggle_map_tools(mode);
    switch (action)
    {
    case MapControlAction::Tools:
        toggle_map_tools(mode);
        break;
    case MapControlAction::ZoomOut:
        adjust_map_zoom(-1);
        break;
    case MapControlAction::ZoomIn:
        adjust_map_zoom(1);
        break;
    case MapControlAction::Center:
        center_map_on_self();
        break;
    case MapControlAction::Search:
    {
        const auto viewport = map_workspace_model().viewport();
        ::ui::widgets::map::GeoPoint origin{};
        origin.lat = viewport.center_lat;
        origin.lon = viewport.center_lon;
        if (::ui::widgets::map::screen_center(s_map_runtime, origin) && origin.valid)
            (void)::ui::map_geo::inverse(origin.lat, origin.lon, ::ui::presentation_sources::readMapLayers().coord_system, origin.lat, origin.lon);
        if (!::ui::components::map_poi_search::open(s_root, origin.lat, origin.lon, selected_search_location))
            set_map_notice("Search unavailable", 2000);
        break;
    }
    case MapControlAction::Layer:
    case MapControlAction::LayerBack:
        break;
    case MapControlAction::LayerOsm:
    case MapControlAction::LayerTerrain:
    case MapControlAction::LayerSatellite:
        select_map_layer(static_cast<uint8_t>(action) - static_cast<uint8_t>(MapControlAction::LayerOsm));
        break;
    case MapControlAction::Contour:
    case MapControlAction::Tracker:
    case MapControlAction::Navigation:
        open_map_management(action);
        break;
    case MapControlAction::Team:
        break;
    case MapControlAction::Menu:
        break;
    case MapControlAction::Help:
        request_open_map_help_modal();
        break;
    case MapControlAction::Route:
        show_route_context_notice();
        break;
    case MapControlAction::TeamMember:
        break;
    case MapControlAction::PickLocation:
        consume_key_event(e);
        // Commit the rendered crosshair centre (including pending pan) before
        // asking the shared workspace model to produce a result.
        if (s_location_request && sync_workspace_center_from_screen() && map_workspace_model().pickLocation().ok)
            request_exit();
        else show_toast(::ui::i18n::tr("Invalid location"), 2000);
        break;
    case MapControlAction::CancelLocation:
        consume_key_event(e);
        request_exit();
        break;
    }
}

bool handle_route_detail_key(uint32_t key)
{
    if (!s_map_info_visible || s_location_request || !s_track_overlay_active ||
        s_track_overlay_kind != TrackOverlayFileKind::Route) return false;
    const auto mode = route_view();
    if (mode == RouteView::Native) return false;
    const bool elevation = s_route_elevation_profile_visible;
    const bool images = s_route_image_strip_visible;
    if (mode == RouteView::Layers && (key == '1' || key == '2'))
    {
        if (key == '1') toggle_route_elevation_profile();
        else toggle_map_route_image_strip();
        return true;
    }
    if (!elevation && !images) return false;
    if (mode == RouteView::Atlas && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT))
    {
        if (images) toggle_route_elevation_profile();
        else toggle_map_route_image_strip();
        return true;
    }
    if (key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return false;

    // An inline pair closes in reverse opening order. Neither switching
    // layers nor closing them selects a waypoint or moves the camera.
    if (elevation && (!images || lv_obj_has_state(s_route_elevation_profile.panel, LV_STATE_USER_1)))
        toggle_route_elevation_profile();
    else toggle_map_route_image_strip();
    return true;
}

bool handle_map_key(uint32_t key, lv_event_t* e)
{
    if (s_map_menu)
    {
        if (key == LV_KEY_RIGHT && app_g && lv_group_get_focused(app_g) == s_map_layer_btn)
        {
            consume_key_event(e);
            close_map_menu();
            open_map_menu(false, true);
            return true;
        }
        if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE || key == 'm' || key == 'M')
        {
            const bool back = s_layer_menu_visible && key != 'm' && key != 'M';
            consume_key_event(e);
            close_map_menu();
            if (back)
            {
                open_map_menu();
                if (app_g && s_map_layer_btn) lv_group_focus_obj(s_map_layer_btn);
            }
            return true;
        }
        if (key == LV_KEY_LEFT && s_layer_menu_visible)
        {
            consume_key_event(e);
            close_map_menu();
            open_map_menu();
            if (app_g && s_map_layer_btn) lv_group_focus_obj(s_map_layer_btn);
            return true;
        }
        if (app_g && (key == LV_KEY_UP || key == LV_KEY_DOWN || key == LV_KEY_LEFT || key == LV_KEY_RIGHT))
        {
            consume_key_event(e);
            if (key == LV_KEY_UP || key == LV_KEY_LEFT) lv_group_focus_prev(app_g);
            else lv_group_focus_next(app_g);
            if (auto* focused = lv_group_get_focused(app_g)) lv_obj_scroll_to_view(focused, LV_ANIM_OFF);
            return true;
        }
        return false;
    }
    if (!s_location_request && (key == 'm' || key == 'M'))
    {
        consume_key_event(e);
        open_map_menu();
        return true;
    }
    if (!s_location_request && (key == 'f' || key == 'F'))
    {
        const auto viewport = map_workspace_model().viewport();
        ::ui::widgets::map::GeoPoint origin{};
        origin.lat = viewport.center_lat;
        origin.lon = viewport.center_lon;
        if (::ui::widgets::map::screen_center(s_map_runtime, origin) && origin.valid)
            (void)::ui::map_geo::inverse(origin.lat, origin.lon, ::ui::presentation_sources::readMapLayers().coord_system, origin.lat, origin.lon);
        consume_key_event(e);
        if (!::ui::components::map_poi_search::open(s_root, origin.lat, origin.lon, selected_search_location))
            set_map_notice("Search unavailable", 2000);
        return true;
    }
    if (s_map_target && (key == 'g' || key == 'G'))
    {
        auto* root = ::ui::widgets::map::widgets(s_map_runtime).root;
        if (root && !select_cache_at({lv_obj_get_width(root) / 2, lv_obj_get_height(root) / 2}))
            set_map_notice("No cache near map center", 1200);
        consume_key_event(e);
        return true;
    }
    // Selection exposes only pan/zoom/current-position, not unrelated route,
    // track or layer dialogs which could replace the temporary selection.
    if (s_location_request)
    {
        switch (key)
        {
        case 'a':
        case 'A':
        case LV_KEY_LEFT:
        case 'd':
        case 'D':
        case LV_KEY_RIGHT:
        case 'w':
        case 'W':
        case LV_KEY_UP:
        case 's':
        case 'S':
        case LV_KEY_DOWN:
        case 'q':
        case 'Q':
        case 'e':
        case 'E':
        case 'c':
        case 'C':
            break;
        default:
            return false;
        }
    }
    if (::ui::widgets::route_image_strip::handle_key(s_route_image_strip, key))
    {
        consume_key_event(e);
        request_refresh_view();
        return true;
    }
    if (s_route_image_strip_visible && (route_view() == RouteView::Native || !s_map_info_visible) &&
        (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC))
    {
        s_route_image_strip_visible = false;
        sync_map_route_image_strip();
        set_map_notice("Images hidden", 900);
        consume_key_event(e);
        request_refresh_view();
        return true;
    }

    if (handle_map_tool_key(key) || handle_route_detail_key(key))
    {
        consume_key_event(e);
        return true;
    }
    switch (key)
    {
    case kLvglFunctionKeyF1:
        if (!is_help_key(key))
        {
            return false;
        }
        consume_key_event(e);
        request_open_map_help_modal();
        return true;
    case 'a':
    case 'A':
    case LV_KEY_LEFT:
        s_map_pan_x += gps_ui::kMapPanStep;
        break;
    case 'd':
    case 'D':
    case LV_KEY_RIGHT:
        s_map_pan_x -= gps_ui::kMapPanStep;
        break;
    case 'w':
    case 'W':
    case LV_KEY_UP:
        s_map_pan_y += gps_ui::kMapPanStep;
        break;
    case 's':
    case 'S':
    case LV_KEY_DOWN:
        s_map_pan_y -= gps_ui::kMapPanStep;
        break;
    case 'q':
    case 'Q':
        adjust_map_zoom(-1);
        consume_key_event(e);
        return true;
    case 'e':
    case 'E':
        adjust_map_zoom(1);
        consume_key_event(e);
        return true;
    case 'i':
    case 'I':
        toggle_map_info_visibility();
        consume_key_event(e);
        return true;
    case 'c':
    case 'C':
        center_map_on_self();
        consume_key_event(e);
        return true;
    case 'p':
    case 'P':
        if (route_context_available() || route_image_context_active())
        {
            toggle_map_route_image_strip();
        }
        else
        {
            center_map_on_self();
        }
        consume_key_event(e);
        return true;
    case 'l':
    case 'L':
        cycle_map_layer();
        consume_key_event(e);
        return true;
    case 'o':
    case 'O':
        toggle_map_contour();
        consume_key_event(e);
        return true;
    case 't':
    case 'T':
        open_tracker_modal();
        consume_key_event(e);
        return true;
    case 'v':
    case 'V':
        toggle_route_elevation_profile();
        consume_key_event(e);
        return true;
    case 'h':
    case 'H':
        if (!is_help_key(key))
        {
            return false;
        }
        request_open_map_help_modal();
        consume_key_event(e);
        return true;
    case 'r':
    case 'R':
        show_route_context_notice();
        consume_key_event(e);
        return true;
    default:
        return false;
    }

    sync_workspace_viewport_from_renderer();
    request_refresh_view();
    consume_key_event(e);
    return true;
}

lv_obj_t* create_map_control_button(lv_obj_t* parent,
                                    lv_coord_t width,
                                    const char* text,
                                    MapControlAction action)
{
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_size(btn, width, kMapControlButtonHeight);
    ::ui::components::bottom_bar::style_button(btn);
    lv_obj_add_event_cb(btn,
                        on_map_control_clicked,
                        LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<uintptr_t>(action)));
    bind_map_key_handler(btn);

    lv_obj_t* label = lv_label_create(btn);
    lv_obj_set_user_data(btn, label);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_center(label);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
    int slot = -1;
    switch (action)
    {
    case MapControlAction::ZoomOut:
        slot = 0;
        break;
    case MapControlAction::ZoomIn:
        slot = 1;
        break;
    case MapControlAction::Center:
        slot = 2;
        break;
    case MapControlAction::Team:
    case MapControlAction::PickLocation:
        slot = 3;
        break;
    case MapControlAction::Menu:
    case MapControlAction::CancelLocation:
        slot = 4;
        break;
    default:
        break;
    }
    // bind_button fixes positions to the five physical keys and removes
    // buttons from flex layout. Authored tool rows, grids and rails keep
    // their own geometry. The map key router already maps 4..8 to actions.
    if (slot >= 0 && map_tools() == MapTools::Default)
        ::ui::input::cardputer::softkeys::bind_button(parent, btn, slot);
#endif
    return btn;
}

void add_map_controls_to_group(lv_group_t* group)
{
    if (!group)
    {
        return;
    }
    if (s_map_menu)
    {
        const auto count = lv_obj_get_child_count(s_map_menu);
        for (uint32_t index = 0; index < count; ++index)
        {
            auto* child = lv_obj_get_child(s_map_menu, index);
            if (lv_obj_has_class(child, &lv_button_class) && lv_obj_has_flag(child, LV_OBJ_FLAG_CLICKABLE) &&
                !lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_state(child, LV_STATE_DISABLED))
                lv_group_add_obj(group, child);
        }
        if (map_control_visible(s_map_control_bar))
        {
            if (map_control_visible(s_map_team_btn)) lv_group_add_obj(group, s_map_team_btn);
            if (s_map_menu_btn) lv_group_add_obj(group, s_map_menu_btn);
        }
        return;
    }
    if (map_tools() != MapTools::Default && s_map_control_bar)
    {
        const auto count = lv_obj_get_child_count(s_map_control_bar);
        for (uint32_t i = 0; i < count; ++i)
        {
            auto* child = lv_obj_get_child(s_map_control_bar, i);
            if (map_tool_button(child)) lv_group_add_obj(group, child);
            else if (lv_obj_get_group(child) == group) lv_group_remove_obj(child);
        }
    }
    else
    {
        if (s_map_pick_btn) lv_group_add_obj(group, s_map_pick_btn);
        if (s_map_cancel_btn) lv_group_add_obj(group, s_map_cancel_btn);
        if (s_map_zoom_out_btn) lv_group_add_obj(group, s_map_zoom_out_btn);
        if (s_map_zoom_in_btn) lv_group_add_obj(group, s_map_zoom_in_btn);
        if (s_map_center_btn) lv_group_add_obj(group, s_map_center_btn);
        if (s_map_search_btn) lv_group_add_obj(group, s_map_search_btn);
        if (s_map_layer_btn) lv_group_add_obj(group, s_map_layer_btn);
        if (s_map_contour_btn) lv_group_add_obj(group, s_map_contour_btn);
        if (s_map_tracker_btn) lv_group_add_obj(group, s_map_tracker_btn);
        if (s_map_help_btn) lv_group_add_obj(group, s_map_help_btn);
        if (map_control_visible(s_map_team_btn)) lv_group_add_obj(group, s_map_team_btn);
        if (s_map_menu_btn) lv_group_add_obj(group, s_map_menu_btn);
        if (s_map_navigation_btn) lv_group_add_obj(group, s_map_navigation_btn);
    }
    if (map_control_visible(s_map_route_btn)) lv_group_add_obj(group, s_map_route_btn);
    for (lv_obj_t* member_btn : s_member_buttons)
    {
        if (map_control_visible(member_btn))
        {
            lv_group_add_obj(group, member_btn);
        }
    }
}

void close_map_menu()
{
    if (!s_map_menu) return;
    auto* menu = s_map_menu;
    const bool palette = map_tools() == MapTools::Palette;
    auto* previous = palette && lv_obj_is_valid(menu) ? static_cast<lv_obj_t*>(lv_obj_get_user_data(menu)) : nullptr;
    s_map_menu = nullptr;
    const bool team = s_team_panel_visible;
    s_team_panel_visible = false;
    s_layer_menu_visible = false;
    s_map_search_btn = s_map_layer_btn = s_map_contour_btn = s_map_tracker_btn = s_map_navigation_btn = nullptr;
    s_map_popup.reset();
    if (lv_obj_is_valid(menu)) lv_obj_del(menu);
    if (palette)
    {
        if (!s_map_info_visible)
        {
            sync_map_chrome_visibility();
            return;
        }
        set_hidden(s_map_control_bar, false);
    }
    rebuild_map_control_group();
    if (!app_g) return;
    if (map_control_visible(previous) && lv_obj_get_group(previous) == app_g) lv_group_focus_obj(previous);
    else if (map_control_visible(team ? s_map_team_btn : s_map_menu_btn)) lv_group_focus_obj(team ? s_map_team_btn : s_map_menu_btn);
}

void refresh_map_menu_labels()
{
    if (!s_map_menu) return;
    set_button_label(s_map_layer_btn, ::ui::i18n::tr("Map Layer"), "", " " LV_SYMBOL_RIGHT);
    set_button_label(s_map_contour_btn, ::ui::i18n::tr("Contours"));
}

void open_map_menu(bool team, bool layers)
{
    if (s_map_menu || s_location_request || !s_map_viewport || !lv_obj_is_valid(s_map_viewport)) return;
    if (team && !map_workspace_model().snapshot().team.available) return;
    auto* panel = s_map_menu = lv_obj_create(s_map_viewport);
    const auto mode = map_tools();
    if (mode == MapTools::Palette && app_g) lv_obj_set_user_data(panel, lv_group_get_focused(app_g));
    s_team_panel_visible = team;
    s_layer_menu_visible = layers;
    const auto width = lv_obj_get_width(s_map_viewport) - 8;
    auto item = [&](const char* text, MapControlAction action)
    {
        auto* button = create_map_control_button(panel, width - 10, ::ui::i18n::tr(text), action);
        lv_obj_set_height(button, ::ui::page_profile::current().large_touch_hitbox ? 44 : 28);
        return button;
    };
    lv_obj_t* first = nullptr;
    if (team)
    {
        ::team::ui::TeamUiSnapshot snapshot;
        if (load_team_snapshot(snapshot))
            for (const auto& member : snapshot.members)
            {
                auto* button = create_member_button(member, panel);
                if (!button) continue;
                lv_obj_set_width(button, width - 10);
                lv_obj_set_height(button, ::ui::page_profile::current().large_touch_hitbox ? 44 : 28);
                style_member_button_selected(button, member_id_for_button(member) == s_selected_member_id);
                if (!first) first = button;
            }
        if (!first)
        {
            auto* empty = lv_label_create(panel);
            ::ui::i18n::set_label_text(empty, "No team");
        }
    }
    else if (layers)
    {
        auto* back = item("Map Layer", MapControlAction::LayerBack);
        set_button_label(back, ::ui::i18n::tr("Map Layer"), LV_SYMBOL_LEFT " ");
        const auto selected = ::ui::widgets::map::current_layer_state().map_source;
        for (uint8_t source = 0; source < 3; ++source)
        {
            const char* key = source == 0 ? "OSM" : source == 1 ? "Terrain"
                                                                : "Satellite";
            auto* button = item(key, static_cast<MapControlAction>(static_cast<uint8_t>(MapControlAction::LayerOsm) + source));
            if (source == selected)
            {
                lv_obj_add_state(button, LV_STATE_CHECKED);
                set_button_label(button, ::ui::i18n::tr(key), LV_SYMBOL_OK " ");
                first = button;
            }
        }
    }
    else
    {
        s_map_contour_btn = item("Contours", MapControlAction::Contour);
        s_map_layer_btn = item("Map Layer", MapControlAction::Layer);
        s_map_search_btn = item("Search", MapControlAction::Search);
        s_map_navigation_btn = item("Navigation", MapControlAction::Navigation);
        s_map_tracker_btn = item("Tracks", MapControlAction::Tracker);
        first = s_map_contour_btn;
    }
    refresh_map_menu_labels();
    s_map_popup.init(s_map_viewport, team ? s_map_team_btn : s_map_menu_btn, panel,
                     [](void*, bool open)
                     { if (!open) close_map_menu(); },
                     nullptr, {false, false});
    s_map_popup.open();
    if (mode != MapTools::Default)
    {
        // Replace the palette in its corner without changing which tools were
        // expanded. Other layouts keep a clear gutter around the entire bar.
        if (mode == MapTools::Palette) set_hidden(s_map_control_bar, true);
        const auto right = mode == MapTools::Rail ? lv_obj_get_width(s_map_control_bar) + 12 : 4;
        const auto bottom = mode == MapTools::Floating ? map_control_bottom_inset() + 8 : 4;
        lv_obj_set_style_max_width(panel, lv_obj_get_width(s_map_viewport) - right - 4, 0);
        lv_obj_set_style_max_height(panel, lv_obj_get_height(s_map_viewport) - bottom - 4, 0);
        lv_obj_align(panel, LV_ALIGN_BOTTOM_RIGHT, -right, -bottom);
    }
    // Visible bars keep their direct actions above the dismiss surface.
    if (mode != MapTools::Palette) lv_obj_move_foreground(s_map_control_bar);
    rebuild_map_control_group();
    if (app_g && first) lv_group_focus_obj(first);
}

void arrange_map_tools(MapTools mode, const ::ui::skin::Layout& plan, lv_coord_t width)
{
    auto* bar = s_map_control_bar;
    const bool large = ::ui::page_profile::current().large_touch_hitbox;
    const int cell = large ? 64 : kMapControlButtonWideWidth;
    const int gap = std::clamp<int>(plan.gap(), 1, 4);
    lv_obj_set_style_pad_all(bar, 2, 0);
    lv_obj_set_style_pad_column(bar, gap, 0);
    lv_obj_set_style_pad_row(bar, gap, 0);
    lv_obj_set_style_radius(bar, 5, 0);
    lv_obj_set_size(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_RIGHT, -4, -4);
    if (mode == MapTools::Palette)
    {
        lv_obj_move_to_index(lv_obj_get_parent(s_map_zoom_label), 0);
        lv_obj_move_to_index(s_map_menu_btn, 1);
        lv_obj_move_foreground(s_map_team_btn);
        lv_obj_set_width(bar, 2 * cell + gap + 4);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW_WRAP);
    }
    else if (mode == MapTools::Rail)
    {
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_COLUMN);
    }
    else
    {
        // Reserve all seven cells even if the team is temporarily unavailable.
        const auto limit = (width - 12 - 4 * cell - kMapControlButtonMediumWidth - 2 * kMapControlButtonSmallWidth) / 6;
        lv_obj_set_style_pad_column(bar, std::clamp<int>(gap, 0, std::max<int>(0, limit)), 0);
    }
    const int rows = mode == MapTools::Rail ? 7 : (mode == MapTools::Palette ? 4 : 1);
    const int height = std::min<int>(large ? 44 : kMapControlButtonHeight,
                                     (lv_obj_get_height(s_map_viewport) - 12 - (rows - 1) * gap) / rows);
    const auto count = lv_obj_get_child_count(bar);
    for (uint32_t i = 0; i < count; ++i)
    {
        auto* child = lv_obj_get_child(bar, i);
        if (mode != MapTools::Floating || large) lv_obj_set_width(child, cell);
        lv_obj_set_height(child, height);
    }
    if (map_tools_foldable(mode)) show_map_tools(mode, false);
    lv_obj_update_layout(bar);
}

void create_map_control_bar(lv_obj_t* viewport)
{
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Map);
    const auto mode = map_tools();
    const lv_coord_t width = lv_obj_get_width(viewport);
    const bool narrow = width < 300;
    const lv_coord_t small = narrow ? 20 : kMapControlButtonSmallWidth;
    const lv_coord_t medium = narrow ? 28 : kMapControlButtonMediumWidth;
    const lv_coord_t wide = narrow ? 34 : kMapControlButtonWideWidth;
    const lv_coord_t zoom_width = narrow ? 20 : 24;
    const lv_coord_t pick_width = narrow ? 54 : 66;
    s_map_control_bar = ::ui::components::bottom_bar::create(viewport);
    ::ui::skin::mark_map(s_map_control_bar);
    lv_obj_set_size(s_map_control_bar, LV_PCT(100), kMapControlBarHeight);
    lv_obj_align(s_map_control_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(s_map_control_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_map_control_bar,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(s_map_control_bar, LV_OPA_90, 0);
    lv_obj_set_style_pad_top(s_map_control_bar, 2, 0);
    lv_obj_set_style_pad_bottom(s_map_control_bar, 2, 0);
    if (!plan.native())
    {
        // Reserve Team even when it is hidden. It can appear on a later refresh.
        const int controls = 2 * small + zoom_width + medium + (s_location_request ? 2 * pick_width : 3 * wide);
        const int gap_limit = (width - controls - 8) / (s_location_request ? 6 : 7);
        lv_obj_set_style_pad_column(s_map_control_bar, std::clamp<int>(plan.gap(), 0, std::max(0, gap_limit)), 0);
    }
    bind_map_key_handler(s_map_control_bar);

    s_map_zoom_out_btn = create_map_control_button(
        s_map_control_bar,
        small,
        "-",
        MapControlAction::ZoomOut);
    lv_obj_t* zoom = nullptr;
    if (map_tools_foldable(mode))
    {
        // Reuse the spacer's object budget for an interactive zoom readout.
        zoom = create_map_control_button(s_map_control_bar, wide, "", MapControlAction::Tools);
        s_map_zoom_label = static_cast<lv_obj_t*>(lv_obj_get_user_data(zoom));
    }
    else
    {
        zoom = s_map_zoom_label = lv_label_create(s_map_control_bar);
        lv_label_set_text(s_map_zoom_label, "Z7");
        lv_obj_set_width(s_map_zoom_label, zoom_width);
        lv_obj_set_style_text_font(s_map_zoom_label, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(s_map_zoom_label, lv_color_hex(0x3E2B18), 0);
        lv_obj_set_style_text_align(s_map_zoom_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(s_map_zoom_label, LV_LABEL_LONG_CLIP);
    }

    s_map_zoom_in_btn = create_map_control_button(
        s_map_control_bar,
        small,
        "+",
        MapControlAction::ZoomIn);
    lv_obj_t* spacer = nullptr;
    if (mode == MapTools::Default)
    {
        spacer = lv_obj_create(s_map_control_bar);
        lv_obj_remove_style_all(spacer);
        lv_obj_set_size(spacer, 0, 1);
        lv_obj_set_flex_grow(spacer, 1);
        lv_obj_clear_flag(spacer, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(spacer, LV_OBJ_FLAG_SCROLLABLE);
    }
    s_map_center_btn = create_map_control_button(
        s_map_control_bar,
        medium,
        "Pos",
        MapControlAction::Center);
    if (s_location_request)
    {
        s_map_pick_btn = create_map_control_button(s_map_control_bar, pick_width, ::ui::i18n::tr("Pick"), MapControlAction::PickLocation);
        s_map_cancel_btn = create_map_control_button(s_map_control_bar, pick_width, ::ui::i18n::tr("Cancel"), MapControlAction::CancelLocation);
    }
    else
    {
        s_map_help_btn = create_map_control_button(
            s_map_control_bar,
            wide,
            ::ui::i18n::tr("Help"),
            MapControlAction::Help);
        s_map_team_btn = create_map_control_button(
            s_map_control_bar, wide, ::ui::i18n::tr("Team"), MapControlAction::Team);
        set_hidden(s_map_team_btn, !map_workspace_model().snapshot().team.available);
        s_map_menu_btn = create_map_control_button(
            s_map_control_bar, wide, ::ui::i18n::tr("Menu"), MapControlAction::Menu);
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        if (mode == MapTools::Default)
        {
            lv_obj_add_flag(s_map_help_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_map_zoom_label, LV_OBJ_FLAG_HIDDEN);
        }
#endif
    }
    if (plan.reverse())
    {
        // Move the group as a unit. Minus/plus and the picker keep their polarity.
        if (spacer) lv_obj_move_foreground(spacer);
        lv_obj_move_foreground(s_map_zoom_out_btn);
        lv_obj_move_foreground(zoom);
        lv_obj_move_foreground(s_map_zoom_in_btn);
    }
    if (mode != MapTools::Default) arrange_map_tools(mode, plan, width);
    lv_obj_move_foreground(s_map_control_bar);
}

void create_map_altitude_overlay(lv_obj_t* viewport)
{
    s_map_altitude_panel = lv_obj_create(viewport);
    lv_obj_set_size(s_map_altitude_panel, kMapAltitudePanelWidth, kMapAltitudePanelHeight);
    lv_obj_align(s_map_altitude_panel,
                 LV_ALIGN_BOTTOM_LEFT,
                 4,
                 -(kMapControlBarHeight + 4));
    lv_obj_add_flag(s_map_altitude_panel, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_bg_color(s_map_altitude_panel, lv_color_hex(0x25170D), 0);
    lv_obj_set_style_bg_opa(s_map_altitude_panel, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_map_altitude_panel, 0, 0);
    lv_obj_set_style_radius(s_map_altitude_panel, 4, 0);
    lv_obj_set_style_pad_left(s_map_altitude_panel, 5, 0);
    lv_obj_set_style_pad_right(s_map_altitude_panel, 5, 0);
    lv_obj_set_style_pad_top(s_map_altitude_panel, 1, 0);
    lv_obj_set_style_pad_bottom(s_map_altitude_panel, 1, 0);
    lv_obj_clear_flag(s_map_altitude_panel, LV_OBJ_FLAG_SCROLLABLE);
    bind_map_key_handler(s_map_altitude_panel);

    s_map_altitude_label = lv_label_create(s_map_altitude_panel);
    lv_label_set_text(s_map_altitude_label, "Alt --");
    lv_obj_set_width(s_map_altitude_label, kMapAltitudePanelWidth - 10);
    lv_obj_set_style_text_font(s_map_altitude_label, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_map_altitude_label, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_text_align(s_map_altitude_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s_map_altitude_label, LV_LABEL_LONG_CLIP);
    lv_obj_center(s_map_altitude_label);
    lv_obj_move_foreground(s_map_altitude_panel);
}

void create_route_elevation_profile_overlay(lv_obj_t* viewport)
{
    ::ui::widgets::route_elevation_profile::create(
        viewport,
        s_route_elevation_profile,
        route_elevation_profile_config());
    if (s_route_elevation_profile.panel && lv_obj_is_valid(s_route_elevation_profile.panel))
    {
        lv_obj_align(s_route_elevation_profile.panel,
                     LV_ALIGN_BOTTOM_MID,
                     0,
                     -(kMapControlBarHeight + kRouteElevationPanelInset));
        bind_map_key_handler(s_route_elevation_profile.panel);
    }
}

void create_map_notice_overlay(lv_obj_t* viewport)
{
    s_map_notice_panel = lv_obj_create(viewport);
    lv_obj_set_size(s_map_notice_panel, LV_SIZE_CONTENT, 24);
    lv_obj_align(s_map_notice_panel, LV_ALIGN_TOP_LEFT, 4, 4);
    lv_obj_add_flag(s_map_notice_panel, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_flag(s_map_notice_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(s_map_notice_panel, lv_color_hex(0x25170D), 0);
    lv_obj_set_style_bg_opa(s_map_notice_panel, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_map_notice_panel, 0, 0);
    lv_obj_set_style_radius(s_map_notice_panel, 4, 0);
    lv_obj_set_style_pad_left(s_map_notice_panel, 6, 0);
    lv_obj_set_style_pad_right(s_map_notice_panel, 6, 0);
    lv_obj_set_style_pad_top(s_map_notice_panel, 2, 0);
    lv_obj_set_style_pad_bottom(s_map_notice_panel, 2, 0);
    lv_obj_clear_flag(s_map_notice_panel, LV_OBJ_FLAG_SCROLLABLE);
    bind_map_key_handler(s_map_notice_panel);

    s_map_notice_label = lv_label_create(s_map_notice_panel);
    lv_label_set_text(s_map_notice_label, "");
    lv_obj_set_width(s_map_notice_label, 154);
    lv_obj_set_style_text_font(s_map_notice_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_map_notice_label, lv_color_hex(0xFFF3DF), 0);
    lv_label_set_long_mode(s_map_notice_label, LV_LABEL_LONG_DOT);
    lv_obj_center(s_map_notice_label);
}

void create_map_context_rail(lv_obj_t* viewport)
{
    s_map_context_rail = lv_obj_create(viewport);
    lv_obj_set_size(s_map_context_rail, kMapSideRailWidth + 4, LV_SIZE_CONTENT);
    const auto inset = map_tools() == MapTools::Rail ? lv_obj_get_width(s_map_control_bar) + 8 : 3;
    lv_obj_align(s_map_context_rail, LV_ALIGN_TOP_RIGHT, -inset, 4);
    lv_obj_set_flex_flow(s_map_context_rail, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_map_context_rail,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_color(s_map_context_rail, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_bg_opa(s_map_context_rail, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_map_context_rail, 1, 0);
    lv_obj_set_style_border_color(s_map_context_rail, lv_color_hex(0xB3915D), 0);
    lv_obj_set_style_radius(s_map_context_rail, 4, 0);
    lv_obj_set_style_pad_all(s_map_context_rail, 3, 0);
    lv_obj_set_style_pad_row(s_map_context_rail, 3, 0);
    lv_obj_clear_flag(s_map_context_rail, LV_OBJ_FLAG_SCROLLABLE);
    bind_map_key_handler(s_map_context_rail);

    s_map_route_btn = create_map_control_button(
        s_map_context_rail,
        kMapControlButtonWideWidth,
        "Route",
        MapControlAction::Route);
    set_hidden(s_map_route_btn, true);
    set_hidden(s_map_context_rail, true);
    lv_obj_move_foreground(s_map_context_rail);
}

void on_back(void*)
{
    request_exit();
}

// Keep the live labels owned by refresh_gps_status_view. The panel remembers
// only which instruments to show; changing pages never copies a receiver fix.
enum class GpsView : uint8_t
{
    Native,
    Inspect,
    Instruments,
    Console
};

GpsView gps_view()
{
    return static_cast<GpsView>(::ui::skin::layout(::ui::skin::Route::Gps).interaction());
}

lv_obj_t* gps_panel()
{
    return lv_obj_get_parent(lv_obj_get_parent(s_gps_status_label));
}

unsigned gps_selection()
{
    return static_cast<unsigned>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(gps_panel())));
}

void gps_instrument(lv_obj_t* value, bool expand, bool centered)
{
    auto* row = lv_obj_get_parent(value);
    auto* key = lv_obj_get_child_by_type(row, 0, &lv_label_class);
    lv_obj_set_height(row, expand ? (centered ? 60 : 44) : 21);
    lv_obj_set_flex_flow(row, expand ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_row(row, 0, 0);
    lv_obj_set_style_pad_ver(row, expand ? (centered ? 9 : 3) : 0, 0);
    lv_obj_set_width(key, expand ? LV_PCT(100) : 66);
    lv_obj_set_style_text_align(key, centered ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_flex_grow(value, expand ? 0 : 1);
    lv_obj_set_width(value, expand ? LV_PCT(100) : 0);
    lv_obj_set_style_text_align(value, centered ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(value, expand ? &lv_font_montserrat_14 : &lv_font_montserrat_12, 0);
}

void select_gps_instrument(unsigned selected)
{
    const auto mode = gps_view();
    lv_obj_set_user_data(gps_panel(), reinterpret_cast<void*>(static_cast<uintptr_t>(selected)));
    auto* coord = lv_obj_get_parent(s_gps_coord_label);
    auto* sat = lv_obj_get_parent(s_gps_sat_label);
    if (mode == GpsView::Console)
    {
        unsigned index = 0;
        for (auto* value : {s_gps_coord_label, s_gps_sat_label, s_gps_alt_label,
                            s_gps_motion_label, s_gps_time_label, s_gps_diag_label})
        {
            const bool active = ++index == selected;
            auto* row = lv_obj_get_parent(value);
            if (active == lv_obj_has_state(row, LV_STATE_CHECKED)) continue;
            lv_obj_set_state(row, LV_STATE_CHECKED, active);
            gps_instrument(value, active, false);
        }
        return;
    }

    const bool inspect = mode == GpsView::Inspect;
    if (inspect)
    {
        lv_label_set_text_static(lv_obj_get_child_by_type(coord, 0, &lv_label_class),
                                 selected == 1 ? LV_SYMBOL_DOWN " Coord" : LV_SYMBOL_RIGHT " Coord");
        lv_label_set_text_static(lv_obj_get_child_by_type(sat, 0, &lv_label_class),
                                 selected == 2 ? LV_SYMBOL_DOWN " Sat" : LV_SYMBOL_RIGHT " Sat");
    }
    set_hidden(coord, !inspect && selected != 1);
    set_hidden(sat, !inspect && selected != 2);
    lv_obj_set_state(coord, LV_STATE_CHECKED, selected == 1);
    lv_obj_set_state(sat, LV_STATE_CHECKED, selected == 2);
    set_hidden(lv_obj_get_parent(s_gps_alt_label), selected != 1);
    set_hidden(lv_obj_get_parent(s_gps_motion_label), selected != 1);
    set_hidden(lv_obj_get_parent(s_gps_diag_label), selected != 2);
}

void gps_instrument_clicked(lv_event_t* event)
{
    unsigned selected = static_cast<unsigned>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    if (gps_view() == GpsView::Instruments) selected = 3 - gps_selection();
    else if (gps_view() == GpsView::Inspect && selected == gps_selection()) selected = 0;
    select_gps_instrument(selected);
}

bool gps_instrument_key(uint32_t key)
{
    const auto mode = gps_view();
    if (mode == GpsView::Native || !s_gps_status_label) return false;
    const unsigned current = gps_selection();
    const unsigned count = mode == GpsView::Console ? 6 : 2;
    if (key >= '1' && key < '1' + count)
        select_gps_instrument(key - '0');
    else if (key == LV_KEY_ENTER && mode == GpsView::Inspect)
        select_gps_instrument(current ? 0 : 1);
    else if (key == LV_KEY_UP || key == LV_KEY_LEFT)
        select_gps_instrument(current <= 1 ? count : current - 1);
    else if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT || key == LV_KEY_ENTER)
        select_gps_instrument(current >= count ? 1 : current + 1);
    else return false;
    return true;
}

void root_key_event_cb(lv_event_t* e)
{
    const uint32_t key = lv_event_get_key(e);
    if (s_projection == Projection::Map && handle_map_key(key, e))
    {
        return;
    }
    if (s_projection == Projection::GpsStatus && lv_event_get_target(e) != s_top_bar.back_btn &&
        gps_instrument_key(key))
    {
        consume_key_event(e);
        return;
    }
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_ESC)
    {
        consume_key_event(e);
        request_exit();
    }
}

void clear_gps_status_labels()
{
    s_gps_status_label = nullptr;
    s_gps_coord_label = nullptr;
    s_gps_sat_label = nullptr;
    s_gps_alt_label = nullptr;
    s_gps_motion_label = nullptr;
    s_gps_time_label = nullptr;
    s_gps_diag_label = nullptr;
}

void configure_gps_instruments(lv_obj_t* panel, const ::ui::skin::Layout& plan)
{
    const auto mode = gps_view();
    ::ui::skin::mark_input_panel(panel);
    lv_obj_set_style_outline_width(panel, 0, LV_STATE_FOCUS_KEY);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLL_WITH_ARROW);
    lv_obj_set_style_pad_row(panel, mode == GpsView::Console ? 1 : std::min<int>(4, 2 + plan.gap()), 0);
    auto* fix = lv_obj_get_parent(s_gps_status_label);
    lv_obj_set_height(fix, mode == GpsView::Console ? 23 : 27);
    lv_obj_set_style_pad_hor(fix, 6, 0);
    lv_obj_set_style_bg_opa(fix, LV_OPA_COVER, 0);
    ::ui::skin::mark_header(fix);
    lv_obj_set_style_text_font(s_gps_status_label, &lv_font_montserrat_14, 0);

    // In inspect mode Alt and Motion belong immediately below Coord.
    auto* sat = lv_obj_get_parent(s_gps_sat_label);
    if (mode == GpsView::Inspect) lv_obj_move_to_index(sat, 4);
    unsigned index = 0;
    for (auto* value : {s_gps_coord_label, s_gps_sat_label, s_gps_alt_label,
                        s_gps_motion_label, s_gps_time_label, s_gps_diag_label})
    {
        ++index;
        auto* row = lv_obj_get_parent(value);
        const bool action = index <= 2 || mode == GpsView::Console;
        lv_obj_set_style_pad_hor(row, action ? 6 : 12, 0);
        lv_obj_set_height(row, mode == GpsView::Console ? 21 : (action ? 32 : 22));
        if (!action) continue;
        ::ui::skin::mark_card(row);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, gps_instrument_clicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(static_cast<uintptr_t>(index)));
        auto* title = lv_obj_get_child_by_type(row, 0, &lv_label_class);
        // Static titles must never be modified in place by LV_LABEL_LONG_DOT.
        lv_label_set_long_mode(title, LV_LABEL_LONG_CLIP);
        if (mode == GpsView::Instruments)
        {
            gps_instrument(value, true, true);
            lv_label_set_text_static(title, index == 1 ? LV_SYMBOL_LEFT "   1/2  Position   " LV_SYMBOL_RIGHT
                                                       : LV_SYMBOL_LEFT "   2/2  Satellites   " LV_SYMBOL_RIGHT);
        }
        else if (mode == GpsView::Console)
        {
            const char* names[] = {"Coord", "Sat", "Alt", "Motion", "Time", "Diag"};
            lv_label_set_text_fmt(title, "%u  %s", index, names[index - 1]);
            lv_obj_set_width(title, 66);
        }
    }
    select_gps_instrument(1);
    if (app_g)
    {
        lv_obj_add_event_cb(panel, root_key_event_cb, LV_EVENT_KEY, nullptr);
        lv_group_add_obj(app_g, panel);
        lv_group_focus_obj(panel);
        lv_group_set_editing(app_g, true);
    }
}

void create_gps_status_content(lv_obj_t* content)
{
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Gps);
    lv_obj_t* panel = lv_obj_create(content);
    lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(panel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_pad_left(panel, 10, 0);
    lv_obj_set_style_pad_right(panel, 10, 0);
    lv_obj_set_style_pad_top(panel, 5, 0);
    lv_obj_set_style_pad_bottom(panel, 4, 0);
    lv_obj_set_style_pad_row(panel, plan.native() ? 2 : 0, 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    auto* fix = create_status_row(panel, "Fix", &s_gps_status_label);
    auto* coords = create_status_row(panel, "Coord", &s_gps_coord_label);
    auto* sats = create_status_row(panel, "Sat", &s_gps_sat_label);
    create_status_row(panel, "Alt", &s_gps_alt_label);
    create_status_row(panel, "Motion", &s_gps_motion_label);
    create_status_row(panel, "Time", &s_gps_time_label);
    create_status_row(panel, "Diag", &s_gps_diag_label);
    if (plan.interaction()) configure_gps_instruments(panel, plan);
    else if (!plan.native())
    {
        if (plan.reverse())
        {
            lv_obj_move_to_index(coords, 0);
            lv_obj_move_to_index(sats, 1);
        }
        lv_obj_set_style_margin_bottom(plan.reverse() ? sats : fix, plan.gap(), 0);
    }

    refresh_gps_status_view();
}

void create_map_content(lv_obj_t* content)
{
    lv_obj_t* viewport = lv_obj_create(content);
    s_map_viewport = viewport;
    lv_obj_set_size(viewport, LV_PCT(100), 0);
    lv_obj_set_flex_grow(viewport, 1);
    lv_obj_set_style_bg_color(viewport, lv_color_hex(0xEAD9B2), 0);
    lv_obj_set_style_bg_opa(viewport, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(viewport, 0, 0);
    lv_obj_set_style_radius(viewport, 0, 0);
    lv_obj_set_style_pad_all(viewport, 0, 0);
    lv_obj_clear_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);
    bind_map_key_handler(viewport);

    const auto map_widgets = ::ui::widgets::map::create(s_map_runtime, viewport, 180);
    ::ui::widgets::map::set_gesture_callback(s_map_runtime, map_gesture_callback, nullptr);
    ::ui::widgets::map::set_gesture_enabled(s_map_runtime, true);
    sync_map_tile_loader_pause();
    lv_obj_update_layout(content);
    lv_obj_update_layout(viewport);
    ::ui::widgets::map::set_size(s_map_runtime,
                                 lv_obj_get_content_width(viewport),
                                 lv_obj_get_content_height(viewport));
    if (map_widgets.root)
    {
        lv_obj_align(map_widgets.root, LV_ALIGN_CENTER, 0, 0);
        bind_map_key_handler(map_widgets.root);
        // Live layers belong to the full map. Pickers have their own scope.
        if (!s_location_request)
            s_network_layers.mount(
                map_widgets.root, &s_map_runtime,
                [](void* context, double latitude, double longitude, lv_point_t& point)
                { return ::ui::widgets::map::project_point(*static_cast<::ui::widgets::map::Runtime*>(context), {true, latitude, longitude}, point); });
    }
    create_map_control_bar(viewport);
    if (s_location_request)
    {
        // The crosshair is a viewport sibling, not part of the panned tile or
        // annotation layer. It never owns or requests map tiles.
        auto* crosshair = lv_obj_create(viewport);
        lv_obj_remove_style_all(crosshair);
        lv_obj_set_size(crosshair, 22, 22);
        lv_obj_center(crosshair);
        lv_obj_remove_flag(crosshair, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(crosshair, LV_OBJ_FLAG_SCROLLABLE);
        for (unsigned axis = 0; axis < 2; ++axis)
        {
            auto* line = lv_obj_create(crosshair);
            lv_obj_remove_style_all(line);
            lv_obj_set_size(line, axis ? 2 : 22, axis ? 22 : 2);
            lv_obj_set_style_bg_color(line, lv_color_hex(0x6B4A1E), 0);
            lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
            lv_obj_center(line);
            lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(line, LV_OBJ_FLAG_SCROLLABLE);
        }
        refresh_view();
        return;
    }
    create_map_altitude_overlay(viewport);
    create_route_elevation_profile_overlay(viewport);
    create_map_notice_overlay(viewport);
    create_map_context_rail(viewport);

    if (!s_target_request && !s_map_target && route_context_available())
    {
        (void)load_configured_route_overlay(false);
    }
    refresh_view();
}

} // namespace

namespace gps::ui::runtime
{

void set_marker_binding(const ::ui::map::MapMarkerBinding* binding)
{
    ::ui::widgets::map::set_marker_binding(s_map_runtime, binding);
}

bool is_available()
{
    return platform::ui::device::gps_supported();
}

uint32_t selected_map_member_id()
{
    return s_selected_member_id;
}

bool load_map_track_file(const char* path, bool show_fail_toast)
{
    return load_map_track_file_impl(path, show_fail_toast);
}

void enter(const shell::Host* host, lv_obj_t* parent, shell::Projection projection,
           ::ui::map::MapLocationRequest* location, ::ui::map::MapTargetRequest* target)
{
    if (location) location->result = {0.0, 0.0, ::ui::map::MapLocationSelectionState::Cancelled};
    if (target) target->entered = false;
    if (target && (location || projection != Projection::Map || !target->valid())) return;
    if (projection == Projection::Map && !ensure_overlay_snapshot())
    {
        return;
    }
    if (target && !target->focus(map_workspace_model(), gps_ui::kDefaultZoom).ok)
    {
        release_overlay_snapshot();
        return;
    }

    if (!s_gps_power_lease_active)
    {
        platform::ui::gps::acquire_power_lease(projection == Projection::GpsStatus ? "lvgl-gps" : "lvgl-map");
        s_gps_power_lease_active = true;
    }
    s_host = host;
    s_location_request = projection == Projection::Map ? location : nullptr;
    s_target_request = target;
    s_projection = projection;
    if (projection == Projection::Map && !s_map_target) ::geocaching::ui::shell::beginMapOverlays();
    clear_gps_status_labels();
    clear_map_controls();
    if (s_projection == Projection::Map)
    {
        s_map_info_visible = true;
    }
    if (s_projection == Projection::Map && !s_map_view_initialized)
    {
        s_map_zoom = kCardputerZeroMapDefaultZoom;
        s_map_pan_x = 0;
        s_map_pan_y = 0;
        s_map_view_initialized = true;
    }
    if (s_projection == Projection::Map)
    {
        if (s_target_request)
        {
            s_map_zoom = map_workspace_model().viewport().zoom;
            s_map_pan_x = s_map_pan_y = 0;
        }
        else
        {
            sync_workspace_viewport_from_renderer();
        }
        if (s_location_request)
        {
            auto& model = map_workspace_model();
            if (location->has_initial_viewport)
            {
                auto initial = location->initial_viewport;
                if (::ui::map_geo::valid(initial.center_lat, initial.center_lon))
                {
                    if (initial.zoom == 0) initial.zoom = gps_ui::kDefaultZoom;
                    (void)model.setViewport(initial);
                    s_map_zoom = initial.zoom;
                    s_map_pan_x = s_map_pan_y = 0;
                }
            }
            if (model.beginLocationSelection().ok) location->result = model.locationSelection();
        }
    }

    lv_group_t* prev_group = lv_group_get_default();
    set_default_group(nullptr);

    s_root = lv_obj_create(parent);
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(s_root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_style_pad_row(s_root, 0, 0);
    lv_obj_clear_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_root, root_key_event_cb, LV_EVENT_KEY, nullptr);

    ::ui::widgets::TopBarConfig top_bar_config{};
    top_bar_config.height = ::ui::page_profile::current().top_bar_height;
    ::ui::widgets::top_bar_init(s_top_bar, s_root, top_bar_config);
    ::ui::widgets::top_bar_set_title(
        s_top_bar,
        ::ui::i18n::tr(s_location_request ? "Choose on map" : (s_projection == Projection::GpsStatus ? "GPS" : "Map")));
    ::ui::widgets::top_bar_set_back_callback(s_top_bar, on_back, nullptr);
    if (s_top_bar.back_btn)
    {
        lv_obj_add_event_cb(s_top_bar.back_btn, root_key_event_cb, LV_EVENT_KEY, nullptr);
    }
    ui_update_top_bar_battery(s_top_bar);

    if (app_g && s_top_bar.back_btn)
    {
        lv_group_remove_all_objs(app_g);
        lv_group_add_obj(app_g, s_top_bar.back_btn);
        lv_group_focus_obj(s_top_bar.back_btn);
        set_default_group(app_g);
        lv_group_set_editing(app_g, false);
    }
    else
    {
        set_default_group(prev_group);
    }

    lv_obj_t* content = lv_obj_create(s_root);
    lv_obj_set_size(content, LV_PCT(100), 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_style_pad_row(content, 0, 0);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);

    if (s_projection == Projection::GpsStatus)
    {
        create_gps_status_content(content);
    }
    else
    {
        create_map_content(content);
        if (app_g)
        {
            add_map_controls_to_group(app_g);
            if (s_map_pick_btn) lv_group_focus_obj(s_map_pick_btn);
        }
    }
    gps_runtime_pump().setActive(true);
    if (s_target_request) s_target_request->entered = true;
    if (!s_timer)
    {
        s_timer = lv_timer_create(refresh_timer_cb, ::ui::geocaching::LocalMapOverlay::kPollIntervalMs, nullptr);
    }
}

bool enter_target(const shell::Host* host, lv_obj_t* parent, const MapTarget& target)
{
    if (!parent || s_root || target.latitude_e7 < -900000000 || target.latitude_e7 > 900000000 ||
        target.longitude_e7 < -1800000000 || target.longitude_e7 >= 1800000000 || !is_available()) return false;
    s_map_target = &target;
    enter(host, parent, shell::Projection::Map);
    if (!s_root)
    {
        s_map_target = nullptr;
        return false;
    }
    auto viewport = map_workspace_model().viewport();
    viewport.center_lat = target.latitude_e7 / 10000000.0;
    viewport.center_lon = target.longitude_e7 / 10000000.0;
    viewport.zoom = current_map_zoom();
    (void)map_workspace_model().setViewport(viewport);
    s_map_pan_x = s_map_pan_y = 0;
    set_map_notice("Tap cache or G near map center", 3500);
    refresh_view();
    return true;
}

void exit(lv_obj_t* parent)
{
    ::geocaching::ui::shell::endMapOverlays();
    (void)parent;
    s_map_target = nullptr;
    if (s_target_request) s_target_request->entered = false;
    s_target_request = nullptr;

    if (s_location_request)
    {
        auto& model = map_workspace_model();
        if (model.locationSelection().state == ::ui::map::MapLocationSelectionState::Selecting)
            (void)model.cancelLocationSelection();
        s_location_request->result = model.locationSelection();
        s_location_request = nullptr;
    }

    if (s_timer)
    {
        lv_timer_del(s_timer);
        s_timer = nullptr;
    }
    gps_runtime_pump().setActive(false);
    if (s_projection == Projection::Map)
    {
        s_network_layers.reset();
        ::ui::widgets::map::destroy(s_map_runtime);
        release_overlay_snapshot();
    }
    s_map_tile_loader_paused = false;
    clear_gps_status_labels();
    clear_map_controls();
    if (s_root)
    {
        auto* closing = s_root;
        s_root = nullptr;
        lv_obj_del(closing);
    }
    // The LVGL object tree owns every label in the top bar. Clear this
    // non-owning view immediately after deleting the tree so a stale callback
    // cannot bind or render through a freed label.
    s_top_bar = {};
    const bool was_gps_status = s_projection == Projection::GpsStatus;
    s_host = nullptr;
    s_projection = Projection::Map;
    if (s_gps_power_lease_active)
    {
        platform::ui::gps::release_power_lease(was_gps_status ? "lvgl-gps" : "lvgl-map");
        s_gps_power_lease_active = false;
    }
}

} // namespace gps::ui::runtime
