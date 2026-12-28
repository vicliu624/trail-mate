#include "app/app_facades.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/gps_runtime.h"
#include "platform/ui/reticulum_network_config_runtime.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/time_runtime.h"
#include "platform/ui/timezone_profile.h"
#include "platform/ui/tracker_runtime.h"
#include "ui/presentation_sources/contacts_broadcast_source.h"
#include "ui/presentation_sources/radio_profile_command.h"
#include "ui/presentation_sources/runtime_boolean_settings.h"
#include "ui/presentation_sources/runtime_peer_source.h"
#include "ui/presentation_sources/runtime_position_settings.h"
#include "ui/presentation_sources/runtime_profile_settings.h"
#include "ui/presentation_sources/runtime_radio_settings.h"
#include "ui/presentation_sources/runtime_settings_admin.h"
#include "ui/presentation_sources/runtime_settings_fields.h"
#include "ui/presentation_sources/runtime_settings_source.h"
#include "ui/screens/settings/settings_channel_actions.h"

#include <cassert>
#include <cstdio>
#include <cstring>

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
bool hasAppFacade() { return bound_config != nullptr; }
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

namespace platform::ui::reticulum_network_config
{
static chat::reticulum::ReticulumNetworkConfig endpoints;
static bool reject = false;
static int updates = 0;
const chat::reticulum::ReticulumNetworkConfig& active() { return endpoints; }
bool updateTcpEndpoint(size_t slot, const char* host, uint16_t port)
{
    if (reject || slot > 1) return false;
    ++updates;
    auto& entry = endpoints.interfaces[slot + 1];
    entry.type = chat::reticulum::NetworkInterfaceType::TcpClient;
    entry.target_port = port;
    std::snprintf(entry.target_host, sizeof(entry.target_host), "%s", host);
    endpoints.interface_count = 3;
    return true;
}
bool restoreDefaultTcpEndpoints()
{
    if (reject) return false;
    endpoints.interface_count = 0;
    return true;
}
} // namespace platform::ui::reticulum_network_config

namespace platform::ui::settings_store
{
static int resets = 0;
static int cleared = 0;
void clear_namespace(const char* ns)
{
    const char* expected[] = {"chat_pki", "mc_peers", "lxmf_peers"};
    assert(cleared < 3 && !std::strcmp(ns, expected[cleared]));
    ++cleared;
}
void remove_keys(const char* ns, const char* const* keys, size_t count)
{
    assert(!std::strcmp(ns, "settings") && count == 70);
    assert(!std::strcmp(keys[0], "mesh_protocol") && !std::strcmp(keys[count - 1], "rt_anonymous_peer"));
    ++resets;
}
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
    using ui::presentation_sources::ContactSelection;
    static_assert(sizeof(ContactSelection) < sizeof(chat::contacts::PeerDirectoryItem));
    ui::presentation_sources::ContactRows rows(2);
    rows[0].node_id = 17;
    rows[1].node_id = 18;
    ContactSelection selected;
    size_t index = 0;
    assert(!selected.resolve(rows, index));
    // A display number alone is not an address without a protocol owner.
    selected.bind(rows[0]);
    assert(!selected.resolve(rows, index));
    rows[0].protocol = rows[1].protocol = chat::contacts::NodeProtocolType::Meshtastic;
    selected.bind(rows[0]);
    std::swap(rows[0], rows[1]);
    assert(selected.resolve(rows, index) && index == 1);
    rows[1].protocol = chat::contacts::NodeProtocolType::Reticulum;
    assert(!selected.resolve(rows, index));
    rows[1].reticulum_identity.valid = true;
    rows[1].reticulum_identity.destination_hash[0] = 7;
    selected.bind(rows[1]);
    rows[0] = rows[1];
    rows[1].reticulum_identity.destination_hash[0] = 9;
    assert(selected.resolve(rows, index) && index == 0);
    rows.erase(rows.begin());
    assert(!selected.resolve(rows, index));
    rows.clear();
    assert(!selected.resolve(rows, index));
    assert(!ui::presentation_sources::gpsEnabled());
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
    assert(ui::presentation_sources::gpsEnabled());

    assert(edit(config, "map_source", "1").ok && config.value.map_source == 1);
    assert(edit(config, "map_coord", "2").ok);
    assert(edit(config, "map_coord_system", "next").ok && config.value.map_coord_system == 0);
    assert(edit(config, "map_contour", "1").ok && config.value.map_contour_enabled);
    {
        using namespace ui::presentation_sources;
        const auto before = readMapLayers();
        assert(before.map_source == 1 && before.contour_enabled && before.coord_system == 0);
        const int writes = config.commits;
        config.ready = false;
        assert(setMapLayer(MapLayerField::Source, 2).failure == ui::UiActionFailure::NotReady);
        config.ready = true;
        assert(!setMapLayer(MapLayerField::Source, 3).ok);
        assert(!setMapLayer(MapLayerField::Contour, 2).ok);
        assert(!setMapLayer(static_cast<MapLayerField>(99), 0).ok);
        assert(config.commits == writes && readMapLayers().map_source == 1);
        assert(setMapLayer(MapLayerField::Source, 2).ok);
        assert(config.commits == writes + 1 && config.changes.bits() == app::AppConfigChangeSet::map().bits());
        assert(setMapLayer(MapLayerField::Contour, 0).ok);
        const auto after = readMapLayers();
        assert(after.map_source == 2 && !after.contour_enabled && after.coord_system == before.coord_system);
        assert(config.commits == writes + 2 && config.changes.bits() == app::AppConfigChangeSet::map().bits());
    }
    {
        using namespace ui::presentation_sources;
        static_assert(sizeof(MapLayerSettings) == 4);
        config.value.gps_coord_format = 2;
        assert(readMapLayers().coord_format == 2);
        config.value.gps_coord_format = 0;
        const int writes = config.commits;
        assert(!setActiveRoute("").ok);
        assert(!setActiveRoute(std::string_view("abc\0def", 7)).ok);
        assert(!setActiveRoute(std::string(sizeof(config.value.route_path), 'a')).ok);
        assert(!readRouteSelection().enabled && config.commits == writes);
        const std::string longest(sizeof(config.value.route_path) - 1, 'x');
        assert(setActiveRoute(longest).ok && longest == readRouteSelection().path);
        assert(config.changes.bits() == app::AppConfigChangeSet::route().bits());
        assert(setActiveRoute("/nav/route?.kml").ok && readRouteSelection().degraded());
        assert(readRouteSelection().inDirectory("/nav") && !readRouteSelection().inDirectory("/na"));
        assert(!std::strcmp(readRouteSelection().name(), "route?.kml"));
        static int swaps = 0;
        static int previous = 0;
        previous = config.commits;
        auto swap = []()
        {
            assert(config.commits == previous);
            assert(!std::strcmp(config.value.route_path, "/nav/replacement.tmroute"));
            ++swaps;
        };
        config.ready = false;
        assert(setActiveRoute("/nav/replacement.tmroute", swap).failure == ui::UiActionFailure::NotReady);
        assert(!clearActiveRoute().ok && swaps == 0 && config.commits == previous && readRouteSelection().degraded());
        config.ready = true;
        assert(setActiveRoute("/nav/replacement.tmroute", swap).ok);
        assert(swaps == 1 && config.commits == previous + 1 && !readRouteSelection().degraded());
        assert(clearActiveRoute().ok && config.commits == previous + 2);
        assert(!readRouteSelection().enabled && !readRouteSelection().path[0] && !readRouteSelection().name()[0]);
        assert(setActiveRoute("/nav/test.kml").ok);
        const int activated = config.commits;
        int attempts = 0;
        auto remove = [&](const std::string& path)
        {
            ++attempts;
            if (path == "/routes/test.kml") return true;
            assert(path == "/nav/test.kml" && !readRouteSelection().enabled);
            return false;
        };
        config.ready = false;
        assert(deleteStoredRoute("/routes/test.kml", remove).ok && readRouteSelection().enabled);
        assert(deleteStoredRoute("/nav/test.kml", remove).failure == ui::UiActionFailure::NotReady);
        assert(attempts == 1 && config.commits == activated);
        config.ready = true;
        assert(deleteStoredRoute("/nav/test.kml", remove).failure == ui::UiActionFailure::StorageError);
        assert(attempts == 2 && config.commits == activated + 1 && !readRouteSelection().enabled);
        assert(deleteStoredRoute("/nav/test.kml", [](const auto&)
                                 { return true; })
                   .ok);
        assert(config.commits == activated + 1);
    }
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
    config.value.mesh_protocol = chat::MeshProtocol::Meshtastic;
    assert(radio(config, "net_freq_offset", "-0.125").ok && config.value.meshtastic_config.frequency_offset_mhz == -0.125F);
    assert(radio(config, "net_override_freq", "915.5").ok && config.value.meshtastic_config.override_frequency_mhz == 915.5F);
    config.value.mesh_protocol = chat::MeshProtocol::Reticulum;
    assert(radio(config, "net_override_freq", "868.5").ok && config.value.reticulumConfig().override_frequency_mhz == 868.5F);
    assert(config.value.meshtastic_config.override_frequency_mhz == 915.5F);
    config.value.mesh_protocol = chat::MeshProtocol::MeshCore;
    const int radio_commits = config.commits;
    assert(!radio(config, "net_override_freq", "next").ok);
    assert(!radio(config, "net_freq_offset", "nan").ok);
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

    using settings::ui::SettingId;
    static settings::ui::SettingsData fields;
    auto& sink = ui::presentation_sources::runtime_settings_action_sink();
    {
        struct Admin final : app::IAppAdminFacade
        {
            int nodes = 0, messages = 0, broadcasts = 0;
            void clearNodeDb() override { ++nodes; }
            void clearMessageDb() override { ++messages; }
            void broadcastNodeInfo() override { ++broadcasts; }
        } admin;
        ui::presentation_sources::RuntimeSettingsAdmin commands(admin);
        commands.resetNodes();
        assert(admin.nodes == 1 && platform::ui::settings_store::cleared == 3 && !admin.messages);
        commands.clearMessages();
        assert(admin.messages == 1 && !admin.broadcasts);
        commands.publishIdentity(fields);
        assert(admin.broadcasts == 1 && admin.nodes == 1 && admin.messages == 1);
    }
    {
        const int writes = config.commits, mesh_updates = config.apply_mesh;
        auto save = [&](SettingId id, const char* value)
        { return sink.applyChannelText(id, value, fields); };
        config.ready = false;
        assert(save(SettingId::MtPrimaryName, "first").failure == ui::UiActionFailure::NotReady);
        assert(save(SettingId::ChatUser, "other").failure == ui::UiActionFailure::Unsupported);
        config.ready = true;
        config.value.mesh_protocol = chat::MeshProtocol::Meshtastic;
        auto& mt = config.value.meshtastic_config;
        assert(save(SettingId::MtPrimaryName, "first").ok && !std::strcmp(mt.primary_channel_name, "first"));
        assert(save(SettingId::MtSecondaryName, "second").ok && !std::strcmp(mt.secondary_channel_name, "second"));
        assert(save(SettingId::MtPrimaryKey, "abcdefghijklmnop").ok && mt.primary_key[0] == 'a');
        assert(save(SettingId::MtSecondaryKey, "ponmlkjihgfedcba").ok && mt.secondary_key[0] == 'p');
        assert(!save(SettingId::MtPrimaryKey, "bad").ok && mt.primary_key[0] == 'a');
        assert(save(SettingId::ChatPsk, "1234567890123456").ok && mt.secondary_key[0] == '1');
        config.value.mesh_protocol = chat::MeshProtocol::MeshCore;
        fields.mc_channel_slot = 1;
        auto& mc = config.value.meshcore_config;
        auto& entry = mc.meshCoreChannel(1);
        assert(save(SettingId::McChannelName, "local").ok && entry.enabled && !std::strcmp(entry.name, "local"));
        assert(save(SettingId::McChannelKey, "1234567890123456").ok && entry.key[0] == '1');
        fields.mc_channel_slot = 0;
        assert(save(SettingId::ChatPsk, "abcdefghijklmnop").ok && entry.key[0] == 'a');
        assert(!save(SettingId::ChatPsk, "bad").ok && entry.key[0] == 'a');
        assert(config.commits == writes + 8 && config.apply_mesh == mesh_updates + 8);
    }
    {
        namespace network = platform::ui::reticulum_network_config;
        const int before = config.apply_mesh;
        // A LoRa interface precedes the two TCP slots.
        network::endpoints.interfaces[1].type = chat::reticulum::NetworkInterfaceType::TcpClient;
        network::endpoints.interface_count = 2;
        fields.rt_tcp_slot = 1;
        std::strcpy(fields.rt_wifi_gateway_host, "example.invalid");
        std::strcpy(fields.rt_wifi_gateway_port, "65535");
        assert(sink.applyTcpEndpoint(SettingId::RtWifiHost, fields).ok);
#if defined(TRAIL_MATE_PLATFORM_LINUX)
        assert(network::updates == 1 && network::endpoints.interfaces[2].target_port == 65535);
        assert(!std::strcmp(fields.rt_wifi_gateway_host, "example.invalid"));
        std::strcpy(fields.rt_wifi_gateway_port, "65536");
        assert(!sink.applyTcpEndpoint(SettingId::RtWifiPort, fields).ok);
        assert(!std::strcmp(fields.rt_wifi_gateway_port, "65535") && network::updates == 1);
        network::reject = true;
        std::strcpy(fields.rt_wifi_gateway_host, "rejected.invalid");
        assert(!sink.applyTcpEndpoint(SettingId::RtWifiHost, fields).ok);
        assert(!std::strcmp(fields.rt_wifi_gateway_host, "example.invalid"));
        assert(!sink.applyTcpEndpoint(SettingId::RtTcpDefaults, fields).ok && fields.rt_tcp_slot == 1);
        network::reject = false;
        assert(sink.applyTcpEndpoint(SettingId::RtTcpDefaults, fields).ok && fields.rt_tcp_slot == 0);
        assert(!fields.rt_wifi_gateway_host[0] && !std::strcmp(fields.rt_wifi_gateway_port, "4242"));
        assert(config.apply_mesh == before);
#else
        assert(!std::strcmp(config.value.reticulumConfig().reticulum_wifi_gateway_host, "example.invalid"));
        assert(sink.applyTcpEndpoint(SettingId::RtWifiPort, fields).ok);
        assert(config.value.reticulumConfig().reticulum_wifi_gateway_port == 65535 && config.apply_mesh == before + 2);
#endif
        fields.mc_channel_slot = 0;
        fields.mc_channel_enabled = false;
        assert(sink.applyChannelAction(SettingId::McChannelEnabled, fields).ok && fields.mc_channel_enabled);
        fields.mc_channel_slot = 1;
        fields.mc_channel_enabled = false;
        assert(sink.applyChannelAction(SettingId::McChannelEnabled, fields).ok && !fields.mc_channel_enabled);
        assert(!config.value.meshcore_config.meshCoreChannel(1).enabled);
        config.ready = false;
        const int writes = config.commits;
        assert(!sink.resetMesh(fields).ok && !platform::ui::settings_store::resets && config.commits == writes);
        config.ready = true;
        assert(sink.resetMesh(fields).ok && platform::ui::settings_store::resets == 1 && config.commits == writes + 1);
        assert(fields.chat_region == app::AppConfig::kDefaultRegionCode && !fields.chat_psk[0]);
        assert(config.changes.bits() == app::AppConfigChangeSet::mesh().bits());
    }
    {
        using Fields = ui::presentation_sources::RuntimeSettingsFields;
        auto& cfg = config.value;
        const int writes = config.commits;
        cfg.mesh_protocol = chat::MeshProtocol::Meshtastic;
        cfg.gps_interval_ms = 0;
        cfg.map_source = 99;
        cfg.meshtastic_config.tx_power = 30;
        cfg.meshtastic_config.override_frequency_mhz = 914.125F;
        cfg.meshtastic_mqtt_port = 0;
        Fields::load(fields);
        assert(fields.chat_protocol == static_cast<int>(cfg.mesh_protocol));
        assert(fields.map_source == 0 && fields.net_tx_power == Fields::kNetTxPowerMax);
        assert(!std::strcmp(fields.net_override_freq, "914.125") && !std::strcmp(fields.mt_mqtt_port, "1883"));
        assert(!std::strcmp(Fields::commandKey(SettingId::NetTxEnabled), "mt_tx"));
        std::strcpy(fields.mt_mqtt_host, "unsaved");
        cfg.meshtastic_mqtt_port = 8883;
        Fields::refresh(SettingId::MtMqttPort, fields);
        assert(!std::strcmp(fields.mt_mqtt_port, "8883") && !std::strcmp(fields.mt_mqtt_host, "unsaved"));
        cfg.mesh_protocol = chat::MeshProtocol::MeshCore;
        auto& mc = cfg.meshcore_config;
        mc.meshcore_channel_slot = 1;
        mc.meshCoreChannel(1).key[0] = 0x12;
        Fields::load(fields);
        assert(fields.mc_channel_slot == 1 && !std::strncmp(fields.chat_psk, "12", 2));
        assert(!std::strcmp(Fields::commandKey(SettingId::NetTxEnabled), "mc_tx"));
        std::strcpy(fields.mc_freq, "draft");
        mc.meshcore_region_preset = 0;
        Fields::refresh(SettingId::McRegionPreset, fields);
        assert(!std::strcmp(fields.mc_freq, "draft"));
        mc.meshcore_region_preset = 1;
        mc.meshcore_freq_mhz = 433.125F;
        Fields::refresh(SettingId::McRegionPreset, fields);
        assert(!std::strcmp(fields.mc_freq, "433.125"));
        cfg.mesh_protocol = chat::MeshProtocol::Reticulum;
        cfg.reticulumConfig().override_frequency_mhz = 868.5F;
        Fields::load(fields);
        assert(!fields.chat_psk[0] && !std::strcmp(fields.net_override_freq, "868.500"));
        assert(!std::strcmp(Fields::commandKey(SettingId::NetTxEnabled), "rt_tx"));
        assert(!std::strcmp(Fields::commandKey(SettingId::NetBw), "rt_bandwidth"));
        cfg.reticulumConfig().reticulum_interface_policy = chat::ReticulumInterfacePolicy::WifiGatewayOnly;
        cfg.reticulumConfig().reticulum_lora_enabled = false;
        Fields::refresh(SettingId::RtBearer, fields);
        assert(!fields.rt_lora_enabled && fields.rt_bearer_policy == static_cast<int>(chat::ReticulumInterfacePolicy::WifiGatewayOnly));
        assert(config.commits == writes);
    }
    {
        using namespace ui::presentation_sources;
        using Protocol = chat::MeshProtocol;
        auto& cfg = config.value;
        AirProfile observed;
        observed.frequency_mhz = 433.125F;
        observed.bw_khz = 250;
        observed.sf = 9;
        observed.cr = 6;
        const int commits = config.commits, applied = config.apply_mesh;
        cfg.mesh_protocol = Protocol::Meshtastic;
        config.ready = false;
        assert(applyObservedProfile(config, Protocol::Meshtastic, observed).failure == ui::UiActionFailure::NotReady);
        config.ready = true;
        assert(applyObservedProfile(config, Protocol::MeshCore, observed).failure == ui::UiActionFailure::Rejected);
        assert(config.commits == commits && config.apply_mesh == applied);
        for (auto protocol : {Protocol::Meshtastic, Protocol::MeshCore, Protocol::Reticulum, Protocol::RNode})
        {
            cfg.mesh_protocol = protocol;
            const auto normalized = probeProtocol(protocol);
            const auto power = cfg.activeMeshConfig().tx_power;
            assert(applyObservedProfile(config, normalized, observed).ok);
            assert(cfg.activeMeshConfig().tx_power == power);
            if (normalized == Protocol::MeshCore)
            {
                auto& mc = cfg.meshcore_config;
                assert(!mc.meshcore_region_preset && mc.meshcore_freq_mhz == observed.frequency_mhz);
                assert(mc.meshcore_bw_khz == 250 && mc.meshcore_sf == 9 && mc.meshcore_cr == 6);
            }
            else
            {
                auto& mesh = normalized == Protocol::Reticulum ? cfg.reticulumConfig() : cfg.meshtastic_config;
                assert(!mesh.use_preset && mesh.override_frequency_mhz == observed.frequency_mhz);
                assert(mesh.bandwidth_khz == 250 && mesh.spread_factor == 9 && mesh.coding_rate == 6);
                assert(!mesh.frequency_offset_mhz);
            }
            assert(config.changes.bits() == app::AppConfigChangeSet::mesh().bits());
        }
        assert(config.commits == commits + 4 && config.apply_mesh == applied + 4);
    }
    const int channel_commits = config.commits;
    const int applied = config.apply_mesh;
    const int cancelled = config.cancelled;
    config.ready = false;
    assert(sink.applyChannelAction(SettingId::McChannelClear, fields).failure == ui::UiActionFailure::NotReady);
    config.ready = true;
    assert(sink.applyChannelAction(SettingId::Unknown, fields).failure == ui::UiActionFailure::Unsupported);
    assert(config.commits == channel_commits && config.apply_mesh == applied && config.cancelled == cancelled);
    fields.mc_channel_slot = 1;
    int completed = 0;
    for (const auto id : {SettingId::MtPrimaryKeyGenerate, SettingId::MtSecondaryKeyGenerate,
                          SettingId::McChannelKeyGenerate, SettingId::McChannelClear})
    {
        assert(sink.applyChannelAction(id, fields).ok);
        ++completed;
        assert(config.commits == channel_commits + completed && config.apply_mesh == applied + completed);
        assert(config.changes.contains(app::AppConfigChangeDomain::Channels));
        if (id == SettingId::McChannelKeyGenerate)
        {
            assert(fields.mc_channel_enabled && fields.mc_channel_key[0]);
        }
    }
    assert(fields.mt_primary_key[0] && fields.mt_secondary_key[0]);
    assert(!fields.mc_channel_enabled && !fields.mc_channel_key[0]);
    fields.mc_channel_slot = 0;
    assert(sink.applyChannelAction(SettingId::McChannelClear, fields).ok);
    assert(fields.mc_channel_enabled && std::strcmp(fields.mc_channel_name, "Public") == 0);
    assert(config.commits == channel_commits + 5 && config.apply_mesh == applied + 5);

    {
        using namespace ui::presentation_sources;
        BroadcastTargetSpec target;
        auto& cfg = config.value;
        using chat::channels::checkTextTarget;
        using Status = chat::channels::Status;
        using Protocol = chat::MeshProtocol;
        using Channel = chat::ChannelId;
        cfg.mesh_protocol = chat::MeshProtocol::Meshtastic;
        cfg.primary_enabled = true;
        cfg.secondary_enabled = false;
        assert(!readBroadcastTarget(-1, target) && !readBroadcastTarget(8, target));
        assert(readBroadcastTarget(0, target) && target.chat_supported);
        assert(readBroadcastTarget(1, target) && !target.enabled && !target.chat_supported);
        assert(target.channel == chat::ChannelId::SECONDARY);
        cfg.secondary_enabled = true;
        assert(readBroadcastTarget(1, target) && target.chat_supported);
        assert(readBroadcastTarget(7, target) && !target.enabled && !target.chat_supported);
        assert(target.channel == Channel::MAX_CHANNELS && !*broadcastTargetName(target));
        assert(!std::strcmp(broadcastTargetFailure(target), "MT send uses slot 0/1 only"));
        assert(broadcastTargetCount(Protocol::Meshtastic) == 8 && chat::channels::channelCount(Protocol::Meshtastic) == 2);
        assert(checkTextTarget({static_cast<Channel>(7), 0, Protocol::Meshtastic}, cfg) == Status::Unsupported);
        const chat::ConversationId secondary(Channel::SECONDARY, 0, Protocol::Meshtastic);
        assert(checkTextTarget(secondary, cfg) == Status::Ready);
        cfg.secondary_enabled = false;
        assert(checkTextTarget(secondary, cfg) == Status::Disabled);
        assert(checkTextTarget({Channel::SECONDARY, 42, Protocol::Meshtastic}, cfg) == Status::Ready);
        cfg.secondary_enabled = true;
        std::memset(cfg.meshtastic_config.secondary_key, 0, sizeof(cfg.meshtastic_config.secondary_key));
        assert(checkTextTarget(secondary, cfg) == Status::MissingKey);
        assert(readBroadcastTarget(1, target) && !std::strcmp(broadcastTargetStatus(target), "Key missing"));
        std::memset(cfg.meshtastic_config.primary_key, 0, sizeof(cfg.meshtastic_config.primary_key));
        assert(checkTextTarget({Channel::PRIMARY, 0, Protocol::Meshtastic}, cfg) == Status::Ready);
        cfg.mesh_protocol = chat::MeshProtocol::MeshCore;
        assert(readBroadcastTarget(0, target) && target.chat_supported);
        assert(std::strcmp(broadcastTargetName(target), "Public") == 0);
        assert(checkTextTarget(secondary, cfg) == Status::Unsupported);
        assert(!std::strcmp(broadcastTargetStatus(target), "Public"));
        auto& public_slot = cfg.meshcore_config.meshCoreChannel(0);
        public_slot.enabled = false;
        assert(!readBroadcastTarget(-1, target));
        assert(readBroadcastTarget(0, target) && !target.chat_supported && target.status == Status::Disabled);
        public_slot.enabled = true;
        public_slot.key[0] = 1;
        assert(readBroadcastTarget(0, target) && target.chat_supported && !std::strcmp(broadcastTargetStatus(target), "Ready"));
        auto& slot = cfg.meshcore_config.meshCoreChannel(1);
        slot.enabled = true;
        assert(readBroadcastTarget(1, target) && target.enabled && !target.chat_supported);
        slot.key[0] = 1;
        assert(readBroadcastTarget(1, target) && target.chat_supported);
        assert(!readBroadcastTarget(chat::kMeshCoreChannelMaxCount, target));
        const auto last = static_cast<Channel>(7);
        auto& seventh = cfg.meshcore_config.meshCoreChannel(7);
        seventh = {};
        const chat::ConversationId group(last, 0, Protocol::MeshCore);
        const chat::ConversationId direct(last, 42, Protocol::MeshCore);
        assert(checkTextTarget(group, cfg) == Status::Disabled);
        assert(checkTextTarget(direct, cfg) == Status::Ready);
        seventh.enabled = true;
        assert(checkTextTarget(group, cfg) == Status::MissingKey);
        assert(checkTextTarget(direct, cfg) == Status::Ready);
        seventh.key[15] = 1;
        assert(checkTextTarget(group, cfg) == Status::Ready);
        assert(readBroadcastTarget(7, target) && target.channel == last);
        seventh.enabled = false;
        assert(checkTextTarget(group, cfg) == Status::Disabled);
        assert(checkTextTarget({Channel::PRIMARY, UINT32_MAX, Protocol::MeshCore}, cfg) == Status::Unsupported);
        assert(checkTextTarget({Channel::TEAM, 0, Protocol::MeshCore}, cfg) == Status::Unsupported);
        cfg.mesh_protocol = chat::MeshProtocol::Reticulum;
        assert(readBroadcastTarget(0, target) && target.enabled && !target.chat_supported);
        assert(target.channel_index == 0 && target.channel == chat::ChannelId::PRIMARY);
        assert(!readBroadcastTarget(1, target));
        assert(!chat::channels::channelCount(Protocol::Reticulum));
        chat::ConversationId destination(Channel::PRIMARY, 0, Protocol::Reticulum);
        assert(checkTextTarget(destination, cfg) == Status::Unsupported);
        destination.reticulum_identity.valid = true;
        destination.reticulum_identity.destination_hash[15] = 42;
        assert(checkTextTarget(destination, cfg) == Status::Ready);
        destination.channel = Channel::SECONDARY;
        assert(chat::infra::validMeshChannel(Protocol::Reticulum, destination.channel));
        assert(checkTextTarget(destination, cfg) == Status::Unsupported);
        assert(!broadcastTargetCount(static_cast<Protocol>(0xfe)));
        assert(config.commits == channel_commits + 5 && config.apply_mesh == applied + 5);
    }
}
