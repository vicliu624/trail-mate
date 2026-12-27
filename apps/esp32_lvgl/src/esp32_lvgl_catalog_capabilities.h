#pragma once

#include "app/app_config.h"
#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/lora_runtime.h"
#include "platform/ui/route_storage.h"
#include "platform/ui/sstv_runtime.h"
#include "platform/ui/tracker_runtime.h"
#include "platform/ui/usb_support_runtime.h"
#include "platform/ui/walkie_runtime.h"
#include "ui/app_catalog_builder.h"

namespace trailmate::apps::esp32_lvgl
{

inline void applyCatalogCapabilities(ui::app_catalog_builder::FeatureFlags& flags)
{
    flags.include_gps_map = platform::ui::device::gps_supported();
    flags.include_gnss_skyplot = flags.include_gps_map;
    flags.include_tracker = platform::ui::route_storage::is_supported() || platform::ui::tracker::is_supported();
    flags.include_energy_sweep = platform::ui::lora::is_supported();
    flags.include_sstv = platform::ui::sstv::is_supported();
    flags.include_usb = platform::ui::usb_support::is_supported() && platform::ui::device::sd_ready();
    flags.include_network = app::hasAppFacade() &&
                            chat::infra::isReticulumMeshProtocol(
                                app::configFacade().readConfig().mesh_protocol);
    flags.include_walkie_talkie = platform::ui::walkie::is_supported();
}

} // namespace trailmate::apps::esp32_lvgl
