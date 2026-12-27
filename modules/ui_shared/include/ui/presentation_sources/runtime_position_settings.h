#pragma once

#include "ui_presentation/common/ui_action_result.h"
#include "ui_presentation/settings/settings_snapshot.h"

#include <string>
#include <string_view>

namespace app
{
class IAppConfigFacade;
}

namespace ui::presentation_sources
{

// Keep this transient projection in one naturally aligned ESP register.
struct alignas(uint32_t) MapLayerSettings
{
    uint8_t map_source = 0;
    bool contour_enabled = false;
    uint8_t coord_system = 0;
    uint8_t coord_format = 0;
};

enum class MapLayerField : uint8_t
{
    Source,
    Contour,
};

// A synchronous view into the active configuration. Consume the path before
// editing the configuration or dispatching another UI event.
struct RouteSelection
{
    const char* path;
    bool enabled;
    const char* name() const;
    bool inDirectory(const char* directory) const;
    bool degraded() const;
};

RouteSelection readRouteSelection();
bool gpsEnabled();
// The optional, non-failing swap runs after validation and before observers
// see the route commit. It must not start another configuration edit.
ui::UiActionResult setActiveRoute(std::string_view path, void (*beforeCommit)() = nullptr);
ui::UiActionResult clearActiveRoute();

// Release navigation before removing its file. Never hold a config edit
// across storage I/O. A failed removal leaves the file available for retry.
template <typename Remove>
ui::UiActionResult deleteStoredRoute(const std::string& path, Remove remove)
{
    if (path.empty() || path.find('\0') != std::string::npos)
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    const auto active = readRouteSelection();
    if (active.enabled && path == active.path)
    {
        const auto result = clearActiveRoute();
        if (!result.ok) return result;
    }
    return remove(path) ? ui::UiActionResult::success()
                        : ui::UiActionResult::fail(ui::UiActionFailure::StorageError);
}

MapLayerSettings readMapLayers();
ui::UiActionResult setMapLayer(MapLayerField field, uint8_t value);

// Applies GPS/map values synchronously without copying the application config.
// Unsupported means that the caller should try a different settings owner.
ui::UiActionResult applyPositionSetting(app::IAppConfigFacade& facade,
                                        const ui::settings::SettingsPatchView& patch);

} // namespace ui::presentation_sources
