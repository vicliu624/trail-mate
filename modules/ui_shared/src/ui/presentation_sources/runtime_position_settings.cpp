#include "ui/presentation_sources/runtime_position_settings.h"

#include "app/app_facade_access.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/tracker_runtime.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace ui::presentation_sources
{
namespace
{

enum class Key : uint8_t
{
    Enabled,
    Baud,
    Probe,
    Profile,
    Rxm,
    Gnss,
    Nmea,
    Mode,
    Satellites,
    Strategy,
    Interval,
    Altitude,
    Coordinates,
    ExternalRate,
    ExternalSentences,
    MapSource,
    MapCoordinates,
    Contour,
    Track,
    TrackInterval,
    TrackFormat,
    Unknown,
};

Key resolve(const char* name)
{
    static constexpr struct
    {
        const char* name;
        Key key;
    } keys[] = {
        {"gps_enabled", Key::Enabled},
        {"gps.enabled", Key::Enabled},
        {"gps_init_baud", Key::Baud},
        {"gps_init_probe", Key::Probe},
        {"gps_init_probe_ms", Key::Probe},
        {"gps_init_profile", Key::Profile},
        {"gps_init_rxm", Key::Rxm},
        {"gps_init_gnss", Key::Gnss},
        {"gps_init_nmea", Key::Nmea},
        {"gps_mode", Key::Mode},
        {"gps_sat_mask", Key::Satellites},
        {"gps_strategy", Key::Strategy},
        {"gps_interval", Key::Interval},
        {"gps_alt_ref", Key::Altitude},
        {"gps_coord_fmt", Key::Coordinates},
        {"gps_coord_format", Key::Coordinates},
        {"external_nmea", Key::ExternalRate},
        {"external_nmea_sent", Key::ExternalSentences},
        {"map_source", Key::MapSource},
        {"map_coord", Key::MapCoordinates},
        {"map_coord_system", Key::MapCoordinates},
        {"map_contour", Key::Contour},
        {"map_track", Key::Track},
        {"map_track_interval", Key::TrackInterval},
        {"map_track_format", Key::TrackFormat},
    };
    for (const auto& entry : keys)
    {
        if (std::strcmp(name, entry.name) == 0) return entry.key;
    }
    return Key::Unknown;
}

template <size_t N>
int cycle(int current, const int (&values)[N], int direction)
{
    size_t index = 0;
    while (index < N && values[index] != current) ++index;
    if (index == N) index = 0;
    index = direction > 0 ? (index + 1) % N : (index == 0 ? N - 1 : index - 1);
    return values[index];
}

int step(int current, int maximum, int direction)
{
    return direction > 0 ? (current >= maximum ? 0 : current + 1)
                         : (current <= 0 ? maximum : current - 1);
}

bool booleanValue(const char* text, bool current, int& value)
{
    if (std::strcmp(text, "toggle") == 0) value = !current;
    else if (!std::strcmp(text, "1") || !std::strcmp(text, "true") ||
             !std::strcmp(text, "TRUE") || !std::strcmp(text, "on") || !std::strcmp(text, "ON")) value = 1;
    else if (!std::strcmp(text, "0") || !std::strcmp(text, "false") ||
             !std::strcmp(text, "FALSE") || !std::strcmp(text, "off") || !std::strcmp(text, "OFF")) value = 0;
    else return false;
    return true;
}

bool targetValue(Key key, const app::AppConfig& config, const char* text, int direction, int& value)
{
    if (key == Key::Enabled || key == Key::Contour || key == Key::Track)
    {
        const bool current = key == Key::Enabled   ? config.gps_enabled
                             : key == Key::Contour ? config.map_contour_enabled
                                                   : config.map_track_enabled;
        return booleanValue(text, current, value);
    }
    if (direction == 0)
    {
        // Strict parsing prevents a malformed command from becoming a successful no-op.
        if (!text[0] || text[0] == '-' || text[0] == '+' || text[0] == ' ') return false;
        errno = 0;
        char* end = nullptr;
        const long parsed = std::strtol(text, &end, 10);
        if (errno || !end || *end || parsed < 0 || parsed > 4294967L) return false;
        value = static_cast<int>(parsed);
        switch (key)
        {
        case Key::Baud:
            return value <= 115200;
        case Key::Probe:
            return value >= 250 && value <= 1600;
        case Key::Profile:
            return value <= 3;
        case Key::Satellites:
            return value >= 1 && value <= 15;
        case Key::Interval:
            return value >= 1;
        case Key::Altitude:
            return value <= 1;
        case Key::ExternalRate:
            return value <= 10;
        case Key::ExternalSentences:
            return value <= 255;
        case Key::TrackInterval:
            return value >= 1 && value <= 99;
        default:
            return value <= 2;
        }
    }
    // Preserve the existing Mono choice sets; full settings pages submit exact values.
    switch (key)
    {
    case Key::Baud:
    {
        constexpr int values[] = {0, 9600, 38400, 57600, 115200};
        value = cycle(config.gps_init_baud, values, direction);
        break;
    }
    case Key::Probe:
    {
        constexpr int values[] = {300, 600, 900, 1500, 2500};
        value = cycle(config.gps_init_probe_ms, values, direction);
        break;
    }
    case Key::Profile:
        value = step(config.gps_init_profile, 3, direction);
        break;
    case Key::Rxm:
        value = step(config.gps_init_rxm_policy, 2, direction);
        break;
    case Key::Gnss:
        value = step(config.gps_init_gnss_policy, 2, direction);
        break;
    case Key::Nmea:
        value = step(config.gps_init_nmea_policy, 2, direction);
        break;
    case Key::Mode:
        value = step(config.gps_mode, 2, direction);
        break;
    case Key::Satellites:
    {
        constexpr int values[] = {1, 5, 9, 13, 15};
        value = cycle(config.gps_sat_mask, values, direction);
        break;
    }
    case Key::Strategy:
        value = step(config.gps_strategy, 2, direction);
        break;
    case Key::Interval:
    {
        constexpr int values[] = {10, 30, 60, 300, 900};
        value = cycle(config.gps_interval_ms / 1000U, values, direction);
        break;
    }
    case Key::Coordinates:
        value = step(config.gps_coord_format, 2, direction);
        break;
    case Key::MapSource:
        value = step(config.map_source, 2, direction);
        break;
    case Key::MapCoordinates:
        value = step(config.map_coord_system, 2, direction);
        break;
    case Key::TrackInterval:
    {
        constexpr int values[] = {1, 5, 15, 60, 99};
        value = cycle(config.map_track_interval, values, direction);
        break;
    }
    case Key::TrackFormat:
        value = step(config.map_track_format, 2, direction);
        break;
    default:
        return false;
    }
    return true;
}

void commitMapLayer(app::AppConfigEdit& edit, MapLayerField field, uint8_t value)
{
    if (field == MapLayerField::Source)
        edit.config().map_source = value;
    else
        edit.config().map_contour_enabled = value != 0;
    edit.commit(app::AppConfigChangeSet::map());
}

} // namespace

const char* RouteSelection::name() const
{
    if (!enabled) return "";
    const char* slash = std::strrchr(path, '/');
    return slash && slash[1] ? slash + 1 : path;
}

bool RouteSelection::inDirectory(const char* directory) const
{
    if (!enabled || !directory) return false;
    const auto length = std::strlen(directory);
    return std::strncmp(path, directory, length) == 0 && path[length] == '/';
}

bool RouteSelection::degraded() const
{
    return enabled && std::strchr(path, '?') != nullptr;
}

bool gpsEnabled()
{
    return app::hasAppFacade() && app::configFacade().readConfig().gps_enabled;
}

RouteSelection readRouteSelection()
{
    const auto& config = app::configFacade().readConfig();
    return {config.route_path, config.route_enabled && config.route_path[0] != 0};
}

static ui::UiActionResult saveRouteSelection(std::string_view path, void (*beforeCommit)())
{
    if (path.size() >= sizeof(app::AppConfig::route_path) || path.find('\0') != std::string_view::npos)
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    auto edit = app::configFacade().beginConfigEdit();
    if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    auto& config = edit.config();
    config.route_enabled = !path.empty();
    if (!path.empty()) std::memmove(config.route_path, path.data(), path.size());
    config.route_path[path.size()] = '\0';
    if (beforeCommit) beforeCommit();
    edit.commit(app::AppConfigChangeSet::route());
    return ui::UiActionResult::success();
}

ui::UiActionResult setActiveRoute(std::string_view path, void (*beforeCommit)())
{
    if (path.empty()) return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    return saveRouteSelection(path, beforeCommit);
}

ui::UiActionResult clearActiveRoute()
{
    return saveRouteSelection({}, nullptr);
}

MapLayerSettings readMapLayers()
{
    const auto& config = app::configFacade().readConfig();
    return {config.map_source, config.map_contour_enabled, config.map_coord_system, config.gps_coord_format};
}

ui::UiActionResult setMapLayer(MapLayerField field, uint8_t value)
{
    if ((field != MapLayerField::Source && field != MapLayerField::Contour) ||
        value > (field == MapLayerField::Source ? 2 : 1))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    auto edit = app::configFacade().beginConfigEdit();
    if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    commitMapLayer(edit, field, value);
    return ui::UiActionResult::success();
}

ui::UiActionResult applyPositionSetting(app::IAppConfigFacade& facade,
                                        const ui::settings::SettingsPatchView& patch)
{
    const Key key = resolve(patch.key.c_str());
    if (key == Key::Unknown) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    const int direction = !std::strcmp(patch.value.c_str(), "next")       ? 1
                          : !std::strcmp(patch.value.c_str(), "previous") ? -1
                                                                          : 0;
    auto edit = facade.beginConfigEdit();
    if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    auto& config = edit.config();
    int value = 0;
    if (!targetValue(key, config, patch.value.c_str(), direction, value))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    switch (key)
    {
    case Key::Enabled:
        config.gps_enabled = value;
        break;
    case Key::Baud:
        config.gps_init_baud = value;
        break;
    case Key::Probe:
        config.gps_init_probe_ms = value;
        break;
    case Key::Profile:
        config.gps_init_profile = value;
        break;
    case Key::Rxm:
        config.gps_init_rxm_policy = value;
        break;
    case Key::Gnss:
        config.gps_init_gnss_policy = value;
        break;
    case Key::Nmea:
        config.gps_init_nmea_policy = value;
        break;
    case Key::Mode:
        config.gps_mode = value;
        break;
    case Key::Satellites:
        config.gps_sat_mask = value;
        break;
    case Key::Strategy:
        config.gps_strategy = value;
        break;
    case Key::Interval:
        config.gps_interval_ms = static_cast<uint32_t>(value) * 1000U;
        break;
    case Key::Altitude:
        config.gps_alt_ref = value;
        break;
    case Key::Coordinates:
        config.gps_coord_format = value;
        break;
    case Key::ExternalRate:
        config.external_nmea_output_hz = value;
        break;
    case Key::ExternalSentences:
        config.external_nmea_sentence_mask = value;
        break;
    case Key::MapSource:
    case Key::Contour:
        commitMapLayer(edit, key == Key::MapSource ? MapLayerField::Source : MapLayerField::Contour, value);
        return ui::UiActionResult::success();
    case Key::MapCoordinates:
        config.map_coord_system = value;
        break;
    case Key::Track:
        config.map_track_enabled = value;
        break;
    case Key::TrackInterval:
        config.map_track_interval = value;
        break;
    case Key::TrackFormat:
        config.map_track_format = value;
        break;
    default:
        break;
    }
    edit.commit(key >= Key::MapSource ? app::AppConfigChangeSet::map() : app::AppConfigChangeSet::gps());

    namespace gps = platform::ui::gps;
    namespace tracker = platform::ui::tracker;
    const auto& saved = facade.readConfig();
    if (key == Key::Enabled)
    {
        gps::set_enabled(value != 0);
        facade.applyPositionConfig();
    }
    else if (key < Key::MapSource && direction != 0)
    {
        facade.applyPositionConfig();
    }
    else if (key >= Key::Baud && key <= Key::Nmea)
    {
        gps::GpsReceiverInitConfig init{};
        init.baud = saved.gps_init_baud;
        init.probe_ms = saved.gps_init_probe_ms;
        init.profile = saved.gps_init_profile;
        init.rxm_policy = saved.gps_init_rxm_policy;
        init.gnss_policy = saved.gps_init_gnss_policy;
        init.nmea_policy = saved.gps_init_nmea_policy;
        gps::set_receiver_init_config(init);
    }
    else if (key == Key::Mode || key == Key::Satellites) gps::set_gnss_config(saved.gps_mode, saved.gps_sat_mask);
    else if (key == Key::Strategy) gps::set_power_strategy(value);
    else if (key == Key::Interval) gps::set_collection_interval(saved.gps_interval_ms);
    else if (key == Key::ExternalRate || key == Key::ExternalSentences)
        gps::set_external_nmea_config(saved.external_nmea_output_hz, saved.external_nmea_sentence_mask);
    else if (key == Key::Track) tracker::set_auto_recording(value != 0);
    else if (key == Key::TrackInterval)
    {
        tracker::set_distance_only(value == 99);
        tracker::set_interval_seconds(value == 99 ? 0 : value);
    }
    else if (key == Key::TrackFormat) tracker::set_format(static_cast<tracker::Format>(value));
    return ui::UiActionResult::success();
}

} // namespace ui::presentation_sources
