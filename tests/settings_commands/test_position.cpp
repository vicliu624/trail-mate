#include "app/app_facades.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/time_runtime.h"
#include "platform/ui/timezone_profile.h"
#include "platform/ui/tracker_runtime.h"
#include "ui/presentation_sources/runtime_boolean_settings.h"
#include "ui/presentation_sources/runtime_position_settings.h"
#include "ui/presentation_sources/runtime_profile_settings.h"
#include "ui/presentation_sources/runtime_radio_settings.h"
#include "ui/presentation_sources/runtime_settings_source.h"

#include <cassert>

namespace
{
struct Calls
{
    int gps_enabled = 0;
    int init = 0;
    int gnss = 0;
    int interval = 0;
    int strategy = 0;
    int external = 0;
    int track = 0;
    int format = 0;
    bool distance = false;
    uint32_t seconds = 0;
} calls;
app::IAppConfigFacade* bound_config = nullptr;
int brightness = 128;
int volume = 45;
bool vibration = true;
int device_timezone = 0;
platform::ui::time::TimezoneProfilePersistenceResult timezone_save = platform::ui::time::TimezoneProfilePersistenceResult::Persisted;

class Config final : public app::IAppConfigFacade
{
  public:
    app::AppConfig value;
    bool ready = true;
    int commits = 0;
    int cancelled = 0;
    int apply_position = 0;
    int apply_mesh = 0;
    int apply_network = 0;
    int apply_chat = 0;
    int apply_privacy = 0;
    int switches = 0;
    bool switch_ok = false;
    int apply_user = 0;
    app::AppConfigChangeSet changes;

    app::AppConfigEdit beginConfigEdit() override
    {
        if (!ready) return {};
        return {&value, this,
                [](void* p, app::AppConfigChangeSet changed)
                {
                    auto& self = *static_cast<Config*>(p);
                    ++self.commits;
                    self.changes = changed;
                },
                [](void* p)
                { ++static_cast<Config*>(p)->cancelled; }};
    }
    void saveConfig() override {}
    void saveConfig(app::AppConfigChangeSet) override {}
    void applyMeshConfig() override { ++apply_mesh; }
    void applyUserInfo() override { ++apply_user; }
    void applyPositionConfig() override { ++apply_position; }
    void applyNetworkLimits() override { ++apply_network; }
    void applyPrivacyConfig() override { ++apply_privacy; }
    void applyChatDefaults() override { ++apply_chat; }
    chat::MeshProtocol getMeshProtocol() const override { return value.mesh_protocol; }
    void getEffectiveUserInfo(char*, size_t, char*, size_t) const override {}
    bool switchMeshProtocol(chat::MeshProtocol protocol, bool persist) override
    {
        assert(persist);
        ++switches;
        if (switch_ok) value.mesh_protocol = protocol;
        return switch_ok;
    }

  protected:
    const app::AppConfig& getConfig() const override { return value; }
};

ui::UiActionResult edit(Config& config, const char* key, const char* value)
{
    ui::settings::SettingsPatchView patch;
    ui::copyText(patch.key, key);
    ui::copyText(patch.value, value);
    bound_config = &config;
    return ui::presentation_sources::runtime_settings_action_sink().applySetting(patch);
}

ui::UiActionResult boolean(Config& config, const char* key, const char* value)
{
    ui::settings::SettingsPatchView patch;
    ui::copyText(patch.key, key);
    ui::copyText(patch.value, value);
    bound_config = &config;
    return ui::presentation_sources::runtime_settings_action_sink().applySetting(patch);
}

ui::UiActionResult radio(Config& config, const char* key, const char* value)
{
    ui::settings::SettingsPatchView patch;
    ui::copyText(patch.key, key);
    ui::copyText(patch.value, value);
    bound_config = &config;
    return ui::presentation_sources::runtime_settings_action_sink().applySetting(patch);
}

ui::UiActionResult profile(Config& config, const char* key, const char* value)
{
    ui::settings::SettingsPatchView patch;
    ui::copyText(patch.key, key);
    ui::copyText(patch.value, value);
    bound_config = &config;
    return ui::presentation_sources::runtime_settings_action_sink().applySetting(patch);
}
} // namespace

namespace app
{
IAppConfigFacade& configFacade()
{
    assert(bound_config);
    return *bound_config;
}
} // namespace app

namespace platform::ui::device
{
uint8_t screen_brightness_max() { return 255; }
bool supports_screen_brightness() { return true; }
uint8_t screen_brightness() { return brightness; }
void set_screen_brightness(uint8_t value) { brightness = value; }
void set_message_tone_volume(uint8_t value) { volume = value; }
} // namespace platform::ui::device

namespace platform::ui::settings_store
{
int get_int(const char*, const char* key, int fallback)
{
    if (!std::strcmp(key, "screen_brightness")) return brightness;
    if (!std::strcmp(key, "speaker_volume")) return volume;
    return fallback;
}
bool get_bool(const char*, const char*, bool) { return vibration; }
void put_int(const char*, const char*, int) {}
void put_bool(const char*, const char*, bool value) { vibration = value; }
} // namespace platform::ui::settings_store

namespace platform::ui::time
{
const TimezoneProfile* timezone_profiles(size_t* count)
{
    static constexpr TimezoneProfile profiles[] = {{0, "UTC", "UTC0"}, {1, "UTC+8", "CST-8"}};
    *count = 2;
    return profiles;
}
int timezone_profile_id() { return device_timezone; }
const TimezoneProfile* timezone_profile_by_id(int id)
{
    size_t count = 0;
    const auto* profiles = timezone_profiles(&count);
    for (size_t i = 0; i < count; ++i)
        if (profiles[i].id == id) return profiles + i;
    return nullptr;
}
TimezoneProfilePersistenceResult set_timezone_profile_id_and_persist(int value)
{
    if (timezone_save != TimezoneProfilePersistenceResult::Failed) device_timezone = value;
    return timezone_save;
}
} // namespace platform::ui::time

namespace platform::ui::gps
{
void set_enabled(bool) { ++calls.gps_enabled; }
void set_receiver_init_config(const GpsReceiverInitConfig&) { ++calls.init; }
void set_collection_interval(uint32_t) { ++calls.interval; }
void set_power_strategy(uint8_t) { ++calls.strategy; }
void set_gnss_config(uint8_t, uint8_t) { ++calls.gnss; }
void set_external_nmea_config(uint8_t, uint8_t) { ++calls.external; }
} // namespace platform::ui::gps

namespace platform::ui::tracker
{
void set_auto_recording(bool) { ++calls.track; }
void set_distance_only(bool value) { calls.distance = value; }
void set_interval_seconds(uint32_t seconds) { calls.seconds = seconds; }
void set_format(Format) { ++calls.format; }
} // namespace platform::ui::tracker

int main()
{
    static Config config; // AppConfig is intentionally never a task-stack local.
    assert(edit(config, "other", "1").failure == ui::UiActionFailure::Unsupported);
    assert(config.commits == 0 && config.cancelled == 0);
    config.ready = false;
    assert(edit(config, "gps_enabled", "1").failure == ui::UiActionFailure::NotReady);
    config.ready = true;

    // Both UXs retain their choice sets and share one mutation/commit owner.
    assert(edit(config, "gps_interval", "2").ok);
    assert(config.value.gps_interval_ms == 2000 && calls.interval == 1);
    assert(edit(config, "gps_interval", "next").ok);
    assert(config.value.gps_interval_ms == 30000 && config.apply_position == 1);
    assert(edit(config, "gps_interval", "previous").ok);
    assert(config.value.gps_interval_ms == 10000);
    assert(edit(config, "gps_init_baud", "19200").ok);
    assert(config.value.gps_init_baud == 19200 && calls.init == 1);
    assert(edit(config, "gps_init_probe_ms", "250").ok);
    assert(config.value.gps_init_probe_ms == 250);
    assert(edit(config, "gps_init_probe", "next").ok);
    assert(config.value.gps_init_probe_ms == 600);
    assert(edit(config, "gps_init_profile", "3").ok);
    assert(edit(config, "gps_init_rxm", "2").ok);
    assert(edit(config, "gps_init_gnss", "1").ok);
    assert(edit(config, "gps_init_nmea", "0").ok);
    assert(edit(config, "gps_mode", "2").ok);
    assert(edit(config, "gps_sat_mask", "13").ok);
    assert(calls.gnss == 2);
    assert(edit(config, "gps_strategy", "1").ok && calls.strategy == 1);
    assert(edit(config, "gps_alt_ref", "1").ok);
    assert(edit(config, "gps_coord_fmt", "2").ok);
    assert(edit(config, "gps_coord_format", "next").ok);
    assert(config.value.gps_coord_format == 0);
    assert(edit(config, "external_nmea", "5").ok);
    assert(edit(config, "external_nmea_sent", "31").ok && calls.external == 2);
    assert(edit(config, "gps_enabled", "0").ok);
    assert(!config.value.gps_enabled);
    assert(edit(config, "gps.enabled", "toggle").ok && config.value.gps_enabled);

    assert(edit(config, "map_source", "1").ok && config.value.map_source == 1);
    assert(edit(config, "map_coord", "2").ok);
    assert(edit(config, "map_coord_system", "next").ok && config.value.map_coord_system == 0);
    assert(edit(config, "map_contour", "1").ok && config.value.map_contour_enabled);
    assert(edit(config, "map_track", "toggle").ok && calls.track == 1);
    assert(edit(config, "map_track_interval", "99").ok);
    assert(calls.distance && calls.seconds == 0);
    assert(edit(config, "map_track_interval", "10").ok);
    assert(!calls.distance && calls.seconds == 10);
    assert(edit(config, "map_track_interval", "next").ok);
    assert(config.value.map_track_interval == 5 && calls.seconds == 5);
    assert(edit(config, "map_track_format", "2").ok && calls.format == 1);
    assert(config.changes.bits() == app::AppConfigChangeSet::map().bits());

    // Failure is observable and cannot persist, touch hardware or report success.
    const int commits = config.commits;
    const int effects = calls.interval + calls.init + calls.track;
    assert(!edit(config, "gps_interval", "0").ok);
    assert(!edit(config, "gps_interval", "4294968").ok);
    assert(!edit(config, "gps_interval", "2junk").ok);
    assert(!edit(config, "gps_interval", "-2").ok);
    assert(!edit(config, "gps_init_probe_ms", "249").ok);
    assert(!edit(config, "map_source", "3").ok);
    assert(!edit(config, "map_track", "junk").ok);
    assert(config.commits == commits && config.cancelled == 7);
    assert(calls.interval + calls.init + calls.track == effects);

    assert(boolean(config, "mt_primary_enabled", "0").ok && !config.value.primary_enabled);
    assert(boolean(config, "primary_enabled", "toggle").ok && config.value.primary_enabled);
    assert(boolean(config, "mt_secondary_uplink", "1").ok && config.value.secondary_uplink_enabled);
    assert(config.changes.bits() == app::AppConfigChangeSet::channels().bits());
    assert(boolean(config, "net_duty_cycle", "1").ok && config.value.net_duty_cycle);
    assert(config.changes.bits() == app::AppConfigChangeSet::network().bits());
    assert(boolean(config, "mt_tx", "0").ok && !config.value.meshtastic_config.tx_enabled);
    assert(boolean(config, "mc_tx", "1").ok && config.value.meshcore_config.tx_enabled);
    assert(boolean(config, "rt_tx", "0").ok && !config.value.reticulumConfig().tx_enabled);
    assert(boolean(config, "mc_repeat", "1").ok && config.value.meshcore_config.meshcore_client_repeat);
    assert(boolean(config, "mc_multi_acks", "0").ok && !config.value.meshcore_config.meshcore_multi_acks);
    assert(boolean(config, "rt_wifi_auto", "1").ok && config.value.reticulumConfig().reticulum_wifi_auto_connect);
    assert(boolean(config, "rt_anonymous_peer", "0").ok && !config.value.reticulumConfig().reticulum_anonymous_peer);
    assert(boolean(config, "rt_location_requests", "1").ok && config.value.reticulumConfig().reticulum_allow_location_requests);
    const int network_calls = config.apply_network;
    assert(boolean(config, "net_override_duty", "1").ok && config.value.meshtastic_config.override_duty_cycle);
    assert(config.apply_network == network_calls + 1);
    const int boolean_commits = config.commits;
    const int mesh_calls = config.apply_mesh;
    assert(boolean(config, "mt_tx", "next").failure == ui::UiActionFailure::InvalidInput);
    assert(boolean(config, "primary_enabled", "garbage").failure == ui::UiActionFailure::InvalidInput);
    assert(config.commits == boolean_commits && config.apply_mesh == mesh_calls);
    config.ready = false;
    assert(boolean(config, "rt_lora", "1").failure == ui::UiActionFailure::NotReady);
    assert(boolean(config, "not-a-setting", "1").failure == ui::UiActionFailure::Unsupported);
    config.ready = true;
    assert(radio(config, "mesh_protocol", "2").failure == ui::UiActionFailure::Rejected);
    config.switch_ok = true;
    assert(radio(config, "mesh_protocol", "2").ok && config.value.mesh_protocol == chat::MeshProtocol::MeshCore);
    assert(radio(config, "mesh_protocol", "next").ok && config.value.mesh_protocol == chat::MeshProtocol::Reticulum);
    assert(radio(config, "mesh_protocol", "previous").ok && config.value.mesh_protocol == chat::MeshProtocol::MeshCore);
    assert(config.switches == 4);
    assert(radio(config, "chat_channel", "1").ok && config.value.chat_channel == 1 && config.apply_chat == 1);
    assert(radio(config, "mt_region", "4").ok && config.value.meshtastic_config.region == 4);
    assert(config.value.meshtastic_config.tx_power <= 19);
    assert(radio(config, "mt_modem_preset", "8").ok && config.value.meshtastic_config.modem_preset == 8);
    assert(radio(config, "mt_bandwidth", "62.5").ok && config.value.meshtastic_config.bandwidth_khz == 62.5F);
    assert(!config.value.meshtastic_config.use_preset);
    assert(radio(config, "mt_sf", "12").ok && config.value.meshtastic_config.spread_factor == 12);
    assert(radio(config, "mt_cr", "5").ok && config.value.meshtastic_config.coding_rate == 5);
    assert(radio(config, "mt_hop_limit", "0").ok && config.value.meshtastic_config.hop_limit == 0);
    assert(radio(config, "mt_channel_num", "80").ok && config.value.meshtastic_config.channel_num == 80);
    assert(radio(config, "mc_region_preset", "1").ok && config.value.meshcore_config.meshcore_region_preset == 1);
    assert(radio(config, "mc_frequency", "915.125").ok && config.value.meshcore_config.meshcore_freq_mhz == 915.125F);
    assert(config.value.meshcore_config.meshcore_region_preset == 0);
    assert(radio(config, "mc_bandwidth", "125").ok && config.value.meshcore_config.meshcore_bw_khz == 125);
    assert(radio(config, "mc_sf", "7").ok && config.value.meshcore_config.meshcore_sf == 7);
    assert(radio(config, "mc_cr", "8").ok && config.value.meshcore_config.meshcore_cr == 8);
    assert(radio(config, "mc_rx_delay", "0.75").ok && config.value.meshcore_config.meshcore_rx_delay_base == 0.75F);
    assert(radio(config, "mc_airtime", "2.25").ok && config.value.meshcore_config.meshcore_airtime_factor == 2.25F);
    assert(radio(config, "mc_flood_max", "128").ok && config.value.meshcore_config.meshcore_flood_max == 128);
    assert(radio(config, "mc_send_profile", "2").ok && config.value.meshcore_config.meshcore_send_profile == chat::MeshCorePayloadSendProfile::V2Only);
    assert(radio(config, "mc_forward_profile", "1").ok && config.value.meshcore_config.meshcore_forward_profile == chat::MeshCoreForwardProfile::MultibyteOnly);
    assert(radio(config, "mc_channel_slot", "3").ok && config.value.meshcore_config.meshcore_channel_slot == 3);
    assert(config.changes.bits() == app::AppConfigChangeSet::channels().bits());
    assert(radio(config, "rt_bearer", "1").ok);
    assert(config.value.reticulumConfig().reticulum_lora_enabled && !config.value.reticulumConfig().reticulum_wifi_gateway_enabled);
    assert(radio(config, "rt_bearer", "next").ok);
    assert(!config.value.reticulumConfig().reticulum_lora_enabled && config.value.reticulumConfig().reticulum_wifi_gateway_enabled);
    assert(radio(config, "rt_bandwidth", "125").ok && config.value.reticulumConfig().bandwidth_khz == 125);
    assert(radio(config, "rt_sf", "8").ok && config.value.reticulumConfig().spread_factor == 8);
    assert(radio(config, "rt_cr", "6").ok && config.value.reticulumConfig().coding_rate == 6);
    assert(radio(config, "net_channel_util", "60").ok && config.value.net_channel_util == 60);
    assert(radio(config, "privacy_encrypt", "2").ok && config.value.privacy_encrypt_mode == 2 && config.apply_privacy == 1);
    const int radio_commits = config.commits;
    assert(!radio(config, "mt_sf", "13").ok);
    assert(!radio(config, "mt_power", "500").ok);
    assert(!radio(config, "mc_frequency", "nan").ok);
    assert(!radio(config, "mc_sf", "7.5").ok);
    assert(!radio(config, "rt_bearer", "10").ok);
    assert(!radio(config, "mesh_protocol", "0").ok);
    assert(config.commits == radio_commits);
    assert(profile(config, "chat_user", "next").ok && std::strcmp(config.value.node_name, "next") == 0);
    assert(profile(config, "chat_user", "").ok && config.value.node_name[0] == '\0');
    assert(profile(config, "short_name", "Name").ok && config.apply_user == 3);
    assert(!profile(config, "node_name", "next").ok);
    assert(!profile(config, "short_name", "").ok);
    const int saved_mesh_calls = config.apply_mesh;
    assert(profile(config, "mt_mqtt_host", "broker.example").ok);
    assert(std::strcmp(config.value.meshtastic_mqtt_host, "broker.example") == 0);
    assert(profile(config, "mc_mqtt_host", "").ok && config.value.meshcore_config.meshcore_mqtt_host[0] == '\0');
    assert(profile(config, "mc_mqtt_root", "").ok);
    assert(std::strcmp(config.value.meshcore_config.meshcore_mqtt_root, app::AppConfig::kDefaultMeshCoreMqttRoot) == 0);
    assert(profile(config, "mt_mqtt_port", "65535").ok && config.value.meshtastic_mqtt_port == 65535);
    assert(profile(config, "mc_mqtt_user", "").ok && config.value.meshcore_config.meshcore_mqtt_username[0] == '\0');
    assert(profile(config, "mt_mqtt_pass", "next").ok && std::strcmp(config.value.meshtastic_mqtt_password, "next") == 0);
    assert(profile(config, "mc_mqtt_enabled", "toggle").ok);
    assert(config.apply_mesh == saved_mesh_calls);
    assert(profile(config, "mqtt_host", "active-broker.example").ok && config.apply_mesh == saved_mesh_calls + 1);
    assert(std::strcmp(config.value.meshcore_config.meshcore_mqtt_host, "active-broker.example") == 0);
    assert(profile(config, "mqtt_port", "next").ok && config.value.meshcore_config.meshcore_mqtt_port == 8883);
    const int profile_commits = config.commits;
    assert(!profile(config, "mt_mqtt_port", "65536").ok);
    assert(!profile(config, "mc_mqtt_port", "0").ok);
    assert(!profile(config, "mqtt_host", "").ok);
    assert(!profile(config, "mqtt_enabled", "invalid").ok);
    assert(config.commits == profile_commits);
    assert(edit(config, "screen_brightness", "64").ok && brightness == 64);
    assert(edit(config, "screen_brightness", "next").ok && brightness == 102);
    assert(!edit(config, "screen_brightness", "256").ok && brightness == 102);
    assert(edit(config, "speaker_volume", "40").ok && volume == 40);
    assert(edit(config, "speaker_volume", "next").ok && volume == 30);
    assert(!edit(config, "speaker_volume", "101").ok && volume == 30);
    assert(edit(config, "vibration_enabled", "0").ok && !vibration);
    assert(edit(config, "vibration_enabled", "toggle").ok && vibration);
    assert(edit(config, "timezone_profile", "next").ok && device_timezone == 1);
    timezone_save = platform::ui::time::TimezoneProfilePersistenceResult::Failed;
    assert(edit(config, "timezone_profile", "next").failure == ui::UiActionFailure::StorageError && device_timezone == 1);
    static ui::settings::SettingsSnapshot snapshot;
    assert(ui::presentation_sources::runtime_settings_source().buildSettingsSnapshot(snapshot));
    assert(snapshot.header.valid && snapshot.section_count == 8);
}
