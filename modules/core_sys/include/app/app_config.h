/**
 * @file app_config.h
 * @brief Application configuration
 */

#pragma once

#include "chat/domain/chat_policy.h"
#include "chat/domain/chat_types.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "gps/domain/motion_config.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace app
{

struct AprsConfig
{
    bool enabled;
    char igate_callsign[16];
    uint8_t igate_ssid;
    char tocall[16];
    char path[64];
    uint16_t tx_min_interval_s;
    uint16_t dedupe_window_s;
    char symbol_table;
    char symbol_code;
    uint16_t position_interval_s;
    uint8_t node_map_len;
    uint8_t node_map[255];
    bool self_enable;
    char self_callsign[16];

    AprsConfig()
        : enabled(false),
          igate_ssid(0),
          tx_min_interval_s(0),
          dedupe_window_s(0),
          symbol_table(0),
          symbol_code(0),
          position_interval_s(0),
          node_map_len(0),
          self_enable(false)
    {
        igate_callsign[0] = '\0';
        tocall[0] = '\0';
        path[0] = '\0';
        self_callsign[0] = '\0';
        memset(node_map, 0, sizeof(node_map));
    }
};

/**
 * @brief Application configuration
 */
struct AppConfig
{
    static constexpr uint8_t kDefaultRegionCode = 4; // Meshtastic CN
    static constexpr float kMeshCoreDefaultFreqMHz = 869.525f;
    static constexpr float kMeshCoreDefaultBwKHz = 250.0f;
    static constexpr uint8_t kMeshCoreDefaultSf = 11;
    static constexpr uint8_t kMeshCoreDefaultCr = 5;
    static constexpr int8_t kMeshCoreDefaultTxPowerDbm = 20;
    static constexpr float kRNodeDefaultFreqMHz = 869.525f;
    static constexpr float kRNodeDefaultBwKHz = 125.0f;
    static constexpr uint8_t kRNodeDefaultSf = 9;
    static constexpr uint8_t kRNodeDefaultCr = 5;
    static constexpr int8_t kRNodeDefaultTxPowerDbm = 17;
    static constexpr int8_t kTxPowerMinDbm = -9;
    static constexpr std::size_t kMqttHostMaxLen = 63;
    static constexpr std::size_t kMqttRootMaxLen = 63;
    static constexpr std::size_t kMqttUsernameMaxLen = 63;
    static constexpr std::size_t kMqttPasswordMaxLen = 63;
    static constexpr const char* kDefaultMeshtasticMqttHost = "mqtt.meshtastic.org";
    static constexpr const char* kDefaultMeshtasticMqttUsername = "meshdev";
    static constexpr const char* kDefaultMeshtasticMqttPassword = "large4cats";
    static constexpr const char* kDefaultMeshtasticMqttRoot = "msh/CN";
    static constexpr const char* kDefaultMeshCoreMqttHost = "test.mosquitto.org";
    static constexpr const char* kDefaultMeshCoreMqttRoot = "meshcore";
#if defined(TRAIL_MATE_LORA_TX_POWER_MAX_DBM)
    // Board/module capability must be declared per build target.
    // Examples: SX1262 22S => 22 dBm, 30S => 30 dBm, 33S => 33 dBm.
    static constexpr int8_t kTxPowerMaxDbm = TRAIL_MATE_LORA_TX_POWER_MAX_DBM;
#elif defined(__INTELLISENSE__)
    // Keep IDE parsing usable when build flags are not loaded.
    static constexpr int8_t kTxPowerMaxDbm = 22;
#else
#error "Define TRAIL_MATE_LORA_TX_POWER_MAX_DBM for this build target."
#endif
    // Chat settings
    chat::ChatPolicy chat_policy;
    chat::MeshConfig meshtastic_config;
    chat::MeshConfig meshcore_config;
    chat::MeshConfig rnode_config;
    chat::MeshProtocol mesh_protocol;
    bool meshtastic_mqtt_enabled;
    bool meshtastic_mqtt_uplink_enabled;
    bool meshtastic_mqtt_downlink_enabled;
    char meshtastic_mqtt_host[kMqttHostMaxLen + 1];
    uint16_t meshtastic_mqtt_port;
    char meshtastic_mqtt_root[kMqttRootMaxLen + 1];
    char meshtastic_mqtt_username[kMqttUsernameMaxLen + 1];
    char meshtastic_mqtt_password[kMqttPasswordMaxLen + 1];

    // Device settings
    char node_name[32];
    char short_name[16];
    bool ble_enabled;

    // Channel settings
    bool primary_enabled;
    bool secondary_enabled;
    bool primary_uplink_enabled;
    bool primary_downlink_enabled;
    bool secondary_uplink_enabled;
    bool secondary_downlink_enabled;
    bool primary_channel_has_module_settings;
    uint32_t primary_channel_position_precision;
    bool primary_channel_is_muted;
    bool secondary_channel_has_module_settings;
    uint32_t secondary_channel_position_precision;
    bool secondary_channel_is_muted;
    uint8_t secondary_key[chat::kMeshtasticChannelKeyMaxLen]; // Legacy mirror of Meshtastic secondary PSK.

    // GPS settings
    bool gps_enabled;
    uint32_t gps_init_baud;
    uint32_t gps_init_probe_ms;
    uint8_t gps_init_profile;
    uint8_t gps_init_rxm_policy;
    uint8_t gps_init_gnss_policy;
    uint8_t gps_init_nmea_policy;
    uint32_t gps_interval_ms;
    uint8_t gps_mode;
    uint8_t gps_sat_mask;
    uint8_t gps_strategy;
    uint8_t gps_alt_ref;
    uint8_t gps_coord_format;
    gps::MotionConfig motion_config;
    uint8_t external_nmea_output_hz;
    uint8_t external_nmea_sentence_mask;

    // Map settings
    uint8_t map_coord_system;
    uint8_t map_source;
    bool map_contour_enabled;
    bool map_track_enabled;
    uint8_t map_track_interval;
    uint8_t map_track_format;

    // Chat settings (UI defaults)
    uint8_t chat_channel;

    // Network settings
    bool net_duty_cycle;
    uint8_t net_channel_util;

    // Privacy settings
    uint8_t privacy_encrypt_mode;

    // Tracker route settings
    bool route_enabled;
    char route_path[96];

    // APRS/iGate settings (optional persistence for host)
    AprsConfig aprs;

    AppConfig()
    {
        chat_policy = chat::ChatPolicy::outdoor();
        meshtastic_config = chat::MeshConfig();
        meshtastic_config.region = kDefaultRegionCode;
        meshtastic_config.use_preset = true;
        meshtastic_config.modem_preset = 0;
        meshtastic_config.bandwidth_khz = 250.0f;
        meshtastic_config.spread_factor = 11;
        meshtastic_config.coding_rate = 5;
        meshtastic_config.tx_power = 14;
        meshtastic_config.hop_limit = 2;
        meshtastic_config.tx_enabled = true;
        meshtastic_config.override_duty_cycle = false;
        meshtastic_config.channel_num = 0;
        meshtastic_config.frequency_offset_mhz = 0.0f;
        meshtastic_config.override_frequency_mhz = 0.0f;

        meshcore_config = chat::MeshConfig();
        applyMeshCoreFactoryDefaults();
        rnode_config = chat::MeshConfig();
        applyReticulumFactoryDefaults();
        mesh_protocol = chat::MeshProtocol::Reticulum;
        applyMeshtasticMqttFactoryDefaults();
        node_name[0] = '\0';
        short_name[0] = '\0';
        ble_enabled = false;
        primary_enabled = true;
        secondary_enabled = false;
        primary_uplink_enabled = true;
        primary_downlink_enabled = true;
        secondary_uplink_enabled = false;
        secondary_downlink_enabled = false;
        primary_channel_has_module_settings = false;
        primary_channel_position_precision = 0;
        primary_channel_is_muted = false;
        secondary_channel_has_module_settings = false;
        secondary_channel_position_precision = 0;
        secondary_channel_is_muted = false;
        memset(secondary_key, 0, sizeof(secondary_key));
        gps_enabled = true;
        gps_init_baud = 0;
        gps_init_probe_ms = 900;
        gps_init_profile = 0;
        gps_init_rxm_policy = 0;
        gps_init_gnss_policy = 0;
        gps_init_nmea_policy = 0;
        gps_interval_ms = 60000;
        gps_mode = 0;
        gps_sat_mask = 0x1 | 0x8 | 0x4;
        gps_strategy = 0;
        gps_alt_ref = 0;
        gps_coord_format = 0;
        motion_config = gps::MotionConfig();
        external_nmea_output_hz = 0;
        external_nmea_sentence_mask = 0;

        map_coord_system = 0;
        map_source = 0;
        map_contour_enabled = false;
        map_track_enabled = false;
        map_track_interval = 1;
        map_track_format = 0;

        chat_channel = 0;

        net_duty_cycle = true;
        net_channel_util = 0;

        privacy_encrypt_mode = 1;
        route_enabled = false;
        route_path[0] = '\0';
        aprs = AprsConfig();
    }

    void applyMeshtasticMqttFactoryDefaults()
    {
        meshtastic_mqtt_enabled = false;
        meshtastic_mqtt_uplink_enabled = true;
        meshtastic_mqtt_downlink_enabled = true;
        strncpy(meshtastic_mqtt_host, kDefaultMeshtasticMqttHost,
                sizeof(meshtastic_mqtt_host) - 1);
        meshtastic_mqtt_host[sizeof(meshtastic_mqtt_host) - 1] = '\0';
        meshtastic_mqtt_port = 1883;
        strncpy(meshtastic_mqtt_root, kDefaultMeshtasticMqttRoot,
                sizeof(meshtastic_mqtt_root) - 1);
        meshtastic_mqtt_root[sizeof(meshtastic_mqtt_root) - 1] = '\0';
        strncpy(meshtastic_mqtt_username, kDefaultMeshtasticMqttUsername,
                sizeof(meshtastic_mqtt_username) - 1);
        meshtastic_mqtt_username[sizeof(meshtastic_mqtt_username) - 1] = '\0';
        strncpy(meshtastic_mqtt_password, kDefaultMeshtasticMqttPassword,
                sizeof(meshtastic_mqtt_password) - 1);
        meshtastic_mqtt_password[sizeof(meshtastic_mqtt_password) - 1] = '\0';
    }

    void applyMeshCoreFactoryDefaults()
    {
        meshcore_config.meshcore_region_preset = 0;
        meshcore_config.meshcore_freq_mhz = kMeshCoreDefaultFreqMHz;
        meshcore_config.meshcore_bw_khz = kMeshCoreDefaultBwKHz;
        meshcore_config.meshcore_sf = kMeshCoreDefaultSf;
        meshcore_config.meshcore_cr = kMeshCoreDefaultCr;
        meshcore_config.tx_power = kMeshCoreDefaultTxPowerDbm;
        meshcore_config.meshcore_client_repeat = false;
        meshcore_config.meshcore_rx_delay_base = 0.0f;
        meshcore_config.meshcore_airtime_factor = 1.0f;
        meshcore_config.meshcore_flood_max = 16;
        meshcore_config.meshcore_multi_acks = false;
        meshcore_config.meshcore_send_profile = chat::MeshCorePayloadSendProfile::AutoPreferV2;
        meshcore_config.meshcore_forward_profile = chat::MeshCoreForwardProfile::MultibyteOnly;
        meshcore_config.resetMeshCoreChannels();
        meshcore_config.meshcore_mqtt_enabled = false;
        meshcore_config.meshcore_mqtt_uplink_enabled = true;
        meshcore_config.meshcore_mqtt_downlink_enabled = true;
        strncpy(meshcore_config.meshcore_mqtt_host, kDefaultMeshCoreMqttHost,
                sizeof(meshcore_config.meshcore_mqtt_host) - 1);
        meshcore_config.meshcore_mqtt_host[sizeof(meshcore_config.meshcore_mqtt_host) - 1] = '\0';
        meshcore_config.meshcore_mqtt_port = 1883;
        strncpy(meshcore_config.meshcore_mqtt_root, kDefaultMeshCoreMqttRoot,
                sizeof(meshcore_config.meshcore_mqtt_root) - 1);
        meshcore_config.meshcore_mqtt_root[sizeof(meshcore_config.meshcore_mqtt_root) - 1] = '\0';
        meshcore_config.meshcore_mqtt_username[0] = '\0';
        meshcore_config.meshcore_mqtt_password[0] = '\0';
    }

    void applyRNodeFactoryDefaults()
    {
        rnode_config.use_preset = false;
        rnode_config.bandwidth_khz = kRNodeDefaultBwKHz;
        rnode_config.spread_factor = kRNodeDefaultSf;
        rnode_config.coding_rate = kRNodeDefaultCr;
        rnode_config.tx_power = kRNodeDefaultTxPowerDbm;
        rnode_config.tx_enabled = true;
        rnode_config.override_duty_cycle = false;
        rnode_config.override_frequency_mhz = kRNodeDefaultFreqMHz;
    }

    void applyReticulumFactoryDefaults()
    {
        applyRNodeFactoryDefaults();
        rnode_config.reticulum_lora_enabled = true;
        rnode_config.reticulum_wifi_gateway_enabled = true;
        rnode_config.reticulum_wifi_auto_connect = true;
        rnode_config.reticulum_anonymous_peer = false;
        rnode_config.reticulum_wifi_gateway_host[0] = '\0';
        rnode_config.reticulum_wifi_gateway_port = 4242;
        rnode_config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::All;
    }

    chat::MeshConfig& reticulumConfig()
    {
        return rnode_config;
    }

    const chat::MeshConfig& reticulumConfig() const
    {
        return rnode_config;
    }

    const chat::MeshConfig* meshConfigFor(chat::MeshProtocol protocol) const
    {
        switch (chat::infra::canonicalMeshProtocol(protocol))
        {
        case chat::MeshProtocol::Meshtastic:
            return &meshtastic_config;
        case chat::MeshProtocol::MeshCore:
            return &meshcore_config;
        case chat::MeshProtocol::Reticulum:
            return &reticulumConfig();
        default:
            return nullptr;
        }
    }

    // Legacy reference access is only for an already selected configuration.
    // Selection and runtime apply must check meshConfigFor before mutating state.
    const chat::MeshConfig& activeMeshConfig() const
    {
        const auto* selected = meshConfigFor(mesh_protocol);
        return selected ? *selected : meshtastic_config;
    }

    chat::MeshConfig& activeMeshConfig()
    {
        return const_cast<chat::MeshConfig&>(static_cast<const AppConfig&>(*this).activeMeshConfig());
    }
};

} // namespace app
