#include "ui/screens/settings/settings_channel_actions.h"

#include "app/app_facade_access.h"
#include "chat/domain/chat_types.h"
#include "platform/ui/settings_store.h"
#include "ui/presentation_sources/runtime_settings_source.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>

#if defined(ESP_PLATFORM)
#include "esp_random.h"
#endif

namespace settings::ui::channel
{

namespace
{

void copy_bounded(char* out, std::size_t out_len, const char* text)
{
    if (!out || out_len == 0)
    {
        return;
    }
    if (!text)
    {
        out[0] = '\0';
        return;
    }
    std::size_t copy_len = std::strlen(text);
    if (copy_len >= out_len)
    {
        copy_len = out_len - 1U;
    }
    std::memmove(out, text, copy_len);
    out[copy_len] = '\0';
}

bool parse_hex_char(char c, std::uint8_t& out)
{
    if (c >= '0' && c <= '9')
    {
        out = static_cast<std::uint8_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f')
    {
        out = static_cast<std::uint8_t>(10 + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'F')
    {
        out = static_cast<std::uint8_t>(10 + (c - 'A'));
        return true;
    }
    return false;
}

void fill_random_bytes(std::uint8_t* out, std::size_t len)
{
    if (!out)
    {
        return;
    }
    std::size_t offset = 0;
    while (offset < len)
    {
#if defined(ESP_PLATFORM)
        const std::uint32_t value = esp_random();
#else
        const std::uint32_t value = static_cast<std::uint32_t>(std::rand());
#endif
        for (std::size_t byte_index = 0; byte_index < sizeof(value) && offset < len;
             ++byte_index)
        {
            out[offset++] =
                static_cast<std::uint8_t>((value >> (byte_index * 8U)) & 0xFFU);
        }
    }
}

bool generate_hex_key(char* out, std::size_t out_len, std::size_t key_len)
{
    if (!out || out_len == 0)
    {
        return false;
    }
    out[0] = '\0';
    if (key_len == 0 || key_len > chat::kMeshtasticChannelKeyMaxLen)
    {
        return false;
    }
    std::uint8_t key[chat::kMeshtasticChannelKeyMaxLen] = {};
    fill_random_bytes(key, key_len);
    bytes_to_hex(key, key_len, out, out_len);
    return out[0] != '\0';
}

} // namespace

bool is_zero_key(const std::uint8_t* key, std::size_t len)
{
    if (!key || len == 0)
    {
        return true;
    }
    for (std::size_t i = 0; i < len; ++i)
    {
        if (key[i] != 0)
        {
            return false;
        }
    }
    return true;
}

void bytes_to_hex(const std::uint8_t* data, std::size_t len, char* out, std::size_t out_len)
{
    if (!out || out_len == 0)
    {
        return;
    }
    out[0] = '\0';
    if (!data || len == 0)
    {
        return;
    }
    constexpr char kHex[] = "0123456789ABCDEF";
    const std::size_t required = len * 2 + 1;
    if (out_len < required)
    {
        return;
    }
    for (std::size_t i = 0; i < len; ++i)
    {
        const std::uint8_t b = data[i];
        out[i * 2] = kHex[b >> 4];
        out[i * 2 + 1] = kHex[b & 0x0F];
    }
    out[len * 2] = '\0';
}

bool parse_psk(const char* text,
               std::uint8_t* out,
               std::size_t out_len,
               std::size_t* parsed_len)
{
    if (!out || out_len == 0)
    {
        return false;
    }
    if (parsed_len)
    {
        *parsed_len = 0;
    }
    if (!text || text[0] == '\0')
    {
        std::memset(out, 0, out_len);
        return true;
    }
    const std::size_t len = std::strlen(text);
    if ((len == 32 || len == 64) && out_len >= len / 2)
    {
        const std::size_t byte_len = len / 2;
        for (std::size_t i = 0; i < byte_len; ++i)
        {
            std::uint8_t hi = 0;
            std::uint8_t lo = 0;
            if (!parse_hex_char(text[i * 2], hi) || !parse_hex_char(text[i * 2 + 1], lo))
            {
                return false;
            }
            out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
        }
        if (parsed_len)
        {
            *parsed_len = byte_len;
        }
        return true;
    }
    if ((len == 16 || len == 32) && out_len >= len)
    {
        std::memcpy(out, text, len);
        if (parsed_len)
        {
            *parsed_len = len;
        }
        return true;
    }
    return false;
}

void meshtastic_key_to_text(const std::uint8_t* key,
                            std::size_t key_capacity,
                            std::uint8_t stored_len,
                            char* out,
                            std::size_t out_len)
{
    const std::uint8_t key_len =
        chat::normalizeMeshtasticChannelKeyLen(key, key_capacity, stored_len);
    if (key_len == 0)
    {
        if (out && out_len > 0)
        {
            out[0] = '\0';
        }
        return;
    }
    bytes_to_hex(key, key_len, out, out_len);
}

bool parse_meshtastic_key_text(const char* text,
                               std::uint8_t* key,
                               std::size_t key_capacity,
                               std::uint8_t* out_key_len)
{
    if (!key || key_capacity < chat::kMeshtasticChannelKeyDefaultLen || !out_key_len)
    {
        return false;
    }
    std::uint8_t parsed[chat::kMeshtasticChannelKeyMaxLen] = {};
    std::size_t parsed_len = 0;
    if (!parse_psk(text, parsed, key_capacity, &parsed_len))
    {
        return false;
    }
    std::memset(key, 0, key_capacity);
    if (parsed_len > 0)
    {
        std::memcpy(key, parsed, parsed_len);
    }
    *out_key_len =
        chat::normalizeMeshtasticChannelKeyLen(key,
                                               key_capacity,
                                               static_cast<std::uint8_t>(parsed_len));
    return true;
}

void sync_meshtastic_channel_fields(const app::AppConfig& config, SettingsData& settings)
{
    settings.mt_primary_enabled = config.primary_enabled;
    copy_bounded(settings.mt_primary_name,
                 sizeof(settings.mt_primary_name),
                 config.meshtastic_config.primary_channel_name);
    meshtastic_key_to_text(config.meshtastic_config.primary_key,
                           sizeof(config.meshtastic_config.primary_key),
                           config.meshtastic_config.primary_key_len,
                           settings.mt_primary_key,
                           sizeof(settings.mt_primary_key));
    settings.mt_primary_uplink = config.primary_uplink_enabled;
    settings.mt_primary_downlink = config.primary_downlink_enabled;

    settings.mt_secondary_enabled = config.secondary_enabled;
    copy_bounded(settings.mt_secondary_name,
                 sizeof(settings.mt_secondary_name),
                 config.meshtastic_config.secondary_channel_name);
    meshtastic_key_to_text(config.meshtastic_config.secondary_key,
                           sizeof(config.meshtastic_config.secondary_key),
                           config.meshtastic_config.secondary_key_len,
                           settings.mt_secondary_key,
                           sizeof(settings.mt_secondary_key));
    settings.mt_secondary_uplink = config.secondary_uplink_enabled;
    settings.mt_secondary_downlink = config.secondary_downlink_enabled;
}

void sync_meshcore_channel_fields(const app::AppConfig& config, SettingsData& settings)
{
    const chat::MeshConfig& mesh = config.meshcore_config;
    const uint8_t slot =
        chat::normalizeMeshCoreChannelSlot(static_cast<uint8_t>(settings.mc_channel_slot));
    settings.mc_channel_slot = slot;
    const chat::MeshCoreChannelConfig& channel = mesh.meshCoreChannel(slot);
    settings.mc_channel_enabled = (slot == 0) ? true : channel.enabled;
    copy_bounded(settings.mc_channel_name,
                 sizeof(settings.mc_channel_name),
                 channel.name);
    if (is_zero_key(channel.key, chat::kMeshCoreChannelKeyLen))
    {
        settings.mc_channel_key[0] = '\0';
    }
    else
    {
        bytes_to_hex(channel.key,
                     chat::kMeshCoreChannelKeyLen,
                     settings.mc_channel_key,
                     sizeof(settings.mc_channel_key));
    }
}

bool generate_meshtastic_channel_key(app::AppConfig& config,
                                     SettingsData& settings,
                                     bool primary)
{
    char generated[65] = {};
    if (!generate_hex_key(generated,
                          sizeof(generated),
                          chat::kMeshtasticChannelKeyDefaultLen))
    {
        return false;
    }

    chat::MeshConfig& mesh = config.meshtastic_config;
    std::uint8_t* key = primary ? mesh.primary_key : mesh.secondary_key;
    std::uint8_t* key_len = primary ? &mesh.primary_key_len : &mesh.secondary_key_len;
    if (!parse_meshtastic_key_text(generated,
                                   key,
                                   chat::kMeshtasticChannelKeyMaxLen,
                                   key_len))
    {
        return false;
    }
    copy_bounded(primary ? settings.mt_primary_key : settings.mt_secondary_key,
                 primary ? sizeof(settings.mt_primary_key) : sizeof(settings.mt_secondary_key),
                 generated);
    return true;
}

bool generate_meshcore_channel_key(app::AppConfig& config, SettingsData& settings)
{
    char generated[33] = {};
    if (!generate_hex_key(generated, sizeof(generated), chat::kMeshCoreChannelKeyLen))
    {
        return false;
    }
    std::uint8_t key[chat::kMeshCoreChannelKeyLen] = {};
    if (!parse_psk(generated, key, sizeof(key)))
    {
        return false;
    }
    chat::MeshConfig& mesh = config.meshcore_config;
    const uint8_t slot =
        chat::normalizeMeshCoreChannelSlot(static_cast<uint8_t>(settings.mc_channel_slot));
    chat::MeshCoreChannelConfig& channel = mesh.meshCoreChannel(slot);
    std::memcpy(channel.key, key, sizeof(key));
    if (slot != 0)
    {
        channel.enabled = true;
    }
    mesh.meshcore_channel_slot = slot;
    mesh.syncMeshCoreLegacyChannelMirror();
    settings.mc_channel_enabled = (slot == 0) ? true : channel.enabled;
    copy_bounded(settings.mc_channel_key, sizeof(settings.mc_channel_key), generated);
    return true;
}

// Keep the clear path's register spills out of both key generation paths.
[[gnu::noinline]] static void reset_meshcore_channel(app::AppConfig& config, SettingsData& fields)
{
    const auto slot = chat::normalizeMeshCoreChannelSlot(static_cast<uint8_t>(fields.mc_channel_slot));
    auto& mesh = config.meshcore_config;
    auto& entry = mesh.meshCoreChannel(slot);
    entry.enabled = slot == 0;
    std::memset(entry.name, 0, sizeof(entry.name));
    std::memset(entry.key, 0, sizeof(entry.key));
    if (slot == 0)
    {
        copy_bounded(entry.name, sizeof(entry.name), "Public");
    }
    mesh.meshcore_channel_slot = slot;
    mesh.syncMeshCoreLegacyChannelMirror();
    sync_meshcore_channel_fields(config, fields);
}

} // namespace settings::ui::channel

namespace ui::presentation_sources
{
UiActionResult RuntimeSettingsActionSink::resetMesh(::settings::ui::SettingsData& fields)
{
    auto& facade = app::configFacade();
    auto edit = facade.beginConfigEdit();
    if (!edit) return UiActionResult::fail(UiActionFailure::NotReady);
    auto& config = edit.config();
    // Reconstruct in the edit buffer to avoid a task-stack MeshConfig temporary.
    static_assert(std::is_trivially_destructible_v<chat::MeshConfig>);
    ::new (&config.meshtastic_config) chat::MeshConfig();
    config.meshtastic_config.region = app::AppConfig::kDefaultRegionCode;
    config.applyMeshtasticMqttFactoryDefaults();
    ::new (&config.meshcore_config) chat::MeshConfig();
    config.applyMeshCoreFactoryDefaults();
    ::new (&config.reticulumConfig()) chat::MeshConfig();
    config.applyReticulumFactoryDefaults();
    config.meshcore_config.resetMeshCoreChannels();
    edit.commit(app::AppConfigChangeSet::mesh());
    facade.applyMeshConfig();

    const auto& saved = facade.readConfig();
    fields.chat_protocol = static_cast<int>(saved.mesh_protocol);
    fields.chat_region = saved.meshtastic_config.region;
    fields.chat_channel = 0;
    fields.chat_psk[0] = '\0';
    ::settings::ui::channel::sync_meshtastic_channel_fields(saved, fields);
    fields.net_use_preset = saved.meshtastic_config.use_preset;
    fields.net_modem_preset = saved.meshtastic_config.modem_preset;
    fields.net_tx_power = saved.activeMeshConfig().tx_power;
    fields.net_hop_limit = saved.meshtastic_config.hop_limit;
    const chat::MeshConfig& active_cfg = saved.activeMeshConfig();
    fields.net_tx_enabled = active_cfg.tx_enabled;
    fields.net_relay = saved.meshtastic_config.enable_relay;
    fields.net_duty_cycle = true;
    fields.net_channel_util = 0;
    fields.rt_bearer_policy =
        static_cast<int>(saved.reticulumConfig().reticulum_interface_policy);
    fields.rt_lora_enabled = saved.reticulumConfig().reticulum_lora_enabled;
    fields.rt_wifi_gateway_enabled =
        saved.reticulumConfig().reticulum_wifi_gateway_enabled;
    fields.rt_wifi_auto_connect =
        saved.reticulumConfig().reticulum_wifi_auto_connect;
    fields.rt_anonymous_peer =
        saved.reticulumConfig().reticulum_anonymous_peer;
    fields.rt_location_requests =
        saved.reticulumConfig().reticulum_allow_location_requests;
    fields.mt_mqtt_enabled = saved.meshtastic_mqtt_enabled;
    fields.mt_mqtt_uplink = saved.meshtastic_mqtt_uplink_enabled;
    fields.mt_mqtt_downlink = saved.meshtastic_mqtt_downlink_enabled;
    ::settings::ui::channel::copy_bounded(fields.mt_mqtt_host,
                                          sizeof(fields.mt_mqtt_host),
                                          saved.meshtastic_mqtt_host);
    std::snprintf(fields.mt_mqtt_port,
                  sizeof(fields.mt_mqtt_port),
                  "%u",
                  static_cast<unsigned>(saved.meshtastic_mqtt_port));
    ::settings::ui::channel::copy_bounded(fields.mt_mqtt_root,
                                          sizeof(fields.mt_mqtt_root),
                                          saved.meshtastic_mqtt_root);
    ::settings::ui::channel::copy_bounded(fields.mt_mqtt_user,
                                          sizeof(fields.mt_mqtt_user),
                                          saved.meshtastic_mqtt_username);
    ::settings::ui::channel::copy_bounded(fields.mt_mqtt_pass,
                                          sizeof(fields.mt_mqtt_pass),
                                          saved.meshtastic_mqtt_password);
    fields.mc_region_preset = saved.meshcore_config.meshcore_region_preset;

    static constexpr const char* kResetKeys[] = {
        "mesh_protocol",
        "chat_channel",
        "chat_psk",
        "mt_primary_enabled",
        "mt_primary_name",
        "mt_primary_key",
        "mt_primary_uplink",
        "mt_primary_downlink",
        "mt_secondary_enabled",
        "mt_secondary_name",
        "mt_secondary_key",
        "mt_secondary_uplink",
        "mt_secondary_downlink",
        "mt_mqtt_enabled",
        "mt_mqtt_uplink",
        "mt_mqtt_downlink",
        "mt_mqtt_host",
        "mt_mqtt_port",
        "mt_mqtt_root",
        "mt_mqtt_user",
        "mt_mqtt_pass",
        "mc_channel_name",
        "mc_channel_key",
        "mc_channel_clear",
        "mc_mqtt_enabled",
        "mc_mqtt_uplink",
        "mc_mqtt_downlink",
        "mc_mqtt_host",
        "mc_mqtt_port",
        "mc_mqtt_root",
        "mc_mqtt_user",
        "mc_mqtt_pass",
        "mc_ch_name",
        "mc_ch_key",
        "net_preset",
        "net_use_preset",
        "net_bw",
        "net_sf",
        "net_cr",
        "net_tx_power",
        "net_hop_limit",
        "net_tx_enabled",
        "net_channel_num",
        "net_freq_offset",
        "net_relay",
        "net_duty_cycle",
        "net_util",
        "mc_freq",
        "mc_bw",
        "mc_sf",
        "mc_cr",
        "mc_tx_power",
        "mc_tx",
        "mc_repeat",
        "mc_rx_delay",
        "mc_airtime",
        "mc_flood_max",
        "mc_multi_acks",
        "mc_send_prof",
        "mc_fwd_prof",
        "mc_channel_slot",
        "mc_channel_enabled",
        "mc_ch_slot",
        "rt_bearer",
        "rt_lora_enabled",
        "rt_wifi_gateway",
        "rt_wifi_host",
        "rt_wifi_port",
        "rt_wifi_auto",
        "rt_anonymous_peer",
    };
    ::platform::ui::settings_store::remove_keys("settings", kResetKeys, sizeof(kResetKeys) / sizeof(kResetKeys[0]));

    return UiActionResult::success();
}

UiActionResult RuntimeSettingsActionSink::applyChannelText(::settings::ui::SettingId id, const char* text,
                                                           ::settings::ui::SettingsData& fields)
{
    using ::settings::ui::SettingId;
    namespace channel = ::settings::ui::channel;
    const bool common = id == SettingId::ChatPsk;
    const bool primary = id == SettingId::MtPrimaryName || id == SettingId::MtPrimaryKey;
    const bool core = id == SettingId::McChannelName || id == SettingId::McChannelKey;
    if (!common && !primary && !core && id != SettingId::MtSecondaryName && id != SettingId::MtSecondaryKey)
        return UiActionResult::fail(UiActionFailure::Unsupported);
    if (!text) return UiActionResult::fail(UiActionFailure::InvalidInput);

    auto& facade = app::configFacade();
    auto edit = facade.beginConfigEdit();
    if (!edit) return UiActionResult::fail(UiActionFailure::NotReady);
    auto& config = edit.config();
    if (core || (common && config.mesh_protocol == chat::MeshProtocol::MeshCore))
    {
        auto& mesh = config.meshcore_config;
        const auto slot = chat::normalizeMeshCoreChannelSlot(
            common ? mesh.meshcore_channel_slot : static_cast<uint8_t>(fields.mc_channel_slot));
        auto& entry = mesh.meshCoreChannel(slot);
        if (id == SettingId::McChannelName)
        {
            channel::copy_bounded(entry.name, sizeof(entry.name), text);
            if (slot && entry.name[0]) entry.enabled = true;
        }
        else
        {
            uint8_t key[chat::kMeshCoreChannelKeyLen] = {};
            if (!channel::parse_psk(text, key, sizeof(key)))
                return UiActionResult::fail(UiActionFailure::InvalidInput);
            std::memcpy(entry.key, key, sizeof(key));
            if (slot) entry.enabled = true;
        }
        if (!common) mesh.meshcore_channel_slot = slot;
        mesh.syncMeshCoreLegacyChannelMirror();
        if (!common) channel::sync_meshcore_channel_fields(config, fields);
    }
    else
    {
        auto& mesh = config.meshtastic_config;
        if (id == SettingId::MtPrimaryName)
            channel::copy_bounded(mesh.primary_channel_name, sizeof(mesh.primary_channel_name), text);
        else if (id == SettingId::MtSecondaryName)
            channel::copy_bounded(mesh.secondary_channel_name, sizeof(mesh.secondary_channel_name), text);
        else if (!channel::parse_meshtastic_key_text(text,
                                                     primary ? mesh.primary_key : mesh.secondary_key,
                                                     primary ? sizeof(mesh.primary_key) : sizeof(mesh.secondary_key),
                                                     primary ? &mesh.primary_key_len : &mesh.secondary_key_len))
            return UiActionResult::fail(UiActionFailure::InvalidInput);
    }
    edit.commit(app::AppConfigChangeSet::channels());
    facade.applyMeshConfig();
    return UiActionResult::success();
}

UiActionResult RuntimeSettingsActionSink::applyChannelAction(::settings::ui::SettingId id,
                                                             ::settings::ui::SettingsData& fields)
{
    using ::settings::ui::SettingId;
    namespace channel = ::settings::ui::channel;
    if (id != SettingId::MtPrimaryKeyGenerate && id != SettingId::MtSecondaryKeyGenerate &&
        id != SettingId::McChannelKeyGenerate && id != SettingId::McChannelClear && id != SettingId::McChannelEnabled)
    {
        return UiActionResult::fail(UiActionFailure::Unsupported);
    }
    auto& facade = app::configFacade();
    auto edit = facade.beginConfigEdit();
    if (!edit)
    {
        return UiActionResult::fail(UiActionFailure::NotReady);
    }
    auto& config = edit.config();
    if (id == SettingId::McChannelClear)
    {
        channel::reset_meshcore_channel(config, fields);
    }
    else if (id == SettingId::McChannelEnabled)
    {
        auto& mesh = config.meshcore_config;
        const auto slot = chat::normalizeMeshCoreChannelSlot(static_cast<uint8_t>(fields.mc_channel_slot));
        mesh.meshCoreChannel(slot).enabled = !slot || fields.mc_channel_enabled;
        mesh.meshcore_channel_slot = slot;
        mesh.syncMeshCoreLegacyChannelMirror();
        channel::sync_meshcore_channel_fields(config, fields);
    }
    else
    {
        const bool generated = id == SettingId::McChannelKeyGenerate
                                   ? channel::generate_meshcore_channel_key(config, fields)
                                   : channel::generate_meshtastic_channel_key(config, fields, id == SettingId::MtPrimaryKeyGenerate);
        if (!generated)
        {
            return UiActionResult::fail(UiActionFailure::Rejected);
        }
    }
    edit.commit(app::AppConfigChangeSet::channels());
    facade.applyMeshConfig();
    return UiActionResult::success();
}
} // namespace ui::presentation_sources
