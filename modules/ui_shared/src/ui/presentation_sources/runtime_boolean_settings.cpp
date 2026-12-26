#include "ui/presentation_sources/runtime_boolean_settings.h"

#include "app/app_facades.h"

#include <cstring>

namespace ui::presentation_sources
{
namespace
{
enum class Effect : uint8_t
{
    Mesh,
    MeshAndNetwork,
    Network
};
enum class Profile : uint8_t
{
    Meshtastic,
    MeshCore,
    Reticulum
};

bool matches(const char* key, const char* name, const char* alias)
{
    return !std::strcmp(key, name) || (alias && !std::strcmp(key, alias));
}

bool target(const char* text, bool current, bool& out)
{
    if (!std::strcmp(text, "toggle")) out = !current;
    else if (!std::strcmp(text, "1") || !std::strcmp(text, "true") || !std::strcmp(text, "TRUE") || !std::strcmp(text, "on") || !std::strcmp(text, "ON")) out = true;
    else if (!std::strcmp(text, "0") || !std::strcmp(text, "false") || !std::strcmp(text, "FALSE") || !std::strcmp(text, "off") || !std::strcmp(text, "OFF")) out = false;
    else return false;
    return true;
}

ui::UiActionResult apply(app::IAppConfigFacade& facade, app::AppConfigEdit& edit,
                         bool& field, const char* text, app::AppConfigChangeSet changes, Effect effect)
{
    bool value = false;
    if (!target(text, field, value)) return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    field = value;
    edit.commit(changes);
    switch (effect)
    {
    case Effect::MeshAndNetwork:
        facade.applyMeshConfig();
        facade.applyNetworkLimits();
        break;
    case Effect::Mesh:
        facade.applyMeshConfig();
        break;
    case Effect::Network:
        facade.applyNetworkLimits();
        break;
    }
    return ui::UiActionResult::success();
}
} // namespace

ui::UiActionResult applyBooleanSetting(app::IAppConfigFacade& facade,
                                       const ui::settings::SettingsPatchView& patch)
{
    // Member pointers select existing storage; these immutable descriptors own no config copies.
    static constexpr struct
    {
        const char* key;
        const char* alias;
        bool app::AppConfig::*field;
        app::AppConfigChangeSet changes;
        Effect effect;
    } globals[] = {
        {"primary_enabled", "mt_primary_enabled", &app::AppConfig::primary_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"primary_uplink", "mt_primary_uplink", &app::AppConfig::primary_uplink_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"primary_downlink", "mt_primary_downlink", &app::AppConfig::primary_downlink_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"secondary_enabled", "mt_secondary_enabled", &app::AppConfig::secondary_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"secondary_uplink", "mt_secondary_uplink", &app::AppConfig::secondary_uplink_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"secondary_downlink", "mt_secondary_downlink", &app::AppConfig::secondary_downlink_enabled, app::AppConfigChangeSet::channels(), Effect::Mesh},
        {"net_duty_cycle", nullptr, &app::AppConfig::net_duty_cycle, app::AppConfigChangeSet::network(), Effect::Network},
    };
    for (const auto& descriptor : globals)
    {
        if (!matches(patch.key.c_str(), descriptor.key, descriptor.alias)) continue;
        auto edit = facade.beginConfigEdit();
        if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        return apply(facade, edit, edit.config().*descriptor.field, patch.value.c_str(), descriptor.changes, descriptor.effect);
    }
    static constexpr struct
    {
        const char* key;
        const char* alias;
        bool chat::MeshConfig::*field;
        Profile profile;
        Effect effect;
    } radios[] = {
        {"mt_use_preset", "net_use_preset", &chat::MeshConfig::use_preset, Profile::Meshtastic, Effect::Mesh},
        {"mt_relay", "net_relay", &chat::MeshConfig::enable_relay, Profile::Meshtastic, Effect::Mesh},
        {"mt_tx", nullptr, &chat::MeshConfig::tx_enabled, Profile::Meshtastic, Effect::Mesh},
        {"mt_override_duty", "net_override_duty", &chat::MeshConfig::override_duty_cycle, Profile::Meshtastic, Effect::MeshAndNetwork},
        {"mt_ignore_mqtt", nullptr, &chat::MeshConfig::ignore_mqtt, Profile::Meshtastic, Effect::Mesh},
        {"mc_repeat", nullptr, &chat::MeshConfig::meshcore_client_repeat, Profile::MeshCore, Effect::Mesh},
        {"mc_tx", nullptr, &chat::MeshConfig::tx_enabled, Profile::MeshCore, Effect::Mesh},
        {"mc_multi_acks", nullptr, &chat::MeshConfig::meshcore_multi_acks, Profile::MeshCore, Effect::Mesh},
        {"rt_lora", "rt_lora_enabled", &chat::MeshConfig::reticulum_lora_enabled, Profile::Reticulum, Effect::Mesh},
        {"rt_wifi", "rt_wifi_gateway", &chat::MeshConfig::reticulum_wifi_gateway_enabled, Profile::Reticulum, Effect::Mesh},
        {"rt_wifi_auto", nullptr, &chat::MeshConfig::reticulum_wifi_auto_connect, Profile::Reticulum, Effect::Mesh},
        {"rt_anonymous", "rt_anonymous_peer", &chat::MeshConfig::reticulum_anonymous_peer, Profile::Reticulum, Effect::Mesh},
        {"rt_location", "rt_location_requests", &chat::MeshConfig::reticulum_allow_location_requests, Profile::Reticulum, Effect::Mesh},
        {"rt_tx", nullptr, &chat::MeshConfig::tx_enabled, Profile::Reticulum, Effect::Mesh},
    };
    for (const auto& descriptor : radios)
    {
        if (!matches(patch.key.c_str(), descriptor.key, descriptor.alias)) continue;
        auto edit = facade.beginConfigEdit();
        if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        auto& config = edit.config();
        auto& mesh = descriptor.profile == Profile::Meshtastic ? config.meshtastic_config
                     : descriptor.profile == Profile::MeshCore ? config.meshcore_config
                                                               : config.reticulumConfig();
        return apply(facade, edit, mesh.*descriptor.field, patch.value.c_str(), app::AppConfigChangeSet::mesh(), descriptor.effect);
    }
    return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
}

} // namespace ui::presentation_sources
