#pragma once

#include "app/app_facades.h"
#include "ui_presentation/common/ui_action_result.h"

namespace ui::presentation_sources
{
struct AirProfile
{
    float frequency_mhz = 0.0f;
    float bw_khz = 125.0f;
    uint8_t sf = 11;
    uint8_t cr = 5;
    int8_t tx_power = 14;
    uint16_t preamble_len = 16;
    uint8_t sync_word = 0x12;
    uint8_t crc_len = 2;
};

inline ::chat::MeshProtocol probeProtocol(::chat::MeshProtocol protocol)
{
    return protocol == ::chat::MeshProtocol::RNode ? ::chat::MeshProtocol::Reticulum : protocol;
}

// The caller stops sampling before this edit. Check the live protocol again
// under the edit lease, since it may have changed since the observation.
inline UiActionResult applyObservedProfile(app::IAppConfigFacade& facade, ::chat::MeshProtocol observed, const AirProfile& profile)
{
    using Protocol = ::chat::MeshProtocol;
    auto edit = facade.beginConfigEdit();
    if (!edit) return UiActionResult::fail(UiActionFailure::NotReady);
    if (probeProtocol(edit.config().mesh_protocol) != observed)
        return UiActionResult::fail(UiActionFailure::Rejected);

    if (observed == Protocol::MeshCore)
    {
        auto& mesh = edit.config().meshcore_config;
        mesh.meshcore_region_preset = 0;
        mesh.meshcore_freq_mhz = profile.frequency_mhz;
        mesh.meshcore_bw_khz = profile.bw_khz;
        mesh.meshcore_sf = profile.sf;
        mesh.meshcore_cr = profile.cr;
    }
    else if (observed == Protocol::Meshtastic || observed == Protocol::Reticulum)
    {
        auto& mesh = observed == Protocol::Reticulum ? edit.config().reticulumConfig() : edit.config().meshtastic_config;
        mesh.use_preset = false;
        mesh.bandwidth_khz = profile.bw_khz;
        mesh.spread_factor = profile.sf;
        mesh.coding_rate = profile.cr;
        mesh.override_frequency_mhz = profile.frequency_mhz;
        mesh.frequency_offset_mhz = 0.0f;
    }
    else return UiActionResult::fail(UiActionFailure::Unsupported);
    edit.commit(app::AppConfigChangeSet::mesh());
    facade.applyMeshConfig();
    return UiActionResult::success();
}
} // namespace ui::presentation_sources
