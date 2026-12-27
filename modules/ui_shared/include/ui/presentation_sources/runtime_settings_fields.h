#pragma once

#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/infra/meshcore/mc_region_presets.h"
#include "chat/ports/i_mesh_adapter.h"
#include "ui/presentation_sources/runtime_settings_source.h"
#include "ui/screens/settings/settings_channel_actions.h"
#include <cmath>
#include <cstdio>

namespace ui::presentation_sources
{
// Populate the existing edit buffer in place. Do not keep a second settings
// snapshot or a reference to the configuration across UI events.
class RuntimeSettingsFields
{
    using Fields = ::settings::ui::SettingsData;
    using Id = ::settings::ui::SettingId;

  public:
    static constexpr int kNetTxPowerMin = app::AppConfig::kTxPowerMinDbm;
    static constexpr int kNetTxPowerMax = app::AppConfig::kTxPowerMaxDbm;
    static const char* commandKey(Id id)
    {

        const auto protocol = app::configFacade().readConfig().mesh_protocol;
        const bool reticulum = chat::infra::isReticulumMeshProtocol(protocol);
        switch (id)
        {
        case Id::NetTxEnabled:
            return protocol == chat::MeshProtocol::MeshCore ? "mc_tx" : reticulum ? "rt_tx"
                                                                                  : "mt_tx";
        case Id::MeshProtocol:
            return "mesh_protocol";
        case Id::ChatChannel:
            return "chat_channel";
        case Id::ChatRegion:
            return "mt_region";
        case Id::RtBearer:
            return "rt_bearer";
        case Id::NetUsePreset:
            return "mt_use_preset";
        case Id::NetPreset:
            return "mt_modem_preset";
        case Id::NetBw:
            return reticulum ? "rt_bandwidth" : "mt_bandwidth";
        case Id::NetSf:
            return reticulum ? "rt_sf" : "mt_sf";
        case Id::NetCr:
            return reticulum ? "rt_cr" : "mt_cr";
        case Id::NetTxPower:
            return reticulum ? "rt_power" : "mt_power";
        case Id::NetHopLimit:
            return "mt_hop_limit";
        case Id::NetChannelNum:
            return "mt_channel_num";
        case Id::McRegionPreset:
            return "mc_region_preset";
        case Id::McSf:
            return "mc_sf";
        case Id::McCr:
            return "mc_cr";
        case Id::McTxPower:
            return "mc_power";
        case Id::McFloodMax:
            return "mc_flood_max";
        case Id::McChannelSlot:
            return "mc_channel_slot";
        case Id::McSendProfile:
            return "mc_send_profile";
        case Id::McForwardProfile:
            return "mc_forward_profile";
        case Id::NetUtil:
            return "net_channel_util";
        case Id::PrivacyEncrypt:
            return "privacy_encrypt";
        case Id::ScreenBrightness:
            return "screen_brightness";
        case Id::SpeakerVolume:
            return "speaker_volume";
        default:
            return nullptr;
        }
    }

    static void readDevice(Fields& fields)
    {
        std::snprintf(fields.device_node_id, sizeof(fields.device_node_id), "!%08lX",
                      static_cast<unsigned long>(app::messagingFacade().getSelfNodeId()));
    }

    static void readIdentity(Fields& fields)
    {
        if (!app::hasAppFacade()) return;
        const auto& cfg = app::configFacade().readConfig();
        copy_bounded(fields.rt_announce_state, sizeof(fields.rt_announce_state), "--");
        copy_bounded(fields.rt_identity_hash,
                     sizeof(fields.rt_identity_hash),
                     "--");
        copy_bounded(fields.rt_lxmf_address,
                     sizeof(fields.rt_lxmf_address),
                     "--");
        copy_bounded(fields.rt_display_name,
                     sizeof(fields.rt_display_name),
                     "--");
        if (!chat::infra::isReticulumMeshProtocol(cfg.mesh_protocol))
        {
            return;
        }

        const chat::IMeshAdapter* adapter = app::messagingFacade().getMeshAdapter();
        chat::ReticulumLocalIdentityInfo info{};
        if (!adapter || !adapter->getReticulumLocalIdentityInfo(&info) || !info.ready)
        {
            return;
        }

        const char* announce_state = "Announcements pending";
        if (info.anonymous_peer) announce_state = "Disabled in anonymous mode";
        else switch (info.announce_state)
            {
            case chat::ReticulumAnnounceState::Ready:
                announce_state = "Ready to announce";
                break;
            case chat::ReticulumAnnounceState::WaitingForTime:
                announce_state = "Waiting for time sync";
                break;
            case chat::ReticulumAnnounceState::StorageUnavailable:
                announce_state = "Clock storage unavailable";
                break;
            case chat::ReticulumAnnounceState::NeedsRepair:
                announce_state = "Clock history needs repair";
                break;
            default:
                break;
            }
        copy_bounded(fields.rt_announce_state, sizeof(fields.rt_announce_state), announce_state);

        bytes_to_wrapped_hash(info.identity_hash,
                              fields.rt_identity_hash,
                              sizeof(fields.rt_identity_hash));
        bytes_to_wrapped_hash(info.lxmf_address,
                              fields.rt_lxmf_address,
                              sizeof(fields.rt_lxmf_address));
        copy_bounded(fields.rt_display_name,
                     sizeof(fields.rt_display_name),
                     info.display_name[0] != '\0' ? info.display_name : "--");
    }

    [[gnu::always_inline]] static void load(Fields& fields)
    {
        auto& app_ctx = app::configFacade();
        app_ctx.getEffectiveUserInfo(fields.user_name,
                                     sizeof(fields.user_name),
                                     fields.short_name,
                                     sizeof(fields.short_name));
        const app::AppConfig& cfg = app_ctx.readConfig();
        fields.chat_protocol = static_cast<int>(cfg.mesh_protocol);
        const chat::MeshConfig& mt_cfg = cfg.meshtastic_config;
        const chat::MeshConfig& mc_cfg = cfg.meshcore_config;
        const chat::MeshConfig& reticulum_cfg = cfg.reticulumConfig();

        uint32_t gps_interval_seconds = cfg.gps_interval_ms / 1000U;
        if (gps_interval_seconds == 0)
        {
            gps_interval_seconds = 1;
        }
        fields.gps_enabled = cfg.gps_enabled;
        fields.gps_init_baud = static_cast<int>(cfg.gps_init_baud);
        fields.gps_init_probe_ms = static_cast<int>(cfg.gps_init_probe_ms);
        fields.gps_init_profile = cfg.gps_init_profile;
        fields.gps_init_rxm_policy = cfg.gps_init_rxm_policy;
        fields.gps_init_gnss_policy = cfg.gps_init_gnss_policy;
        fields.gps_init_nmea_policy = cfg.gps_init_nmea_policy;
        fields.gps_mode = cfg.gps_mode;
        fields.gps_sat_mask = cfg.gps_sat_mask;
        fields.gps_strategy = cfg.gps_strategy;
        fields.gps_interval = static_cast<int>(gps_interval_seconds);
        fields.gps_alt_ref = cfg.gps_alt_ref;
        fields.gps_coord_format = cfg.gps_coord_format;
        fields.external_nmea_output_hz = cfg.external_nmea_output_hz;
        fields.external_nmea_sentence_mask = cfg.external_nmea_sentence_mask;

        fields.map_coord_system = cfg.map_coord_system;
        fields.map_source = cfg.map_source;
        if (fields.map_source < 0 || fields.map_source > 2)
        {
            fields.map_source = 0;
        }
        fields.map_contour_enabled = cfg.map_contour_enabled;
        fields.map_track_enabled = cfg.map_track_enabled;
        fields.map_track_interval = cfg.map_track_interval;
        fields.map_track_format = cfg.map_track_format;

        fields.chat_region = mt_cfg.region;
        fields.chat_channel = cfg.chat_channel;
        ::settings::ui::channel::sync_meshtastic_channel_fields(cfg, fields);
        const uint8_t* active_psk = nullptr;
        size_t active_psk_len = 0;
        if (cfg.mesh_protocol == chat::MeshProtocol::MeshCore)
        {
            const chat::MeshCoreChannelConfig& active_channel =
                mc_cfg.meshCoreChannel(mc_cfg.meshcore_channel_slot);
            active_psk = active_channel.key;
            active_psk_len = chat::kMeshCoreChannelKeyLen;
        }
        else if (cfg.mesh_protocol == chat::MeshProtocol::Meshtastic)
        {
            active_psk = mt_cfg.secondary_key;
            active_psk_len = chat::normalizeMeshtasticChannelKeyLen(mt_cfg.secondary_key,
                                                                    sizeof(mt_cfg.secondary_key),
                                                                    mt_cfg.secondary_key_len);
        }
        if (!active_psk || active_psk_len == 0 ||
            ::settings::ui::channel::is_zero_key(active_psk, active_psk_len))
        {
            fields.chat_psk[0] = '\0';
        }
        else
        {
            ::settings::ui::channel::bytes_to_hex(active_psk,
                                                  active_psk_len,
                                                  fields.chat_psk,
                                                  sizeof(fields.chat_psk));
        }

        if (chat::infra::isReticulumMeshProtocol(cfg.mesh_protocol))
        {
            fields.net_use_preset = 0;
            fields.net_modem_preset = 0;
            fields.net_manual_bw = static_cast<int>(std::lround(reticulum_cfg.bandwidth_khz));
            fields.net_manual_sf = reticulum_cfg.spread_factor;
            fields.net_manual_cr = reticulum_cfg.coding_rate;
            float_to_text(reticulum_cfg.override_frequency_mhz, fields.net_override_freq,
                          sizeof(fields.net_override_freq));
            fields.rt_bearer_policy =
                reticulum_bearer_policy_to_value(reticulum_cfg.reticulum_interface_policy);
            fields.rt_lora_enabled = reticulum_cfg.reticulum_lora_enabled;
            fields.rt_wifi_gateway_enabled = reticulum_cfg.reticulum_wifi_gateway_enabled;
            fields.rt_wifi_auto_connect = reticulum_cfg.reticulum_wifi_auto_connect;
            fields.rt_anonymous_peer = reticulum_cfg.reticulum_anonymous_peer;
            fields.rt_location_requests =
                reticulum_cfg.reticulum_allow_location_requests;
            copy_bounded(fields.rt_wifi_gateway_host,
                         sizeof(fields.rt_wifi_gateway_host),
                         reticulum_cfg.reticulum_wifi_gateway_host);
            std::snprintf(fields.rt_wifi_gateway_port,
                          sizeof(fields.rt_wifi_gateway_port),
                          "%u",
                          static_cast<unsigned>(
                              reticulum_cfg.reticulum_wifi_gateway_port != 0
                                  ? reticulum_cfg.reticulum_wifi_gateway_port
                                  : 4242));
        }
        else
        {
            fields.net_use_preset = mt_cfg.use_preset;
            fields.net_modem_preset = mt_cfg.modem_preset;
            fields.net_manual_bw = static_cast<int>(std::lround(mt_cfg.bandwidth_khz));
            fields.net_manual_sf = mt_cfg.spread_factor;
            fields.net_manual_cr = mt_cfg.coding_rate;
            float_to_text(mt_cfg.override_frequency_mhz, fields.net_override_freq,
                          sizeof(fields.net_override_freq));
        }

        int tx_power = cfg.activeMeshConfig().tx_power;
        if (tx_power < kNetTxPowerMin) tx_power = kNetTxPowerMin;
        if (tx_power > kNetTxPowerMax) tx_power = kNetTxPowerMax;
        fields.net_tx_power = tx_power;
        fields.net_hop_limit = mt_cfg.hop_limit;
        fields.net_tx_enabled = cfg.activeMeshConfig().tx_enabled;
        fields.net_override_duty_cycle = mt_cfg.override_duty_cycle;
        fields.net_channel_num = mt_cfg.channel_num;
        fields.net_relay = mt_cfg.enable_relay;
        float_to_text(mt_cfg.frequency_offset_mhz, fields.net_freq_offset, sizeof(fields.net_freq_offset));
        fields.net_duty_cycle = cfg.net_duty_cycle;
        fields.net_channel_util = cfg.net_channel_util;
        fields.mt_mqtt_enabled = cfg.meshtastic_mqtt_enabled;
        fields.mt_mqtt_uplink = cfg.meshtastic_mqtt_uplink_enabled;
        fields.mt_mqtt_downlink = cfg.meshtastic_mqtt_downlink_enabled;
        copy_bounded(fields.mt_mqtt_host,
                     sizeof(fields.mt_mqtt_host),
                     cfg.meshtastic_mqtt_host);
        std::snprintf(fields.mt_mqtt_port,
                      sizeof(fields.mt_mqtt_port),
                      "%u",
                      static_cast<unsigned>(
                          cfg.meshtastic_mqtt_port != 0
                              ? cfg.meshtastic_mqtt_port
                              : 1883));
        copy_bounded(fields.mt_mqtt_root,
                     sizeof(fields.mt_mqtt_root),
                     cfg.meshtastic_mqtt_root[0]
                         ? cfg.meshtastic_mqtt_root
                         : app::AppConfig::kDefaultMeshtasticMqttRoot);
        copy_bounded(fields.mt_mqtt_user,
                     sizeof(fields.mt_mqtt_user),
                     cfg.meshtastic_mqtt_username);
        copy_bounded(fields.mt_mqtt_pass,
                     sizeof(fields.mt_mqtt_pass),
                     cfg.meshtastic_mqtt_password);

        if (chat::meshcore::isValidRegionPresetId(mc_cfg.meshcore_region_preset))
        {
            fields.mc_region_preset = mc_cfg.meshcore_region_preset;
        }
        else
        {
            fields.mc_region_preset = 0;
        }
        float_to_text(mc_cfg.meshcore_freq_mhz, fields.mc_freq, sizeof(fields.mc_freq));
        float_to_text(mc_cfg.meshcore_bw_khz, fields.mc_bw, sizeof(fields.mc_bw));
        fields.mc_sf = mc_cfg.meshcore_sf;
        fields.mc_cr = mc_cfg.meshcore_cr;
        int mc_tx_power = mc_cfg.tx_power;
        if (mc_tx_power < kNetTxPowerMin) mc_tx_power = kNetTxPowerMin;
        if (mc_tx_power > kNetTxPowerMax) mc_tx_power = kNetTxPowerMax;
        fields.mc_tx_power = mc_tx_power;
        fields.mc_client_repeat = mc_cfg.meshcore_client_repeat;
        float_to_text(mc_cfg.meshcore_rx_delay_base, fields.mc_rx_delay, sizeof(fields.mc_rx_delay));
        float_to_text(mc_cfg.meshcore_airtime_factor, fields.mc_airtime, sizeof(fields.mc_airtime));
        fields.mc_flood_max = mc_cfg.meshcore_flood_max;
        fields.mc_multi_acks = mc_cfg.meshcore_multi_acks;
        fields.mc_send_profile = static_cast<int>(static_cast<uint8_t>(mc_cfg.meshcore_send_profile));
        fields.mc_forward_profile = static_cast<int>(static_cast<uint8_t>(mc_cfg.meshcore_forward_profile));
        fields.mc_channel_slot =
            chat::normalizeMeshCoreChannelSlot(mc_cfg.meshcore_channel_slot);
        ::settings::ui::channel::sync_meshcore_channel_fields(cfg, fields);
        fields.mc_mqtt_enabled = mc_cfg.meshcore_mqtt_enabled;
        fields.mc_mqtt_uplink = mc_cfg.meshcore_mqtt_uplink_enabled;
        fields.mc_mqtt_downlink = mc_cfg.meshcore_mqtt_downlink_enabled;
        copy_bounded(fields.mc_mqtt_host,
                     sizeof(fields.mc_mqtt_host),
                     mc_cfg.meshcore_mqtt_host);
        std::snprintf(fields.mc_mqtt_port,
                      sizeof(fields.mc_mqtt_port),
                      "%u",
                      static_cast<unsigned>(
                          mc_cfg.meshcore_mqtt_port != 0
                              ? mc_cfg.meshcore_mqtt_port
                              : 1883));
        copy_bounded(fields.mc_mqtt_root,
                     sizeof(fields.mc_mqtt_root),
                     mc_cfg.meshcore_mqtt_root[0]
                         ? mc_cfg.meshcore_mqtt_root
                         : app::AppConfig::kDefaultMeshCoreMqttRoot);
        copy_bounded(fields.mc_mqtt_user,
                     sizeof(fields.mc_mqtt_user),
                     mc_cfg.meshcore_mqtt_username);
        copy_bounded(fields.mc_mqtt_pass,
                     sizeof(fields.mc_mqtt_pass),
                     mc_cfg.meshcore_mqtt_password);

        fields.privacy_encrypt_mode = cfg.privacy_encrypt_mode;
        runtime_settings_source().readTcpEndpoint(fields);
    }

    // Read only dependent values, preserving every unrelated draft.
    static void refresh(Id id, Fields& fields)
    {
        const auto& cfg = app::configFacade().readConfig();
        const auto& mc = cfg.meshcore_config;
        switch (id)
        {
        case Id::MtMqttPort:
            std::snprintf(fields.mt_mqtt_port, sizeof(fields.mt_mqtt_port), "%u", static_cast<unsigned>(cfg.meshtastic_mqtt_port));
            break;
        case Id::MtMqttRoot:
            copy_bounded(fields.mt_mqtt_root, sizeof(fields.mt_mqtt_root), cfg.meshtastic_mqtt_root);
            break;
        case Id::McMqttPort:
            std::snprintf(fields.mc_mqtt_port, sizeof(fields.mc_mqtt_port), "%u", static_cast<unsigned>(mc.meshcore_mqtt_port));
            break;
        case Id::McMqttRoot:
            copy_bounded(fields.mc_mqtt_root, sizeof(fields.mc_mqtt_root), mc.meshcore_mqtt_root);
            break;
        case Id::RtBearer:
        {
            const auto& config = cfg.reticulumConfig();
            fields.rt_bearer_policy = reticulum_bearer_policy_to_value(config.reticulum_interface_policy);
            fields.rt_lora_enabled = config.reticulum_lora_enabled;
            fields.rt_wifi_gateway_enabled = config.reticulum_wifi_gateway_enabled;
            break;
        }
        case Id::ChatRegion:
            fields.net_tx_power = cfg.meshtastic_config.tx_power;
            break;
        case Id::NetBw:
        case Id::NetSf:
        case Id::NetCr:
            fields.net_use_preset = cfg.meshtastic_config.use_preset;
            break;
        case Id::McRegionPreset:
            fields.mc_region_preset = mc.meshcore_region_preset;
            if (mc.meshcore_region_preset != 0)
            {
                float_to_text(mc.meshcore_freq_mhz, fields.mc_freq, sizeof(fields.mc_freq));
                float_to_text(mc.meshcore_bw_khz, fields.mc_bw, sizeof(fields.mc_bw));
                fields.mc_sf = mc.meshcore_sf;
                fields.mc_cr = mc.meshcore_cr;
                fields.mc_tx_power = mc.tx_power;
            }
            break;
        case Id::McChannelSlot:
            ::settings::ui::channel::sync_meshcore_channel_fields(cfg, fields);
            break;
        default:
            break;
        }
    }

  private:
    static void copy_bounded(char* out, size_t out_len, const char* text)
    {
        if (!out || out_len == 0)
        {
            return;
        }
        std::snprintf(out, out_len, "%s", text ? text : "");
    }
    static void bytes_to_wrapped_hash(const uint8_t* data, char* out, size_t out_len)
    {
        if (!out || out_len == 0)
        {
            return;
        }
        out[0] = '\0';
        if (!data || out_len < 35)
        {
            copy_bounded(out, out_len, "--");
            return;
        }

        static const char* kHex = "0123456789ABCDEF";
        size_t cursor = 0;
        for (size_t index = 0; index < chat::kReticulumPeerHashSize; ++index)
        {
            if (index == 8)
            {
                out[cursor++] = '\n';
            }
            const uint8_t b = data[index];
            out[cursor++] = kHex[b >> 4];
            out[cursor++] = kHex[b & 0x0F];
        }
        out[cursor] = '\0';
    }
    static void float_to_text(float value, char* out, size_t out_len)
    {
        if (!out || out_len == 0)
        {
            return;
        }
        std::snprintf(out, out_len, "%.3f", static_cast<double>(value));
    }
    static int reticulum_bearer_policy_to_value(chat::ReticulumInterfacePolicy policy)
    {
        using Policy = chat::ReticulumInterfacePolicy;
        return static_cast<int>(policy == Policy::LoRaOnly || policy == Policy::WifiGatewayOnly ? policy : Policy::All);
    }
};
} // namespace ui::presentation_sources
