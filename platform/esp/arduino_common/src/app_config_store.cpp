#include "platform/esp/arduino_common/app_config_store.h"
#include "platform/esp/arduino_common/app_config_sd_tms_runtime.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/ui/reticulum_group_config_runtime.h"
#include "platform/ui/reticulum_group_metadata.h"
#include "platform/ui/reticulum_network_config_runtime.h"
#include "platform/ui/settings_reset_runtime.h"

#include <Arduino.h>
#include <Preferences.h>

#include <cstdio>

#include "platform/ui/setting_sensitivity.h"
#include "platform/ui/settings_store.h"

namespace app
{

bool loadAppConfigFromPreferences(AppConfig& config,
                                  Preferences& prefs,
                                  bool emit_logs);
bool saveAppConfigToPreferences(const AppConfig& config,
                                Preferences& prefs,
                                AppConfigChangeSet changes,
                                bool emit_logs);

namespace
{
// ESP NVS key names must stay within 15 characters.
constexpr const char* kChatKeyMeshOverrideDuty = "mesh_ovr_dc";
constexpr const char* kChatKeyMeshFreqOverride = "mesh_freq_ovr";
constexpr const char* kChatKeyMeshIgnoreMqtt = "mesh_ign_mqtt";
constexpr const char* kChatKeyMtMqttEnabled = "mt_mqtt_en";
constexpr const char* kChatKeyMtMqttUplink = "mt_mqtt_up";
constexpr const char* kChatKeyMtMqttDownlink = "mt_mqtt_down";
constexpr const char* kChatKeyMtMqttHost = "mt_mqtt_host";
constexpr const char* kChatKeyMtMqttPort = "mt_mqtt_port";
constexpr const char* kChatKeyMtMqttRoot = "mt_mqtt_root";
constexpr const char* kChatKeyMtMqttUser = "mt_mqtt_user";
constexpr const char* kChatKeyMtMqttPass = "mt_mqtt_pass";
constexpr const char* kLegacyMeshtasticMqttRoot = "msh";
constexpr const char* kChatKeyMcRegionPreset = "mc_reg_preset";
constexpr const char* kChatKeyMcMqttEnabled = "mc_mqtt_en";
constexpr const char* kChatKeyMcMqttUplink = "mc_mqtt_up";
constexpr const char* kChatKeyMcMqttDownlink = "mc_mqtt_down";
constexpr const char* kChatKeyMcMqttHost = "mc_mqtt_host";
constexpr const char* kChatKeyMcMqttPort = "mc_mqtt_port";
constexpr const char* kChatKeyMcMqttRoot = "mc_mqtt_root";
constexpr const char* kChatKeyMcMqttUser = "mc_mqtt_user";
constexpr const char* kChatKeyMcMqttPass = "mc_mqtt_pass";
constexpr const char* kChatKeySecondaryEnabled = "sec_enabled";
constexpr const char* kChatKeyPrimaryDownlink = "pri_downlink";
constexpr const char* kChatKeySecondaryUplink = "sec_uplink";
constexpr const char* kChatKeySecondaryDownlink = "sec_downlink";
constexpr const char* kChatKeyPrimaryHasModuleSettings = "pri_ch_mod";
constexpr const char* kChatKeySecondaryHasModuleSettings = "sec_ch_mod";
constexpr const char* kChatKeyPrimaryPositionPrecision = "pri_pos_prec";
constexpr const char* kChatKeySecondaryPositionPrecision = "sec_pos_prec";
constexpr const char* kChatKeyPrimaryChannelMuted = "pri_ch_muted";
constexpr const char* kChatKeySecondaryChannelMuted = "sec_ch_muted";
constexpr const char* kChatKeyPrimaryChannelName = "pri_ch_name";
constexpr const char* kChatKeySecondaryChannelName = "sec_ch_name";
constexpr const char* kChatKeyPrimaryChannelId = "pri_ch_id";
constexpr const char* kChatKeySecondaryChannelId = "sec_ch_id";
constexpr const char* kChatKeyPrimaryKeyLen = "pri_key_len";
constexpr const char* kChatKeySecondaryKeyLen = "sec_key_len";
constexpr const char* kChatKeyMaxChannels = "max_channels";
constexpr const char* kChatKeyRtLoraEnabled = "rt_lora_en";
constexpr const char* kChatKeyRtWifiEnabled = "rt_wifi_en";
constexpr const char* kChatKeyRtWifiAuto = "rt_wifi_auto";
constexpr const char* kChatKeyRtWifiHost = "rt_wifi_host";
constexpr const char* kChatKeyRtWifiPort = "rt_wifi_port";
constexpr const char* kChatKeyRtIfacePolicy = "rt_if_policy";
constexpr const char* kChatKeyRtAnonPeer = "rt_anon_peer";
constexpr const char* kChatKeyRtLocationRequests = "rt_loc_req";
constexpr const char* kGpsKeyInitBaud = "init_baud";
constexpr const char* kGpsKeyInitProbeMs = "init_probe_ms";
constexpr const char* kGpsKeyInitProfile = "init_profile";
constexpr const char* kGpsKeyInitRxmPolicy = "init_rxm_pol";
constexpr const char* kGpsKeyInitGnssPolicy = "init_gnss_pol";
constexpr const char* kGpsKeyInitNmeaPolicy = "init_nmea_pol";
constexpr const char* kGpsKeyMotionSensorId = "motion_sensor";
constexpr const char* kGpsKeyExternalNmeaSentence = "ext_nmea_sent";
constexpr const char* kSettingsKeyMapTrackInterval = "map_track_int";
constexpr const char* kSettingsKeyMapTrackFormat = "map_track_fmt";

const char* safe_label(const char* value)
{
    return value ? value : "<null>";
}

const char* bool_label(bool value)
{
    return value ? "true" : "false";
}

bool begin_namespace(Preferences& prefs,
                     const char* ns,
                     bool read_only,
                     const char* phase,
                     bool emit_logs)
{
    const bool ok = ns != nullptr && prefs.begin(ns, read_only);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][%s] ns=%s mode=%s open=%s\n",
                      safe_label(phase),
                      safe_label(ns),
                      read_only ? "ro" : "rw",
                      bool_label(ok));
    }
    return ok;
}

bool changes_require_chat_store(AppConfigChangeSet changes)
{
    return changes.intersects(AppConfigChangeSet::identity() |
                              AppConfigChangeSet::mesh() |
                              AppConfigChangeSet::channels());
}

bool changes_require_gps_store(AppConfigChangeSet changes)
{
    return changes.contains(AppConfigChangeDomain::Gps);
}

bool changes_require_settings_store(AppConfigChangeSet changes)
{
    return changes.intersects(AppConfigChangeSet::map() |
                              AppConfigChangeSet::chatUi() |
                              AppConfigChangeSet::network() |
                              AppConfigChangeSet::privacy() |
                              AppConfigChangeSet::route());
}

bool changes_require_aprs_store(AppConfigChangeSet changes)
{
    return changes.contains(AppConfigChangeDomain::Aprs);
}

bool get_bool_logged(Preferences& prefs,
                     const char* ns,
                     const char* key,
                     bool default_value,
                     bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const bool value = prefs.getBool(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=bool source=%s value=%s default=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      bool_label(value),
                      bool_label(default_value));
    }
    return value;
}

uint8_t get_uchar_logged(Preferences& prefs,
                         const char* ns,
                         const char* key,
                         uint8_t default_value,
                         bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const uint8_t value = prefs.getUChar(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=uchar source=%s value=%u default=%u\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<unsigned>(value),
                      static_cast<unsigned>(default_value));
    }
    return value;
}

int8_t get_char_logged(Preferences& prefs,
                       const char* ns,
                       const char* key,
                       int8_t default_value,
                       bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const int8_t value = prefs.getChar(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=char source=%s value=%d default=%d\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<int>(value),
                      static_cast<int>(default_value));
    }
    return value;
}

uint16_t get_ushort_logged(Preferences& prefs,
                           const char* ns,
                           const char* key,
                           uint16_t default_value,
                           bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const uint16_t value = prefs.getUShort(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=ushort source=%s value=%u default=%u\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<unsigned>(value),
                      static_cast<unsigned>(default_value));
    }
    return value;
}

uint32_t get_uint_logged(Preferences& prefs,
                         const char* ns,
                         const char* key,
                         uint32_t default_value,
                         bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const uint32_t value = prefs.getUInt(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=uint source=%s value=%lu default=%lu\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<unsigned long>(value),
                      static_cast<unsigned long>(default_value));
    }
    return value;
}

int get_int_logged(Preferences& prefs,
                   const char* ns,
                   const char* key,
                   int default_value,
                   bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const int value = prefs.getInt(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=int source=%s value=%d default=%d\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      value,
                      default_value);
    }
    return value;
}

float get_float_logged(Preferences& prefs,
                       const char* ns,
                       const char* key,
                       float default_value,
                       bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const float value = prefs.getFloat(key, default_value);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=float source=%s value=%.3f default=%.3f\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<double>(value),
                      static_cast<double>(default_value));
    }
    return value;
}

String get_string_logged(Preferences& prefs,
                         const char* ns,
                         const char* key,
                         const char* default_value,
                         bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const String value = prefs.getString(key, default_value ? default_value : "");
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=string source=%s len=%lu value=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<unsigned long>(value.length()),
                      ::platform::ui::settings::diagnostic_value(
                          key,
                          value.c_str()));
    }
    return value;
}

size_t get_bytes_logged(Preferences& prefs,
                        const char* ns,
                        const char* key,
                        void* buffer,
                        size_t len,
                        bool emit_logs)
{
    const bool exists = prefs.isKey(key);
    const size_t read = prefs.getBytes(key, buffer, len);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][READ] ns=%s key=%s type=bytes source=%s len=%lu\n",
                      safe_label(ns),
                      safe_label(key),
                      exists ? "stored" : "default",
                      static_cast<unsigned long>(read));
    }
    return read;
}

uint8_t normalize_stored_meshtastic_key(uint8_t* key,
                                        size_t capacity,
                                        uint8_t stored_len,
                                        size_t read_len)
{
    uint8_t normalized = chat::normalizeMeshtasticChannelKeyLen(key, capacity, stored_len);
    if (normalized == 0 && (read_len == chat::kMeshtasticChannelKeyDefaultLen ||
                            read_len == chat::kMeshtasticChannelKeyMaxLen))
    {
        normalized = chat::normalizeMeshtasticChannelKeyLen(key,
                                                            capacity,
                                                            static_cast<uint8_t>(read_len));
    }
    if (normalized < capacity)
    {
        memset(key + normalized, 0, capacity - normalized);
    }
    return normalized;
}

bool put_bool_logged(Preferences& prefs,
                     const char* ns,
                     const char* key,
                     bool value,
                     bool emit_logs)
{
    const bool ok = prefs.putBool(key, value) == sizeof(uint8_t);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=bool value=%s ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      bool_label(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_uchar_logged(Preferences& prefs,
                      const char* ns,
                      const char* key,
                      uint8_t value,
                      bool emit_logs)
{
    const bool ok = prefs.putUChar(key, value) == sizeof(uint8_t);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=uchar value=%u ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<unsigned>(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_char_logged(Preferences& prefs,
                     const char* ns,
                     const char* key,
                     int8_t value,
                     bool emit_logs)
{
    const bool ok = prefs.putChar(key, value) == sizeof(int8_t);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=char value=%d ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<int>(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_ushort_logged(Preferences& prefs,
                       const char* ns,
                       const char* key,
                       uint16_t value,
                       bool emit_logs)
{
    const bool ok = prefs.putUShort(key, value) == sizeof(uint16_t);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=ushort value=%u ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<unsigned>(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_uint_logged(Preferences& prefs,
                     const char* ns,
                     const char* key,
                     uint32_t value,
                     bool emit_logs)
{
    const bool ok = prefs.putUInt(key, value) == sizeof(uint32_t);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=uint value=%lu ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<unsigned long>(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_float_logged(Preferences& prefs,
                      const char* ns,
                      const char* key,
                      float value,
                      bool emit_logs)
{
    const bool ok = prefs.putFloat(key, value) == sizeof(float);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=float value=%.3f ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<double>(value),
                      bool_label(ok));
    }
    return ok;
}

bool put_string_logged(Preferences& prefs,
                       const char* ns,
                       const char* key,
                       const char* value,
                       bool emit_logs)
{
    const char* safe_value = value ? value : "";
    const size_t expected = strlen(safe_value);
    const bool ok = prefs.putString(key, safe_value) == expected;
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=string len=%lu ok=%s value=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<unsigned long>(expected),
                      bool_label(ok),
                      ::platform::ui::settings::diagnostic_value(
                          key,
                          safe_value));
    }
    return ok;
}

bool put_bytes_logged(Preferences& prefs,
                      const char* ns,
                      const char* key,
                      const void* value,
                      size_t len,
                      bool emit_logs)
{
    const bool ok = prefs.putBytes(key, value, len) == len;
    if (emit_logs)
    {
        Serial.printf("[AppCfg][WRITE] ns=%s key=%s type=bytes len=%lu ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      static_cast<unsigned long>(len),
                      bool_label(ok));
    }
    return ok;
}

bool remove_key_logged(Preferences& prefs,
                       const char* ns,
                       const char* key,
                       bool emit_logs)
{
    const bool existed = prefs.isKey(key);
    const bool ok = !existed || prefs.remove(key);
    if (emit_logs)
    {
        Serial.printf("[AppCfg][REMOVE] ns=%s key=%s existed=%s ok=%s\n",
                      safe_label(ns),
                      safe_label(key),
                      bool_label(existed),
                      bool_label(ok));
    }
    return ok;
}

void format_meshcore_channel_key(char* out, size_t out_len, uint8_t slot, const char* suffix)
{
    if (!out || out_len == 0)
    {
        return;
    }
    std::snprintf(out,
                  out_len,
                  "mc_ch%u_%s",
                  static_cast<unsigned>(chat::normalizeMeshCoreChannelSlot(slot)),
                  suffix ? suffix : "");
}

void log_config_summary(const char* phase, const AppConfig& config)
{
    Serial.printf("[AppCfg][%s][identity] protocol=%s node=%s short=%s ble=%s\n",
                  safe_label(phase),
                  chat::infra::meshProtocolName(config.mesh_protocol),
                  config.node_name,
                  config.short_name,
                  bool_label(config.ble_enabled));
    Serial.printf("[AppCfg][%s][radio] region=%u mc_preset=%u relay=%s hop_limit=%u chat_channel=%u tx_power_mt=%d tx_power_mc=%d tx_power_rn=%d primary_name=%s secondary_name=%s primary_id=%lu secondary_id=%lu primary_key_len=%u secondary_key_len=%u\n",
                  safe_label(phase),
                  static_cast<unsigned>(config.meshtastic_config.region),
                  static_cast<unsigned>(config.meshcore_config.meshcore_region_preset),
                  bool_label(config.chat_policy.enable_relay),
                  static_cast<unsigned>(config.chat_policy.hop_limit_default),
                  static_cast<unsigned>(config.chat_channel),
                  static_cast<int>(config.meshtastic_config.tx_power),
                  static_cast<int>(config.meshcore_config.tx_power),
                  static_cast<int>(config.rnode_config.tx_power),
                  config.meshtastic_config.primary_channel_name,
                  config.meshtastic_config.secondary_channel_name,
                  static_cast<unsigned long>(config.meshtastic_config.primary_channel_id),
                  static_cast<unsigned long>(config.meshtastic_config.secondary_channel_id),
                  static_cast<unsigned>(config.meshtastic_config.primary_key_len),
                  static_cast<unsigned>(config.meshtastic_config.secondary_key_len));
    Serial.printf("[AppCfg][%s][channel] primary=%s primary_uplink=%s primary_downlink=%s primary_module=%s primary_pos_prec=%lu primary_muted=%s secondary=%s secondary_uplink=%s secondary_downlink=%s secondary_module=%s secondary_pos_prec=%lu secondary_muted=%s\n",
                  safe_label(phase),
                  bool_label(config.primary_enabled),
                  bool_label(config.primary_uplink_enabled),
                  bool_label(config.primary_downlink_enabled),
                  bool_label(config.primary_channel_has_module_settings),
                  static_cast<unsigned long>(config.primary_channel_position_precision),
                  bool_label(config.primary_channel_is_muted),
                  bool_label(config.secondary_enabled),
                  bool_label(config.secondary_uplink_enabled),
                  bool_label(config.secondary_downlink_enabled),
                  bool_label(config.secondary_channel_has_module_settings),
                  static_cast<unsigned long>(config.secondary_channel_position_precision),
                  bool_label(config.secondary_channel_is_muted));
    Serial.printf("[AppCfg][%s][gps_init] baud=%lu probe_ms=%lu profile=%u rxm=%u gnss=%u nmea=%u\n",
                  safe_label(phase),
                  static_cast<unsigned long>(config.gps_init_baud),
                  static_cast<unsigned long>(config.gps_init_probe_ms),
                  static_cast<unsigned>(config.gps_init_profile),
                  static_cast<unsigned>(config.gps_init_rxm_policy),
                  static_cast<unsigned>(config.gps_init_gnss_policy),
                  static_cast<unsigned>(config.gps_init_nmea_policy));
    Serial.printf("[AppCfg][%s][gps] enabled=%s interval_ms=%lu mode=%u sat_mask=%u strategy=%u alt_ref=%u coord_fmt=%u motion_idle_ms=%lu sensor_id=%u external_nmea=%u sentence=%u\n",
                  safe_label(phase),
                  bool_label(config.gps_enabled),
                  static_cast<unsigned long>(config.gps_interval_ms),
                  static_cast<unsigned>(config.gps_mode),
                  static_cast<unsigned>(config.gps_sat_mask),
                  static_cast<unsigned>(config.gps_strategy),
                  static_cast<unsigned>(config.gps_alt_ref),
                  static_cast<unsigned>(config.gps_coord_format),
                  static_cast<unsigned long>(config.motion_config.idle_timeout_ms),
                  static_cast<unsigned>(config.motion_config.sensor_id),
                  static_cast<unsigned>(config.external_nmea_output_hz),
                  static_cast<unsigned>(config.external_nmea_sentence_mask));
    Serial.printf("[AppCfg][%s][map] coord=%u source=%u contour=%s track=%s track_interval=%u track_format=%u route=%s route_path=%s\n",
                  safe_label(phase),
                  static_cast<unsigned>(config.map_coord_system),
                  static_cast<unsigned>(config.map_source),
                  bool_label(config.map_contour_enabled),
                  bool_label(config.map_track_enabled),
                  static_cast<unsigned>(config.map_track_interval),
                  static_cast<unsigned>(config.map_track_format),
                  bool_label(config.route_enabled),
                  config.route_path);
    Serial.printf("[AppCfg][%s][privacy] duty_cycle=%s net_util=%u encrypt=%u\n",
                  safe_label(phase),
                  bool_label(config.net_duty_cycle),
                  static_cast<unsigned>(config.net_channel_util),
                  static_cast<unsigned>(config.privacy_encrypt_mode));
    Serial.printf("[AppCfg][%s][aprs] enabled=%s igate=%s-%u tocall=%s path=%s pos_interval=%u self=%s self_call=%s node_map_len=%u\n",
                  safe_label(phase),
                  bool_label(config.aprs.enabled),
                  config.aprs.igate_callsign,
                  static_cast<unsigned>(config.aprs.igate_ssid),
                  config.aprs.tocall,
                  config.aprs.path,
                  static_cast<unsigned>(config.aprs.position_interval_s),
                  bool_label(config.aprs.self_enable),
                  config.aprs.self_callsign,
                  static_cast<unsigned>(config.aprs.node_map_len));
    Serial.printf("[AppCfg][%s][reticulum_if] lora=%s wifi=%s auto_wifi=%s anonymous=%s host=%s port=%u policy=%u call=sideband_lxst location_requests=%s\n",
                  safe_label(phase),
                  bool_label(config.rnode_config.reticulum_lora_enabled),
                  bool_label(config.rnode_config.reticulum_wifi_gateway_enabled),
                  bool_label(config.rnode_config.reticulum_wifi_auto_connect),
                  bool_label(config.rnode_config.reticulum_anonymous_peer),
                  config.rnode_config.reticulum_wifi_gateway_host[0] != '\0'
                      ? config.rnode_config.reticulum_wifi_gateway_host
                      : "<unset>",
                  static_cast<unsigned>(config.rnode_config.reticulum_wifi_gateway_port),
                  static_cast<unsigned>(static_cast<uint8_t>(
                      config.rnode_config.reticulum_interface_policy)),
                  bool_label(config.rnode_config.reticulum_allow_location_requests));
}

} // namespace

bool loadAppConfigFromPreferences(AppConfig& config,
                                  Preferences& prefs,
                                  bool emit_logs)
{
    const auto group_result = ::platform::ui::reticulum_group_metadata::load(
        config.reticulumConfig().reticulum_groups);
    if (group_result != ::platform::ui::settings_store::BlobReadResult::Ok &&
        group_result != ::platform::ui::settings_store::BlobReadResult::Missing) return false;
    auto& chat_policy = config.chat_policy;
    auto& meshtastic_config = config.meshtastic_config;
    auto& meshcore_config = config.meshcore_config;
    auto& rnode_config = config.rnode_config;
    auto& mesh_protocol = config.mesh_protocol;
    auto& node_name = config.node_name;
    auto& short_name = config.short_name;
    auto& primary_enabled = config.primary_enabled;
    auto& secondary_enabled = config.secondary_enabled;
    auto& primary_uplink_enabled = config.primary_uplink_enabled;
    auto& primary_downlink_enabled = config.primary_downlink_enabled;
    auto& secondary_uplink_enabled = config.secondary_uplink_enabled;
    auto& secondary_downlink_enabled = config.secondary_downlink_enabled;
    auto& primary_channel_has_module_settings = config.primary_channel_has_module_settings;
    auto& primary_channel_position_precision = config.primary_channel_position_precision;
    auto& primary_channel_is_muted = config.primary_channel_is_muted;
    auto& secondary_channel_has_module_settings = config.secondary_channel_has_module_settings;
    auto& secondary_channel_position_precision = config.secondary_channel_position_precision;
    auto& secondary_channel_is_muted = config.secondary_channel_is_muted;
    auto& secondary_key = config.secondary_key;
    auto& gps_enabled = config.gps_enabled;
    auto& gps_init_baud = config.gps_init_baud;
    auto& gps_init_probe_ms = config.gps_init_probe_ms;
    auto& gps_init_profile = config.gps_init_profile;
    auto& gps_init_rxm_policy = config.gps_init_rxm_policy;
    auto& gps_init_gnss_policy = config.gps_init_gnss_policy;
    auto& gps_init_nmea_policy = config.gps_init_nmea_policy;
    auto& gps_interval_ms = config.gps_interval_ms;
    auto& gps_mode = config.gps_mode;
    auto& gps_sat_mask = config.gps_sat_mask;
    auto& gps_strategy = config.gps_strategy;
    auto& gps_alt_ref = config.gps_alt_ref;
    auto& gps_coord_format = config.gps_coord_format;
    auto& motion_config = config.motion_config;
    auto& external_nmea_output_hz = config.external_nmea_output_hz;
    auto& external_nmea_sentence_mask = config.external_nmea_sentence_mask;
    auto& map_coord_system = config.map_coord_system;
    auto& map_source = config.map_source;
    auto& map_contour_enabled = config.map_contour_enabled;
    auto& map_track_enabled = config.map_track_enabled;
    auto& map_track_interval = config.map_track_interval;
    auto& map_track_format = config.map_track_format;
    auto& ble_enabled = config.ble_enabled;
    auto& chat_channel = config.chat_channel;
    auto& net_duty_cycle = config.net_duty_cycle;
    auto& net_channel_util = config.net_channel_util;
    auto& privacy_encrypt_mode = config.privacy_encrypt_mode;
    auto& route_enabled = config.route_enabled;
    auto& route_path = config.route_path;
    auto& aprs = config.aprs;

    if (emit_logs)
    {
        Serial.println("[AppCfg][LOAD] begin");
    }

    if (begin_namespace(prefs, "chat", true, "LOAD", emit_logs))
    {
        auto get_bool = [&](const char* key, bool default_value) -> bool
        {
            return get_bool_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_uchar = [&](const char* key, uint8_t default_value) -> uint8_t
        {
            return get_uchar_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_char = [&](const char* key, int8_t default_value) -> int8_t
        {
            return get_char_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_ushort = [&](const char* key, uint16_t default_value) -> uint16_t
        {
            return get_ushort_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_uint = [&](const char* key, uint32_t default_value) -> uint32_t
        {
            return get_uint_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_int = [&](const char* key, int default_value) -> int
        {
            return get_int_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_float = [&](const char* key, float default_value) -> float
        {
            return get_float_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_string = [&](const char* key, const char* default_value) -> String
        {
            return get_string_logged(prefs, "chat", key, default_value, emit_logs);
        };
        auto get_bytes = [&](const char* key, void* buffer, size_t len) -> size_t
        {
            return get_bytes_logged(prefs, "chat", key, buffer, len, emit_logs);
        };

        // Load policy
        chat_policy.enable_relay = get_bool("relay", true);
        chat_policy.hop_limit_default = get_uchar("hop_limit", 2);
        chat_policy.ack_for_broadcast = get_bool("ack_bcast", false);
        chat_policy.ack_for_squad = get_bool("ack_squad", true);
        chat_policy.max_tx_retries = get_uchar("max_retries", 1);
        chat_policy.max_channels = get_uchar(kChatKeyMaxChannels, 3);

        // Load meshtastic config (legacy-compatible keys)
        meshtastic_config.region = get_uchar("region", 0);
        if (meshtastic_config.region == 0)
        {
            meshtastic_config.region = AppConfig::kDefaultRegionCode;
        }
        meshtastic_config.modem_preset = get_uchar("modem_preset", 0);
        meshtastic_config.tx_power = get_char("tx_power", 14);
        meshtastic_config.hop_limit = get_uchar("mesh_hop_limit", 2);
        meshtastic_config.enable_relay = get_bool("mesh_relay", true);
        meshtastic_config.use_preset = get_bool("use_preset", true);
        meshtastic_config.bandwidth_khz = get_float("mesh_bw_khz", meshtastic_config.bandwidth_khz);
        meshtastic_config.spread_factor = get_uchar("mesh_sf", meshtastic_config.spread_factor);
        meshtastic_config.coding_rate = get_uchar("mesh_cr", meshtastic_config.coding_rate);
        meshtastic_config.tx_enabled = get_bool("mesh_tx_en", true);
        meshtastic_config.override_duty_cycle = get_bool(kChatKeyMeshOverrideDuty, false);
        meshtastic_config.channel_num = get_ushort("mesh_ch_num", 0);
        meshtastic_config.frequency_offset_mhz = get_float("mesh_freq_off", 0.0f);
        meshtastic_config.override_frequency_mhz = get_float(kChatKeyMeshFreqOverride, 0.0f);
        meshtastic_config.ignore_mqtt = get_bool(kChatKeyMeshIgnoreMqtt, false);
        meshtastic_config.config_ok_to_mqtt = get_bool("mesh_ok_to_mqtt", false);
        String primary_name = get_string(kChatKeyPrimaryChannelName,
                                         meshtastic_config.primary_channel_name);
        strncpy(meshtastic_config.primary_channel_name,
                primary_name.c_str(),
                sizeof(meshtastic_config.primary_channel_name) - 1);
        meshtastic_config.primary_channel_name[sizeof(meshtastic_config.primary_channel_name) - 1] = '\0';
        String secondary_name = get_string(kChatKeySecondaryChannelName,
                                           meshtastic_config.secondary_channel_name);
        strncpy(meshtastic_config.secondary_channel_name,
                secondary_name.c_str(),
                sizeof(meshtastic_config.secondary_channel_name) - 1);
        meshtastic_config.secondary_channel_name[sizeof(meshtastic_config.secondary_channel_name) - 1] = '\0';
        meshtastic_config.primary_channel_id = get_uint(kChatKeyPrimaryChannelId, 0);
        meshtastic_config.secondary_channel_id = get_uint(kChatKeySecondaryChannelId, 0);
        config.meshtastic_mqtt_enabled =
            get_bool(kChatKeyMtMqttEnabled, config.meshtastic_mqtt_enabled);
        config.meshtastic_mqtt_uplink_enabled =
            get_bool(kChatKeyMtMqttUplink, config.meshtastic_mqtt_uplink_enabled);
        config.meshtastic_mqtt_downlink_enabled =
            get_bool(kChatKeyMtMqttDownlink, config.meshtastic_mqtt_downlink_enabled);
        String mt_mqtt_host = get_string(kChatKeyMtMqttHost, config.meshtastic_mqtt_host);
        strncpy(config.meshtastic_mqtt_host, mt_mqtt_host.c_str(),
                sizeof(config.meshtastic_mqtt_host) - 1);
        config.meshtastic_mqtt_host[sizeof(config.meshtastic_mqtt_host) - 1] = '\0';
        config.meshtastic_mqtt_port =
            get_ushort(kChatKeyMtMqttPort, config.meshtastic_mqtt_port);
        String mt_mqtt_root = get_string(kChatKeyMtMqttRoot, config.meshtastic_mqtt_root);
        strncpy(config.meshtastic_mqtt_root, mt_mqtt_root.c_str(),
                sizeof(config.meshtastic_mqtt_root) - 1);
        config.meshtastic_mqtt_root[sizeof(config.meshtastic_mqtt_root) - 1] = '\0';
        String mt_mqtt_user =
            get_string(kChatKeyMtMqttUser, config.meshtastic_mqtt_username);
        strncpy(config.meshtastic_mqtt_username, mt_mqtt_user.c_str(),
                sizeof(config.meshtastic_mqtt_username) - 1);
        config.meshtastic_mqtt_username[sizeof(config.meshtastic_mqtt_username) - 1] = '\0';
        String mt_mqtt_pass =
            get_string(kChatKeyMtMqttPass, config.meshtastic_mqtt_password);
        strncpy(config.meshtastic_mqtt_password, mt_mqtt_pass.c_str(),
                sizeof(config.meshtastic_mqtt_password) - 1);
        config.meshtastic_mqtt_password[sizeof(config.meshtastic_mqtt_password) - 1] = '\0';

        // Load meshcore profile (protocol-specific keys)
        meshcore_config.meshcore_freq_mhz = get_float("mc_freq", meshcore_config.meshcore_freq_mhz);
        meshcore_config.meshcore_bw_khz = get_float("mc_bw", meshcore_config.meshcore_bw_khz);
        meshcore_config.meshcore_sf = get_uchar("mc_sf", meshcore_config.meshcore_sf);
        meshcore_config.meshcore_cr = get_uchar("mc_cr", meshcore_config.meshcore_cr);
        meshcore_config.meshcore_region_preset = get_uchar(kChatKeyMcRegionPreset,
                                                           meshcore_config.meshcore_region_preset);
        meshcore_config.tx_power = get_char("mc_tx", meshcore_config.tx_power);
        meshcore_config.meshcore_client_repeat = get_bool("mc_repeat", false);
        meshcore_config.meshcore_rx_delay_base = get_float("mc_rx_delay", meshcore_config.meshcore_rx_delay_base);
        meshcore_config.meshcore_airtime_factor = get_float("mc_airtime", meshcore_config.meshcore_airtime_factor);
        meshcore_config.meshcore_flood_max = get_uchar("mc_flood_max", meshcore_config.meshcore_flood_max);
        meshcore_config.meshcore_multi_acks = get_bool("mc_multi_acks", false);
        meshcore_config.meshcore_send_profile = static_cast<chat::MeshCorePayloadSendProfile>(
            get_uchar("mc_send_prof",
                      static_cast<uint8_t>(meshcore_config.meshcore_send_profile)));
        meshcore_config.meshcore_forward_profile = static_cast<chat::MeshCoreForwardProfile>(
            get_uchar("mc_fwd_prof",
                      static_cast<uint8_t>(meshcore_config.meshcore_forward_profile)));
        meshcore_config.meshcore_channel_slot =
            chat::normalizeMeshCoreChannelSlot(get_uchar("mc_ch_slot", 0));
        meshcore_config.tx_enabled = get_bool("mc_tx_en", meshcore_config.tx_enabled);
        String mc_name = get_string("mc_ch_name", meshcore_config.meshcore_channel_name);
        strncpy(meshcore_config.meshcore_channel_name, mc_name.c_str(),
                sizeof(meshcore_config.meshcore_channel_name) - 1);
        meshcore_config.meshcore_channel_name[sizeof(meshcore_config.meshcore_channel_name) - 1] = '\0';
        get_bytes("mc_ch_key", meshcore_config.secondary_key, sizeof(meshcore_config.secondary_key));
        meshcore_config.importMeshCoreLegacyChannelMirror();
        for (uint8_t slot = 0; slot < chat::kMeshCoreChannelMaxCount; ++slot)
        {
            char key[16] = {};
            chat::MeshCoreChannelConfig& channel = meshcore_config.meshCoreChannel(slot);
            format_meshcore_channel_key(key, sizeof(key), slot, "en");
            channel.enabled = get_bool(key, channel.enabled);
            format_meshcore_channel_key(key, sizeof(key), slot, "name");
            String channel_name = get_string(key, channel.name);
            strncpy(channel.name, channel_name.c_str(), sizeof(channel.name) - 1);
            channel.name[sizeof(channel.name) - 1] = '\0';
            format_meshcore_channel_key(key, sizeof(key), slot, "key");
            uint8_t channel_key[chat::kMeshCoreChannelKeyLen] = {};
            const size_t channel_key_read =
                get_bytes(key, channel_key, sizeof(channel_key));
            if (channel_key_read == chat::kMeshCoreChannelKeyLen)
            {
                memcpy(channel.key, channel_key, sizeof(channel.key));
            }
        }
        meshcore_config.meshCoreChannel(0).enabled = true;
        meshcore_config.syncMeshCoreLegacyChannelMirror();
        meshcore_config.meshcore_mqtt_enabled =
            get_bool(kChatKeyMcMqttEnabled, meshcore_config.meshcore_mqtt_enabled);
        meshcore_config.meshcore_mqtt_uplink_enabled =
            get_bool(kChatKeyMcMqttUplink, meshcore_config.meshcore_mqtt_uplink_enabled);
        meshcore_config.meshcore_mqtt_downlink_enabled =
            get_bool(kChatKeyMcMqttDownlink, meshcore_config.meshcore_mqtt_downlink_enabled);
        String mc_mqtt_host = get_string(kChatKeyMcMqttHost, meshcore_config.meshcore_mqtt_host);
        strncpy(meshcore_config.meshcore_mqtt_host, mc_mqtt_host.c_str(),
                sizeof(meshcore_config.meshcore_mqtt_host) - 1);
        meshcore_config.meshcore_mqtt_host[sizeof(meshcore_config.meshcore_mqtt_host) - 1] = '\0';
        meshcore_config.meshcore_mqtt_port =
            get_ushort(kChatKeyMcMqttPort, meshcore_config.meshcore_mqtt_port);
        String mc_mqtt_root = get_string(kChatKeyMcMqttRoot, meshcore_config.meshcore_mqtt_root);
        strncpy(meshcore_config.meshcore_mqtt_root, mc_mqtt_root.c_str(),
                sizeof(meshcore_config.meshcore_mqtt_root) - 1);
        meshcore_config.meshcore_mqtt_root[sizeof(meshcore_config.meshcore_mqtt_root) - 1] = '\0';
        String mc_mqtt_user = get_string(kChatKeyMcMqttUser, meshcore_config.meshcore_mqtt_username);
        strncpy(meshcore_config.meshcore_mqtt_username, mc_mqtt_user.c_str(),
                sizeof(meshcore_config.meshcore_mqtt_username) - 1);
        meshcore_config.meshcore_mqtt_username[sizeof(meshcore_config.meshcore_mqtt_username) - 1] = '\0';
        String mc_mqtt_pass = get_string(kChatKeyMcMqttPass, meshcore_config.meshcore_mqtt_password);
        strncpy(meshcore_config.meshcore_mqtt_password, mc_mqtt_pass.c_str(),
                sizeof(meshcore_config.meshcore_mqtt_password) - 1);
        meshcore_config.meshcore_mqtt_password[sizeof(meshcore_config.meshcore_mqtt_password) - 1] = '\0';

        rnode_config.override_frequency_mhz = get_float("rn_freq", rnode_config.override_frequency_mhz);
        rnode_config.bandwidth_khz = get_float("rn_bw", rnode_config.bandwidth_khz);
        rnode_config.spread_factor = get_uchar("rn_sf", rnode_config.spread_factor);
        rnode_config.coding_rate = get_uchar("rn_cr", rnode_config.coding_rate);
        rnode_config.tx_power = get_char("rn_tx", rnode_config.tx_power);
        rnode_config.tx_enabled = get_bool("rn_tx_en", rnode_config.tx_enabled);
        rnode_config.reticulum_lora_enabled =
            get_bool(kChatKeyRtLoraEnabled, rnode_config.reticulum_lora_enabled);
        rnode_config.reticulum_wifi_gateway_enabled =
            get_bool(kChatKeyRtWifiEnabled, rnode_config.reticulum_wifi_gateway_enabled);
        rnode_config.reticulum_wifi_auto_connect =
            get_bool(kChatKeyRtWifiAuto, rnode_config.reticulum_wifi_auto_connect);
        rnode_config.reticulum_anonymous_peer =
            get_bool(kChatKeyRtAnonPeer, rnode_config.reticulum_anonymous_peer);
        String reticulum_wifi_host =
            get_string(kChatKeyRtWifiHost, rnode_config.reticulum_wifi_gateway_host);
        strncpy(rnode_config.reticulum_wifi_gateway_host,
                reticulum_wifi_host.c_str(),
                sizeof(rnode_config.reticulum_wifi_gateway_host) - 1);
        rnode_config.reticulum_wifi_gateway_host[sizeof(rnode_config.reticulum_wifi_gateway_host) - 1] = '\0';
        rnode_config.reticulum_wifi_gateway_port =
            get_ushort(kChatKeyRtWifiPort, rnode_config.reticulum_wifi_gateway_port);
        const uint8_t reticulum_interface_policy =
            get_uchar(kChatKeyRtIfacePolicy,
                      static_cast<uint8_t>(rnode_config.reticulum_interface_policy));
        if (reticulum_interface_policy <= static_cast<uint8_t>(chat::ReticulumInterfacePolicy::WifiGatewayOnly))
        {
            rnode_config.reticulum_interface_policy =
                static_cast<chat::ReticulumInterfacePolicy>(reticulum_interface_policy);
        }
        rnode_config.reticulum_allow_location_requests =
            get_bool(kChatKeyRtLocationRequests,
                     rnode_config.reticulum_allow_location_requests);

        const uint8_t mesh_protocol_raw = get_uchar("mesh_protocol", 0xFF);
        if (chat::infra::isValidMeshProtocolValue(mesh_protocol_raw))
        {
            mesh_protocol = chat::infra::meshProtocolFromRaw(mesh_protocol_raw);
        }
        else
        {
            const int legacy_protocol = get_int("mesh_protocol",
                                                static_cast<int>(mesh_protocol));
            mesh_protocol = chat::infra::meshProtocolFromRaw(
                static_cast<uint8_t>(legacy_protocol),
                mesh_protocol);
        }

        // Load device name
        size_t len = get_bytes("node_name", node_name, sizeof(node_name) - 1);
        if (len > 0)
        {
            node_name[len] = '\0';
        }
        len = get_bytes("short_name", short_name, sizeof(short_name) - 1);
        if (len > 0)
        {
            short_name[len] = '\0';
        }

        // Load channel settings
        primary_enabled = get_bool("primary_enabled", true);
        secondary_enabled = get_bool(kChatKeySecondaryEnabled, false);
        primary_uplink_enabled = get_bool("primary_uplink", true);
        primary_downlink_enabled = get_bool(kChatKeyPrimaryDownlink, true);
        secondary_uplink_enabled = get_bool(kChatKeySecondaryUplink, false);
        secondary_downlink_enabled = get_bool(kChatKeySecondaryDownlink, false);
        primary_channel_has_module_settings = get_bool(kChatKeyPrimaryHasModuleSettings, false);
        primary_channel_position_precision = get_uint(kChatKeyPrimaryPositionPrecision, 0);
        primary_channel_is_muted = get_bool(kChatKeyPrimaryChannelMuted, false);
        secondary_channel_has_module_settings = get_bool(kChatKeySecondaryHasModuleSettings, false);
        secondary_channel_position_precision = get_uint(kChatKeySecondaryPositionPrecision, 0);
        secondary_channel_is_muted = get_bool(kChatKeySecondaryChannelMuted, false);
        const size_t primary_key_read =
            get_bytes("primary_key", meshtastic_config.primary_key, sizeof(meshtastic_config.primary_key));
        meshtastic_config.primary_key_len =
            normalize_stored_meshtastic_key(meshtastic_config.primary_key,
                                            sizeof(meshtastic_config.primary_key),
                                            get_uchar(kChatKeyPrimaryKeyLen, 0),
                                            primary_key_read);
        const size_t secondary_key_read = get_bytes("secondary_key", secondary_key, sizeof(secondary_key));
        meshtastic_config.secondary_key_len =
            normalize_stored_meshtastic_key(secondary_key,
                                            sizeof(secondary_key),
                                            get_uchar(kChatKeySecondaryKeyLen, 0),
                                            secondary_key_read);
        memcpy(meshtastic_config.secondary_key, secondary_key, sizeof(meshtastic_config.secondary_key));

        prefs.end();
    }

    auto clamp_tx_power = [](int8_t value) -> int8_t
    {
        if (value < AppConfig::kTxPowerMinDbm) return AppConfig::kTxPowerMinDbm;
        if (value > AppConfig::kTxPowerMaxDbm) return AppConfig::kTxPowerMaxDbm;
        return value;
    };
    meshtastic_config.tx_power = clamp_tx_power(meshtastic_config.tx_power);
    meshcore_config.tx_power = clamp_tx_power(meshcore_config.tx_power);
    rnode_config.tx_power = clamp_tx_power(rnode_config.tx_power);
    if (config.meshtastic_mqtt_port == 0)
    {
        config.meshtastic_mqtt_port = 1883;
    }
    if (strcmp(config.meshtastic_mqtt_root, kLegacyMeshtasticMqttRoot) == 0 &&
        strcmp(config.meshtastic_mqtt_root, AppConfig::kDefaultMeshtasticMqttRoot) != 0)
    {
        strncpy(config.meshtastic_mqtt_root, AppConfig::kDefaultMeshtasticMqttRoot,
                sizeof(config.meshtastic_mqtt_root) - 1);
        config.meshtastic_mqtt_root[sizeof(config.meshtastic_mqtt_root) - 1] = '\0';
        if (emit_logs)
        {
            std::printf("[AppCfg][MIGRATE] mt_mqtt_root old=%s new=%s\n",
                        kLegacyMeshtasticMqttRoot,
                        config.meshtastic_mqtt_root);
        }
    }
    if (config.meshtastic_mqtt_root[0] == '\0')
    {
        strncpy(config.meshtastic_mqtt_root, AppConfig::kDefaultMeshtasticMqttRoot,
                sizeof(config.meshtastic_mqtt_root) - 1);
        config.meshtastic_mqtt_root[sizeof(config.meshtastic_mqtt_root) - 1] = '\0';
    }
    if (meshcore_config.meshcore_mqtt_port == 0)
    {
        meshcore_config.meshcore_mqtt_port = 1883;
    }
    if (meshcore_config.meshcore_mqtt_host[0] == '\0')
    {
        strncpy(meshcore_config.meshcore_mqtt_host, AppConfig::kDefaultMeshCoreMqttHost,
                sizeof(meshcore_config.meshcore_mqtt_host) - 1);
        meshcore_config.meshcore_mqtt_host[sizeof(meshcore_config.meshcore_mqtt_host) - 1] = '\0';
    }
    if (meshcore_config.meshcore_mqtt_root[0] == '\0')
    {
        strncpy(meshcore_config.meshcore_mqtt_root, AppConfig::kDefaultMeshCoreMqttRoot,
                sizeof(meshcore_config.meshcore_mqtt_root) - 1);
        meshcore_config.meshcore_mqtt_root[sizeof(meshcore_config.meshcore_mqtt_root) - 1] = '\0';
    }
    if (rnode_config.reticulum_wifi_gateway_port == 0)
    {
        rnode_config.reticulum_wifi_gateway_port = 4242;
    }

    if (begin_namespace(prefs, "gps", true, "LOAD", emit_logs))
    {
        auto get_bool = [&](const char* key, bool default_value) -> bool
        {
            return get_bool_logged(prefs, "gps", key, default_value, emit_logs);
        };
        auto get_uchar = [&](const char* key, uint8_t default_value) -> uint8_t
        {
            return get_uchar_logged(prefs, "gps", key, default_value, emit_logs);
        };
        auto get_uint = [&](const char* key, uint32_t default_value) -> uint32_t
        {
            return get_uint_logged(prefs, "gps", key, default_value, emit_logs);
        };

        gps_enabled = get_bool("gps_enabled", gps_enabled);
        gps_init_baud = get_uint(kGpsKeyInitBaud, gps_init_baud);
        gps_init_probe_ms = get_uint(kGpsKeyInitProbeMs, gps_init_probe_ms);
        gps_init_profile = get_uchar(kGpsKeyInitProfile, gps_init_profile);
        gps_init_rxm_policy = get_uchar(kGpsKeyInitRxmPolicy, gps_init_rxm_policy);
        gps_init_gnss_policy = get_uchar(kGpsKeyInitGnssPolicy, gps_init_gnss_policy);
        gps_init_nmea_policy = get_uchar(kGpsKeyInitNmeaPolicy, gps_init_nmea_policy);
        gps_interval_ms = get_uint("gps_interval", gps_interval_ms);
        gps_mode = get_uchar("gps_mode", gps_mode);
        gps_sat_mask = get_uchar("gps_sat_mask", gps_sat_mask);
        gps_strategy = get_uchar("gps_strategy", gps_strategy);
        gps_alt_ref = get_uchar("gps_alt_ref", gps_alt_ref);
        gps_coord_format = get_uchar("gps_coord_fmt", gps_coord_format);
        motion_config.idle_timeout_ms = get_uint("motion_idle_ms", motion_config.idle_timeout_ms);
        motion_config.sensor_id = get_uchar(kGpsKeyMotionSensorId, motion_config.sensor_id);
        external_nmea_output_hz = get_uchar("ext_nmea", external_nmea_output_hz);
        external_nmea_sentence_mask = get_uchar(kGpsKeyExternalNmeaSentence, external_nmea_sentence_mask);
        prefs.end();
    }

    if (begin_namespace(prefs, "settings", true, "LOAD", emit_logs))
    {
        auto get_bool = [&](const char* key, bool default_value) -> bool
        {
            return get_bool_logged(prefs, "settings", key, default_value, emit_logs);
        };
        auto get_uchar = [&](const char* key, uint8_t default_value) -> uint8_t
        {
            return get_uchar_logged(prefs, "settings", key, default_value, emit_logs);
        };
        auto get_string = [&](const char* key, const char* default_value) -> String
        {
            return get_string_logged(prefs, "settings", key, default_value, emit_logs);
        };

        map_coord_system = get_uchar("map_coord", map_coord_system);
        map_source = get_uchar("map_source", map_source);
        if (map_source > 2)
        {
            map_source = 0;
        }
        map_contour_enabled = get_bool("map_contour", map_contour_enabled);
        map_track_enabled = get_bool("map_track", map_track_enabled);
        map_track_interval = get_uchar(kSettingsKeyMapTrackInterval, map_track_interval);
        map_track_format = get_uchar(kSettingsKeyMapTrackFormat, map_track_format);
        (void)get_bool("ble_enabled", false);
        ble_enabled = false;
        chat_channel = get_uchar("chat_channel", chat_channel);
        net_duty_cycle = get_bool("net_duty_cycle", net_duty_cycle);
        net_channel_util = get_uchar("net_util", net_channel_util);
        privacy_encrypt_mode = get_uchar("privacy_encrypt", privacy_encrypt_mode);
        route_enabled = get_bool("route_enabled", route_enabled);
        String path = get_string("route_path", route_path);
        strncpy(route_path, path.c_str(), sizeof(route_path) - 1);
        route_path[sizeof(route_path) - 1] = '\0';
        prefs.end();
    }

    if (begin_namespace(prefs, "aprs", true, "LOAD", emit_logs))
    {
        auto get_bool = [&](const char* key, bool default_value) -> bool
        {
            return get_bool_logged(prefs, "aprs", key, default_value, emit_logs);
        };
        auto get_uchar = [&](const char* key, uint8_t default_value) -> uint8_t
        {
            return get_uchar_logged(prefs, "aprs", key, default_value, emit_logs);
        };
        auto get_ushort = [&](const char* key, uint16_t default_value) -> uint16_t
        {
            return get_ushort_logged(prefs, "aprs", key, default_value, emit_logs);
        };
        auto get_char = [&](const char* key, int8_t default_value) -> int8_t
        {
            return get_char_logged(prefs, "aprs", key, default_value, emit_logs);
        };
        auto get_string = [&](const char* key, const char* default_value) -> String
        {
            return get_string_logged(prefs, "aprs", key, default_value, emit_logs);
        };
        auto get_bytes = [&](const char* key, void* buffer, size_t len) -> size_t
        {
            return get_bytes_logged(prefs, "aprs", key, buffer, len, emit_logs);
        };

        aprs.enabled = get_bool("enabled", aprs.enabled);
        String call = get_string("igate_call", aprs.igate_callsign);
        strncpy(aprs.igate_callsign, call.c_str(), sizeof(aprs.igate_callsign) - 1);
        aprs.igate_callsign[sizeof(aprs.igate_callsign) - 1] = '\0';
        aprs.igate_ssid = get_uchar("igate_ssid", aprs.igate_ssid);
        String tocall = get_string("to_call", aprs.tocall);
        strncpy(aprs.tocall, tocall.c_str(), sizeof(aprs.tocall) - 1);
        aprs.tocall[sizeof(aprs.tocall) - 1] = '\0';
        String aprs_path = get_string("path", aprs.path);
        strncpy(aprs.path, aprs_path.c_str(), sizeof(aprs.path) - 1);
        aprs.path[sizeof(aprs.path) - 1] = '\0';
        aprs.tx_min_interval_s = get_ushort("tx_min", aprs.tx_min_interval_s);
        aprs.dedupe_window_s = get_ushort("dedupe", aprs.dedupe_window_s);
        aprs.symbol_table = static_cast<char>(get_char("sym_tab", aprs.symbol_table));
        aprs.symbol_code = static_cast<char>(get_char("sym_code", aprs.symbol_code));
        aprs.position_interval_s = get_ushort("pos_interval", aprs.position_interval_s);
        size_t map_len = get_bytes("node_map", aprs.node_map, sizeof(aprs.node_map));
        if (map_len > sizeof(aprs.node_map))
        {
            map_len = sizeof(aprs.node_map);
        }
        aprs.node_map_len = static_cast<uint8_t>(map_len);
        aprs.self_enable = get_bool("self_enable", aprs.self_enable);
        String self_call = get_string("self_call", aprs.self_callsign);
        strncpy(aprs.self_callsign, self_call.c_str(), sizeof(aprs.self_callsign) - 1);
        aprs.self_callsign[sizeof(aprs.self_callsign) - 1] = '\0';
        prefs.end();
    }

    if (emit_logs)
    {
        log_config_summary("LOAD", config);
        Serial.println("[AppCfg][LOAD] done");
    }
    return true;
}

bool saveAppConfigToPreferences(const AppConfig& config,
                                Preferences& prefs,
                                AppConfigChangeSet changes,
                                bool emit_logs)
{
    const auto& chat_policy = config.chat_policy;
    const auto& meshtastic_config = config.meshtastic_config;
    const auto& meshcore_config = config.meshcore_config;
    const auto& rnode_config = config.rnode_config;
    const auto& mesh_protocol = config.mesh_protocol;
    const auto& node_name = config.node_name;
    const auto& short_name = config.short_name;
    const auto& primary_enabled = config.primary_enabled;
    const auto& secondary_enabled = config.secondary_enabled;
    const auto& primary_uplink_enabled = config.primary_uplink_enabled;
    const auto& primary_downlink_enabled = config.primary_downlink_enabled;
    const auto& secondary_uplink_enabled = config.secondary_uplink_enabled;
    const auto& secondary_downlink_enabled = config.secondary_downlink_enabled;
    const auto& primary_channel_has_module_settings = config.primary_channel_has_module_settings;
    const auto& primary_channel_position_precision = config.primary_channel_position_precision;
    const auto& primary_channel_is_muted = config.primary_channel_is_muted;
    const auto& secondary_channel_has_module_settings = config.secondary_channel_has_module_settings;
    const auto& secondary_channel_position_precision = config.secondary_channel_position_precision;
    const auto& secondary_channel_is_muted = config.secondary_channel_is_muted;
    const auto& gps_enabled = config.gps_enabled;
    const auto& gps_init_baud = config.gps_init_baud;
    const auto& gps_init_probe_ms = config.gps_init_probe_ms;
    const auto& gps_init_profile = config.gps_init_profile;
    const auto& gps_init_rxm_policy = config.gps_init_rxm_policy;
    const auto& gps_init_gnss_policy = config.gps_init_gnss_policy;
    const auto& gps_init_nmea_policy = config.gps_init_nmea_policy;
    const auto& gps_interval_ms = config.gps_interval_ms;
    const auto& gps_mode = config.gps_mode;
    const auto& gps_sat_mask = config.gps_sat_mask;
    const auto& gps_strategy = config.gps_strategy;
    const auto& gps_alt_ref = config.gps_alt_ref;
    const auto& gps_coord_format = config.gps_coord_format;
    const auto& motion_config = config.motion_config;
    const auto& external_nmea_output_hz = config.external_nmea_output_hz;
    const auto& external_nmea_sentence_mask = config.external_nmea_sentence_mask;
    const auto& map_coord_system = config.map_coord_system;
    const auto& map_source = config.map_source;
    const auto& map_contour_enabled = config.map_contour_enabled;
    const auto& map_track_enabled = config.map_track_enabled;
    const auto& map_track_interval = config.map_track_interval;
    const auto& map_track_format = config.map_track_format;
    const auto& chat_channel = config.chat_channel;
    const auto& net_duty_cycle = config.net_duty_cycle;
    const auto& net_channel_util = config.net_channel_util;
    const auto& privacy_encrypt_mode = config.privacy_encrypt_mode;
    const auto& route_enabled = config.route_enabled;
    const auto& route_path = config.route_path;
    const auto& aprs = config.aprs;
    const bool save_chat = changes_require_chat_store(changes);
    const bool save_gps = changes_require_gps_store(changes);
    const bool save_settings = changes_require_settings_store(changes);
    const bool save_aprs = changes_require_aprs_store(changes);

    if (emit_logs)
    {
        Serial.printf("[AppCfg][SAVE] begin changes=0x%08lx chat=%u gps=%u settings=%u aprs=%u\n",
                      static_cast<unsigned long>(changes.bits()),
                      save_chat ? 1U : 0U,
                      save_gps ? 1U : 0U,
                      save_settings ? 1U : 0U,
                      save_aprs ? 1U : 0U);
        if (changes.bits() == AppConfigChangeSet::allPersisted().bits())
        {
            log_config_summary("SAVE", config);
        }
    }

    if (!save_chat && !save_gps && !save_settings && !save_aprs)
    {
        if (emit_logs)
        {
            Serial.println("[AppCfg][SAVE] skipped no persistent domains");
        }
        return true;
    }

    bool ok = !save_chat || ::platform::ui::reticulum_group_metadata::save(
                                config.reticulumConfig().reticulum_groups);

    if (save_chat && !begin_namespace(prefs, "chat", false, "SAVE", emit_logs))
    {
        return false;
    }
    if (save_chat)
    {
        auto put_bool = [&](const char* key, bool value)
        {
            ok = put_bool_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_uchar = [&](const char* key, uint8_t value)
        {
            ok = put_uchar_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_char = [&](const char* key, int8_t value)
        {
            ok = put_char_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_ushort = [&](const char* key, uint16_t value)
        {
            ok = put_ushort_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_uint = [&](const char* key, uint32_t value)
        {
            ok = put_uint_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_float = [&](const char* key, float value)
        {
            ok = put_float_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_string = [&](const char* key, const char* value)
        {
            ok = put_string_logged(prefs, "chat", key, value, emit_logs) && ok;
        };
        auto put_bytes = [&](const char* key, const void* value, size_t len)
        {
            ok = put_bytes_logged(prefs, "chat", key, value, len, emit_logs) && ok;
        };

        // Save policy
        put_bool("relay", chat_policy.enable_relay);
        put_uchar("hop_limit", chat_policy.hop_limit_default);
        put_bool("ack_bcast", chat_policy.ack_for_broadcast);
        put_bool("ack_squad", chat_policy.ack_for_squad);
        put_uchar("max_retries", chat_policy.max_tx_retries);
        put_uchar(kChatKeyMaxChannels, chat_policy.max_channels);

        // Save meshtastic profile (legacy-compatible keys)
        put_uchar("region", meshtastic_config.region);
        put_uchar("modem_preset", meshtastic_config.modem_preset);
        put_char("tx_power", meshtastic_config.tx_power);
        put_uchar("mesh_hop_limit", meshtastic_config.hop_limit);
        put_bool("mesh_relay", meshtastic_config.enable_relay);
        put_bool("use_preset", meshtastic_config.use_preset);
        put_float("mesh_bw_khz", meshtastic_config.bandwidth_khz);
        put_uchar("mesh_sf", meshtastic_config.spread_factor);
        put_uchar("mesh_cr", meshtastic_config.coding_rate);
        put_bool("mesh_tx_en", meshtastic_config.tx_enabled);
        put_bool(kChatKeyMeshOverrideDuty, meshtastic_config.override_duty_cycle);
        put_ushort("mesh_ch_num", meshtastic_config.channel_num);
        put_float("mesh_freq_off", meshtastic_config.frequency_offset_mhz);
        put_float(kChatKeyMeshFreqOverride, meshtastic_config.override_frequency_mhz);
        put_bool(kChatKeyMeshIgnoreMqtt, meshtastic_config.ignore_mqtt);
        put_bool("mesh_ok_to_mqtt", meshtastic_config.config_ok_to_mqtt);
        put_string(kChatKeyPrimaryChannelName, meshtastic_config.primary_channel_name);
        put_string(kChatKeySecondaryChannelName, meshtastic_config.secondary_channel_name);
        put_uint(kChatKeyPrimaryChannelId, meshtastic_config.primary_channel_id);
        put_uint(kChatKeySecondaryChannelId, meshtastic_config.secondary_channel_id);
        put_bool(kChatKeyMtMqttEnabled, config.meshtastic_mqtt_enabled);
        put_bool(kChatKeyMtMqttUplink, config.meshtastic_mqtt_uplink_enabled);
        put_bool(kChatKeyMtMqttDownlink, config.meshtastic_mqtt_downlink_enabled);
        put_string(kChatKeyMtMqttHost, config.meshtastic_mqtt_host);
        put_ushort(kChatKeyMtMqttPort,
                   config.meshtastic_mqtt_port != 0
                       ? config.meshtastic_mqtt_port
                       : 1883);
        put_string(kChatKeyMtMqttRoot, config.meshtastic_mqtt_root);
        put_string(kChatKeyMtMqttUser, config.meshtastic_mqtt_username);
        put_string(kChatKeyMtMqttPass, config.meshtastic_mqtt_password);

        // Save meshcore profile
        put_float("mc_freq", meshcore_config.meshcore_freq_mhz);
        put_float("mc_bw", meshcore_config.meshcore_bw_khz);
        put_uchar("mc_sf", meshcore_config.meshcore_sf);
        put_uchar("mc_cr", meshcore_config.meshcore_cr);
        put_uchar(kChatKeyMcRegionPreset, meshcore_config.meshcore_region_preset);
        put_char("mc_tx", meshcore_config.tx_power);
        put_bool("mc_repeat", meshcore_config.meshcore_client_repeat);
        put_float("mc_rx_delay", meshcore_config.meshcore_rx_delay_base);
        put_float("mc_airtime", meshcore_config.meshcore_airtime_factor);
        put_uchar("mc_flood_max", meshcore_config.meshcore_flood_max);
        put_bool("mc_multi_acks", meshcore_config.meshcore_multi_acks);
        put_uchar("mc_send_prof", static_cast<uint8_t>(meshcore_config.meshcore_send_profile));
        put_uchar("mc_fwd_prof", static_cast<uint8_t>(meshcore_config.meshcore_forward_profile));
        const uint8_t mc_slot =
            chat::normalizeMeshCoreChannelSlot(meshcore_config.meshcore_channel_slot);
        const chat::MeshCoreChannelConfig& active_mc_channel =
            meshcore_config.meshCoreChannel(mc_slot);
        put_uchar("mc_ch_slot", mc_slot);
        put_bool("mc_tx_en", meshcore_config.tx_enabled);
        put_string("mc_ch_name", active_mc_channel.name);
        put_bytes("mc_ch_key", active_mc_channel.key, sizeof(active_mc_channel.key));
        for (uint8_t slot = 0; slot < chat::kMeshCoreChannelMaxCount; ++slot)
        {
            char key[16] = {};
            const chat::MeshCoreChannelConfig& channel = meshcore_config.meshCoreChannel(slot);
            format_meshcore_channel_key(key, sizeof(key), slot, "en");
            put_bool(key, slot == 0 ? true : channel.enabled);
            format_meshcore_channel_key(key, sizeof(key), slot, "name");
            put_string(key, channel.name);
            format_meshcore_channel_key(key, sizeof(key), slot, "key");
            put_bytes(key, channel.key, sizeof(channel.key));
        }
        put_bool(kChatKeyMcMqttEnabled, meshcore_config.meshcore_mqtt_enabled);
        put_bool(kChatKeyMcMqttUplink, meshcore_config.meshcore_mqtt_uplink_enabled);
        put_bool(kChatKeyMcMqttDownlink, meshcore_config.meshcore_mqtt_downlink_enabled);
        put_string(kChatKeyMcMqttHost, meshcore_config.meshcore_mqtt_host);
        put_ushort(kChatKeyMcMqttPort,
                   meshcore_config.meshcore_mqtt_port != 0
                       ? meshcore_config.meshcore_mqtt_port
                       : 1883);
        put_string(kChatKeyMcMqttRoot, meshcore_config.meshcore_mqtt_root);
        put_string(kChatKeyMcMqttUser, meshcore_config.meshcore_mqtt_username);
        put_string(kChatKeyMcMqttPass, meshcore_config.meshcore_mqtt_password);

        put_float("rn_freq", rnode_config.override_frequency_mhz);
        put_float("rn_bw", rnode_config.bandwidth_khz);
        put_uchar("rn_sf", rnode_config.spread_factor);
        put_uchar("rn_cr", rnode_config.coding_rate);
        put_char("rn_tx", rnode_config.tx_power);
        put_bool("rn_tx_en", rnode_config.tx_enabled);
        put_bool(kChatKeyRtLoraEnabled, rnode_config.reticulum_lora_enabled);
        put_bool(kChatKeyRtWifiEnabled, rnode_config.reticulum_wifi_gateway_enabled);
        put_bool(kChatKeyRtWifiAuto, rnode_config.reticulum_wifi_auto_connect);
        put_bool(kChatKeyRtAnonPeer, rnode_config.reticulum_anonymous_peer);
        put_string(kChatKeyRtWifiHost, rnode_config.reticulum_wifi_gateway_host);
        put_ushort(kChatKeyRtWifiPort,
                   rnode_config.reticulum_wifi_gateway_port != 0
                       ? rnode_config.reticulum_wifi_gateway_port
                       : 4242);
        put_uchar(kChatKeyRtIfacePolicy,
                  static_cast<uint8_t>(rnode_config.reticulum_interface_policy));
        put_bool(kChatKeyRtLocationRequests,
                 rnode_config.reticulum_allow_location_requests);
        const char* legacy_reticulum_group_suffixes[] = {"en", "name", "dest"};
        for (size_t index = 0; index < chat::kReticulumGroupDestinationMaxCount; ++index)
        {
            for (const char* suffix : legacy_reticulum_group_suffixes)
            {
                char legacy_key[16] = {};
                const int written = snprintf(legacy_key,
                                             sizeof(legacy_key),
                                             "rtg%u_%s",
                                             static_cast<unsigned>(index),
                                             suffix);
                if (written > 0 && static_cast<size_t>(written) < sizeof(legacy_key))
                {
                    ok = remove_key_logged(prefs, "chat", legacy_key, emit_logs) && ok;
                }
            }
        }
        // Remove first so legacy key type mismatches cannot block updating this value.
        ok = remove_key_logged(prefs, "chat", "mesh_protocol", emit_logs) && ok;
        put_uchar("mesh_protocol",
                  static_cast<uint8_t>(chat::infra::normalizeMeshProtocol(mesh_protocol)));

        // Save device name
        put_bytes("node_name", node_name, strlen(node_name));
        put_bytes("short_name", short_name, strlen(short_name));

        // Save channel settings
        put_bool("primary_enabled", primary_enabled);
        put_bool(kChatKeySecondaryEnabled, secondary_enabled);
        put_bool("primary_uplink", primary_uplink_enabled);
        put_bool(kChatKeyPrimaryDownlink, primary_downlink_enabled);
        put_bool(kChatKeySecondaryUplink, secondary_uplink_enabled);
        put_bool(kChatKeySecondaryDownlink, secondary_downlink_enabled);
        put_bool(kChatKeyPrimaryHasModuleSettings, primary_channel_has_module_settings);
        put_uint(kChatKeyPrimaryPositionPrecision, primary_channel_position_precision);
        put_bool(kChatKeyPrimaryChannelMuted, primary_channel_is_muted);
        put_bool(kChatKeySecondaryHasModuleSettings, secondary_channel_has_module_settings);
        put_uint(kChatKeySecondaryPositionPrecision, secondary_channel_position_precision);
        put_bool(kChatKeySecondaryChannelMuted, secondary_channel_is_muted);
        const uint8_t primary_key_len =
            chat::normalizeMeshtasticChannelKeyLen(meshtastic_config.primary_key,
                                                   sizeof(meshtastic_config.primary_key),
                                                   meshtastic_config.primary_key_len);
        const uint8_t secondary_key_len =
            chat::normalizeMeshtasticChannelKeyLen(meshtastic_config.secondary_key,
                                                   sizeof(meshtastic_config.secondary_key),
                                                   meshtastic_config.secondary_key_len);
        if (primary_key_len > 0)
        {
            put_bytes("primary_key", meshtastic_config.primary_key, primary_key_len);
        }
        else
        {
            ok = remove_key_logged(prefs, "chat", "primary_key", emit_logs) && ok;
        }
        put_uchar(kChatKeyPrimaryKeyLen, primary_key_len);
        if (secondary_key_len > 0)
        {
            put_bytes("secondary_key", meshtastic_config.secondary_key, secondary_key_len);
        }
        else
        {
            ok = remove_key_logged(prefs, "chat", "secondary_key", emit_logs) && ok;
        }
        put_uchar(kChatKeySecondaryKeyLen, secondary_key_len);
        prefs.end();
    }

    if (save_gps && !begin_namespace(prefs, "gps", false, "SAVE", emit_logs))
    {
        return false;
    }
    if (save_gps)
    {
        auto put_bool = [&](const char* key, bool value)
        {
            ok = put_bool_logged(prefs, "gps", key, value, emit_logs) && ok;
        };
        auto put_uchar = [&](const char* key, uint8_t value)
        {
            ok = put_uchar_logged(prefs, "gps", key, value, emit_logs) && ok;
        };
        auto put_uint = [&](const char* key, uint32_t value)
        {
            ok = put_uint_logged(prefs, "gps", key, value, emit_logs) && ok;
        };

        put_bool("gps_enabled", gps_enabled);
        put_uint(kGpsKeyInitBaud, gps_init_baud);
        put_uint(kGpsKeyInitProbeMs, gps_init_probe_ms);
        put_uchar(kGpsKeyInitProfile, gps_init_profile);
        put_uchar(kGpsKeyInitRxmPolicy, gps_init_rxm_policy);
        put_uchar(kGpsKeyInitGnssPolicy, gps_init_gnss_policy);
        put_uchar(kGpsKeyInitNmeaPolicy, gps_init_nmea_policy);
        put_uint("gps_interval", gps_interval_ms);
        put_uchar("gps_mode", gps_mode);
        put_uchar("gps_sat_mask", gps_sat_mask);
        put_uchar("gps_strategy", gps_strategy);
        put_uchar("gps_alt_ref", gps_alt_ref);
        put_uchar("gps_coord_fmt", gps_coord_format);
        put_uint("motion_idle_ms", motion_config.idle_timeout_ms);
        put_uchar(kGpsKeyMotionSensorId, motion_config.sensor_id);
        put_uchar("ext_nmea", external_nmea_output_hz);
        put_uchar(kGpsKeyExternalNmeaSentence, external_nmea_sentence_mask);
        prefs.end();
    }

    if (save_settings && !begin_namespace(prefs, "settings", false, "SAVE", emit_logs))
    {
        return false;
    }
    if (save_settings)
    {
        auto put_bool = [&](const char* key, bool value)
        {
            ok = put_bool_logged(prefs, "settings", key, value, emit_logs) && ok;
        };
        auto put_uchar = [&](const char* key, uint8_t value)
        {
            ok = put_uchar_logged(prefs, "settings", key, value, emit_logs) && ok;
        };
        auto put_string = [&](const char* key, const char* value)
        {
            ok = put_string_logged(prefs, "settings", key, value, emit_logs) && ok;
        };

        put_uchar("map_coord", map_coord_system);
        put_uchar("map_source", map_source);
        put_bool("map_contour", map_contour_enabled);
        put_bool("map_track", map_track_enabled);
        put_uchar(kSettingsKeyMapTrackInterval, map_track_interval);
        put_uchar(kSettingsKeyMapTrackFormat, map_track_format);
        put_bool("ble_enabled", false);
        put_uchar("chat_channel", chat_channel);
        put_bool("net_duty_cycle", net_duty_cycle);
        put_uchar("net_util", net_channel_util);
        put_uchar("privacy_encrypt", privacy_encrypt_mode);
        ok = remove_key_logged(prefs, "settings", "privacy_pki", emit_logs) && ok;
        put_bool("route_enabled", route_enabled);
        put_string("route_path", route_path);
        prefs.end();
    }

    if (save_aprs && !begin_namespace(prefs, "aprs", false, "SAVE", emit_logs))
    {
        return false;
    }
    if (save_aprs)
    {
        auto put_bool = [&](const char* key, bool value)
        {
            ok = put_bool_logged(prefs, "aprs", key, value, emit_logs) && ok;
        };
        auto put_uchar = [&](const char* key, uint8_t value)
        {
            ok = put_uchar_logged(prefs, "aprs", key, value, emit_logs) && ok;
        };
        auto put_char = [&](const char* key, int8_t value)
        {
            ok = put_char_logged(prefs, "aprs", key, value, emit_logs) && ok;
        };
        auto put_ushort = [&](const char* key, uint16_t value)
        {
            ok = put_ushort_logged(prefs, "aprs", key, value, emit_logs) && ok;
        };
        auto put_string = [&](const char* key, const char* value)
        {
            ok = put_string_logged(prefs, "aprs", key, value, emit_logs) && ok;
        };
        auto put_bytes = [&](const char* key, const void* value, size_t len)
        {
            ok = put_bytes_logged(prefs, "aprs", key, value, len, emit_logs) && ok;
        };

        put_bool("enabled", aprs.enabled);
        put_string("igate_call", aprs.igate_callsign);
        put_uchar("igate_ssid", aprs.igate_ssid);
        put_string("to_call", aprs.tocall);
        put_string("path", aprs.path);
        put_ushort("tx_min", aprs.tx_min_interval_s);
        put_ushort("dedupe", aprs.dedupe_window_s);
        put_char("sym_tab", aprs.symbol_table);
        put_char("sym_code", aprs.symbol_code);
        put_ushort("pos_interval", aprs.position_interval_s);
        if (aprs.node_map_len > 0)
        {
            put_bytes("node_map", aprs.node_map, aprs.node_map_len);
        }
        else
        {
            ok = remove_key_logged(prefs, "aprs", "node_map", emit_logs) && ok;
        }
        put_bool("self_enable", aprs.self_enable);
        put_string("self_call", aprs.self_callsign);
        prefs.end();
    }

    if (emit_logs)
    {
        Serial.printf("[AppCfg][SAVE] done ok=%s\n", bool_label(ok));
    }
    return ok;
}

uint8_t loadMessageToneVolume()
{
    int value = ::platform::ui::settings_store::get_int("settings", "speaker_volume", 45);
    if (value < 0)
    {
        value = 0;
    }
    if (value > 100)
    {
        value = 100;
    }
    return static_cast<uint8_t>(value);
}

bool loadAppConfig(AppConfig& config)
{
    if (!::platform::ui::settings_reset::recoverBeforeLoad()) return false;
    const sd_tms::LoadResult sd_result = sd_tms::loadWorkingConfig(config);
    if (sd_result == sd_tms::LoadResult::Applied)
    {
        Preferences preferences;
        const bool mirrored = saveAppConfigToPreferences(
            config, preferences, AppConfigChangeSet::allPersisted(), true);
        Serial.printf("[AppCfg][TMS] startup source=sd nvs_mirror=%u\n",
                      mirrored ? 1U : 0U);
        sd_tms::bindWorkingConfig(config);
        return true;
    }
    if (sd_result == sd_tms::LoadResult::Invalid)
    {
        // A present but malformed current TMS document is an operator-repair
        // condition.  Never merge or replace it from NVS.
        Serial.printf("[AppCfg][TMS] startup repair_required=1\n");
        return false;
    }

    Preferences prefs;
    const bool nvs_loaded = loadAppConfigFromPreferences(config, prefs, true);
    if (!nvs_loaded)
    {
        return false;
    }

    bool migrated = false;
    if (sd_result == sd_tms::LoadResult::Legacy)
    {
        // Legacy TMS was never a complete document.  It is deliberately
        // applied only after the NVS migration baseline is loaded, then
        // immediately materialized as a complete strict TMS document.
        migrated = sd_tms::applyLegacyWorkingConfig(config);
        if (!migrated)
        {
            Serial.printf("[AppCfg][TMS] legacy migration apply failed\n");
            return false;
        }
    }

    bool legacy_network_imported = false;
    bool legacy_groups_imported = false;
    if (sd_result == sd_tms::LoadResult::Missing || migrated)
    {
        const auto network_import =
            ::platform::ui::reticulum_network_config::importLegacy(config.reticulumConfig());
        if (network_import ==
                ::platform::ui::reticulum_network_config::LegacyImportResult::Invalid ||
            network_import ==
                ::platform::ui::reticulum_network_config::LegacyImportResult::Unavailable)
        {
            Serial.printf("[AppCfg][TMS] legacy Reticulum network requires repair\n");
            sd_tms::requireWorkingConfigRepair();
            return false;
        }
        legacy_network_imported =
            network_import ==
            ::platform::ui::reticulum_network_config::LegacyImportResult::Imported;

        const auto import_result = ::platform::ui::reticulum_groups::importLegacy(
            config.reticulumConfig().reticulum_groups,
            chat::kReticulumGroupDestinationMaxCount);
        if (import_result == ::platform::ui::reticulum_groups::LegacyImportResult::Invalid ||
            import_result == ::platform::ui::reticulum_groups::LegacyImportResult::Unavailable)
        {
            Serial.printf("[AppCfg][TMS] legacy Reticulum groups require repair\n");
            sd_tms::requireWorkingConfigRepair();
            return false;
        }
        legacy_groups_imported =
            import_result == ::platform::ui::reticulum_groups::LegacyImportResult::Imported;
    }

    if (migrated)
    {
        Preferences mirror;
        (void)saveAppConfigToPreferences(
            config, mirror, AppConfigChangeSet::allPersisted(), true);
    }

    const bool should_materialize =
        sd_result == sd_tms::LoadResult::Missing || migrated;
    if (should_materialize)
    {
        const bool synced = sd_tms::syncWorkingConfig(config);
        Serial.printf("[AppCfg][TMS] startup source=nvs reason=%s sync=%u\n",
                      sd_tms::loadResultName(sd_result),
                      synced ? 1U : 0U);
        if (!synced)
        {
            sd_tms::requestWorkingConfigSync();
        }
        else
        {
            const bool groups_cleaned =
                !legacy_groups_imported ||
                ::platform::ui::reticulum_groups::discardLegacySource();
            const bool network_cleaned =
                !legacy_network_imported ||
                ::platform::ui::reticulum_network_config::discardLegacySource();
            if (!groups_cleaned || !network_cleaned)
            {
                Serial.printf("[AppCfg][TMS] legacy Reticulum cleanup failed\n");
            }
        }
    }
    else
    {
        Serial.printf("[AppCfg][TMS] startup source=nvs reason=%s\n",
                      sd_tms::loadResultName(sd_result));
        if (sd_result == sd_tms::LoadResult::Unavailable)
        {
            sd_tms::requestWorkingConfigSync();
        }
    }
    sd_tms::bindWorkingConfig(config);
    return true;
}

bool saveAppConfig(const AppConfig& config, AppConfigChangeSet changes)
{
    if (::platform::ui::settings_reset::pending()) return false;
    sd_tms::bindWorkingConfig(config);
    const bool sd_present =
        ::platform::esp::arduino_common::storage::sd_card_ready();
    if (sd_present)
    {
        if (!sd_tms::syncWorkingConfig(config))
        {
            Serial.printf("[AppCfg][TMS] save canonical=0 nvs_mirror=skipped\n");
            return false;
        }
        Preferences mirror;
        const bool mirrored = saveAppConfigToPreferences(config, mirror, changes, true);
        Serial.printf("[AppCfg][TMS] save canonical=1 nvs_mirror=%u\n",
                      mirrored ? 1U : 0U);
        // SD has already committed the authoritative state.  A mirror failure
        // must not cause a retry that overwrites a subsequent card edit.
        return true;
    }

    Preferences prefs;
    const bool nvs_saved = saveAppConfigToPreferences(config, prefs, changes, true);
    if (nvs_saved)
    {
        sd_tms::requestWorkingConfigSync();
    }
    Serial.printf("[AppCfg][TMS] save source=nvs_no_sd ok=%u\n",
                  nvs_saved ? 1U : 0U);
    return nvs_saved;
}

} // namespace app
