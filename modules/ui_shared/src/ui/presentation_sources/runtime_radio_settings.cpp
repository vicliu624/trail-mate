#include "ui/presentation_sources/runtime_radio_settings.h"

#include "app/app_facades.h"
#include "chat/infra/meshcore/mc_region_presets.h"
#include "chat/infra/meshtastic/mt_region.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ui::presentation_sources
{
namespace
{
enum class Key : uint8_t
{
    Protocol,
    Channel,
    Region,
    Preset,
    Bandwidth,
    Sf,
    Cr,
    Power,
    Hop,
    ChannelNumber,
    McRegion,
    McFrequency,
    McBandwidth,
    McSf,
    McCr,
    McPower,
    McDelay,
    McAirtime,
    McFlood,
    McSlot,
    McSend,
    McForward,
    RtBearer,
    RtPower,
    RtBandwidth,
    RtSf,
    RtCr,
    Utilization,
    Privacy,
    Offset,
    Override,
    Unknown,
};

Key resolve(const char* key)
{
    static constexpr struct
    {
        const char* name;
        Key key;
    } keys[] = {
        {"mesh_protocol", Key::Protocol},
        {"chat_channel", Key::Channel},
        {"mt_region", Key::Region},
        {"mt_modem_preset", Key::Preset},
        {"mt_bandwidth", Key::Bandwidth},
        {"mt_sf", Key::Sf},
        {"mt_cr", Key::Cr},
        {"mt_power", Key::Power},
        {"mt_hop_limit", Key::Hop},
        {"mt_channel_num", Key::ChannelNumber},
        {"mc_region_preset", Key::McRegion},
        {"mc_frequency", Key::McFrequency},
        {"mc_bandwidth", Key::McBandwidth},
        {"mc_sf", Key::McSf},
        {"mc_cr", Key::McCr},
        {"mc_power", Key::McPower},
        {"mc_rx_delay", Key::McDelay},
        {"mc_airtime", Key::McAirtime},
        {"mc_flood_max", Key::McFlood},
        {"mc_channel_slot", Key::McSlot},
        {"mc_send_profile", Key::McSend},
        {"mc_forward_profile", Key::McForward},
        {"rt_bearer", Key::RtBearer},
        {"rt_power", Key::RtPower},
        {"rt_bandwidth", Key::RtBandwidth},
        {"rt_sf", Key::RtSf},
        {"rt_cr", Key::RtCr},
        {"net_channel_util", Key::Utilization},
        {"privacy_encrypt", Key::Privacy},
        {"net_freq_offset", Key::Offset},
        {"net_override_freq", Key::Override},
    };
    for (const auto& entry : keys)
        if (!std::strcmp(key, entry.name)) return entry.key;
    return Key::Unknown;
}

int step(int value, int minimum, int maximum, int direction)
{
    return direction > 0 ? (value >= maximum ? minimum : value + 1)
                         : (value <= minimum ? maximum : value - 1);
}

template <typename T, size_t N>
T cycle(T current, const T (&values)[N], int direction)
{
    size_t index = 0;
    while (index < N && std::fabs(static_cast<float>(values[index] - current)) >= 0.01F) ++index;
    if (index == N) index = 0;
    index = direction > 0 ? (index + 1) % N : (index == 0 ? N - 1 : index - 1);
    return values[index];
}

uint8_t region(uint8_t current, int direction, bool meshcore)
{
    size_t count = 0;
    const auto* mt = meshcore ? nullptr : chat::meshtastic::getRegionTable(&count);
    const auto* mc = meshcore ? chat::meshcore::getRegionPresetTable(&count) : nullptr;
    if (count == 0) return current;
    size_t index = 0;
    while (index < count && (meshcore ? mc[index].id : static_cast<uint8_t>(mt[index].code)) != current) ++index;
    if (index == count) index = 0;
    index = direction > 0 ? (index + 1) % count : (index == 0 ? count - 1 : index - 1);
    return meshcore ? mc[index].id : static_cast<uint8_t>(mt[index].code);
}

bool exactValue(Key key, const char* text, float& value)
{
    char* end = nullptr;
    value = std::strtof(text, &end);
    if (end == text || !end || *end || !std::isfinite(value)) return false;
    switch (key)
    {
    case Key::Offset:
    case Key::Override:
    case Key::McFrequency:
    case Key::McBandwidth:
    case Key::McDelay:
    case Key::McAirtime:
    case Key::Bandwidth:
    case Key::RtBandwidth:
        return true; // Custom numeric values retain the page's existing validation.
    default:
        break;
    }
    if (std::floor(value) != value) return false;
    switch (key)
    {
    case Key::Protocol:
        return value >= 1 && value <= 4;
    case Key::Channel:
        return value >= 0 && value <= 1;
    case Key::Region:
        return value >= 0 && value <= 255 && chat::meshtastic::findRegion(static_cast<meshtastic_Config_LoRaConfig_RegionCode>(static_cast<int>(value)));
    case Key::Preset:
        return value >= 0 && value <= 8;
    case Key::Sf:
    case Key::McSf:
    case Key::RtSf:
        return value >= 5 && value <= 12;
    case Key::Cr:
    case Key::McCr:
    case Key::RtCr:
        return value >= 5 && value <= 8;
    case Key::Power:
    case Key::McPower:
    case Key::RtPower:
        return value >= app::AppConfig::kTxPowerMinDbm && value <= app::AppConfig::kTxPowerMaxDbm;
    case Key::Hop:
        return value >= 0 && value <= 7;
    case Key::ChannelNumber:
        return value >= 0 && value <= 65535;
    case Key::McRegion:
        return value >= 0 && value <= 255 && chat::meshcore::isValidRegionPresetId(static_cast<uint8_t>(value));
    case Key::McFlood:
        return value >= 0 && value <= 255;
    case Key::McSlot:
        return value >= 0 && value < chat::kMeshCoreChannelMaxCount;
    case Key::McForward:
        return value >= 0 && value <= 1;
    case Key::Utilization:
        return value >= 0 && value <= 100;
    default:
        return value >= 0 && value <= 2;
    }
}

float relativeValue(Key key, const app::AppConfig& config, int direction)
{
    const auto& mt = config.meshtastic_config;
    const auto& mc = config.meshcore_config;
    switch (key)
    {
    case Key::Protocol:
    {
        constexpr int values[] = {1, 2, 4};
        return cycle(static_cast<int>(config.mesh_protocol), values, direction);
    }
    case Key::Channel:
        return step(config.chat_channel, 0, 1, direction);
    case Key::Region:
        return region(mt.region, direction, false);
    case Key::Preset:
        return step(mt.modem_preset, 0, 6, direction);
    case Key::Bandwidth:
    {
        constexpr float values[] = {62.5F, 125.0F, 250.0F, 500.0F};
        return cycle(mt.bandwidth_khz, values, direction);
    }
    case Key::Sf:
        return step(mt.spread_factor, 5, 12, direction);
    case Key::Cr:
        return step(mt.coding_rate, 5, 8, direction);
    case Key::Power:
        return step(mt.tx_power, app::AppConfig::kTxPowerMinDbm, app::AppConfig::kTxPowerMaxDbm, direction);
    case Key::Hop:
        return step(mt.hop_limit, 1, 7, direction);
    case Key::ChannelNumber:
        return step(mt.channel_num, 0, 15, direction);
    case Key::McRegion:
        return region(mc.meshcore_region_preset, direction, true);
    case Key::McFrequency:
    {
        constexpr float values[] = {433.920F, 868.125F, 869.525F, 915.000F};
        return cycle(mc.meshcore_freq_mhz, values, direction);
    }
    case Key::McBandwidth:
    {
        constexpr float values[] = {62.5F, 125.0F, 250.0F, 500.0F};
        return cycle(mc.meshcore_bw_khz, values, direction);
    }
    case Key::McSf:
        return step(mc.meshcore_sf, 5, 12, direction);
    case Key::McCr:
        return step(mc.meshcore_cr, 5, 8, direction);
    case Key::McPower:
        return step(mc.tx_power, app::AppConfig::kTxPowerMinDbm, app::AppConfig::kTxPowerMaxDbm, direction);
    case Key::McDelay:
    {
        constexpr float values[] = {0.0F, 0.5F, 1.0F, 2.0F, 5.0F};
        return cycle(mc.meshcore_rx_delay_base, values, direction);
    }
    case Key::McAirtime:
    {
        constexpr float values[] = {0.5F, 1.0F, 1.5F, 2.0F, 5.0F};
        return cycle(mc.meshcore_airtime_factor, values, direction);
    }
    case Key::McFlood:
    {
        constexpr int values[] = {8, 16, 32, 64, 128};
        return cycle(static_cast<int>(mc.meshcore_flood_max), values, direction);
    }
    case Key::McSlot:
        return step(mc.meshcore_channel_slot, 0, 7, direction);
    case Key::RtBearer:
        return step(static_cast<int>(config.reticulumConfig().reticulum_interface_policy), 0, 2, direction);
    case Key::RtPower:
        return step(config.reticulumConfig().tx_power, app::AppConfig::kTxPowerMinDbm, app::AppConfig::kTxPowerMaxDbm, direction);
    case Key::Utilization:
    {
        constexpr int values[] = {0, 25, 50, 75, 100};
        return cycle(static_cast<int>(config.net_channel_util), values, direction);
    }
    case Key::Privacy:
        return step(config.privacy_encrypt_mode, 0, 2, direction);
    default:
        return 0;
    }
}
} // namespace

ui::UiActionResult applyRadioSetting(app::IAppConfigFacade& facade,
                                     const ui::settings::SettingsPatchView& patch)
{
    const Key key = resolve(patch.key.c_str());
    if (key == Key::Unknown) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    const int direction = !std::strcmp(patch.value.c_str(), "next") ? 1 : !std::strcmp(patch.value.c_str(), "previous") ? -1
                                                                                                                        : 0;
    float value = 0;
    if (direction == 0 && !exactValue(key, patch.value.c_str(), value))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    if (key == Key::Protocol)
    {
        if (direction) value = relativeValue(key, facade.readConfig(), direction);
        const auto protocol = chat::infra::normalizeMeshProtocol(static_cast<chat::MeshProtocol>(static_cast<int>(value)));
        return facade.switchMeshProtocol(protocol, true) ? ui::UiActionResult::success()
                                                         : ui::UiActionResult::fail(ui::UiActionFailure::Rejected);
    }
    // The page has no relative controls for these exact-only keys.
    if (direction && (key == Key::Offset || key == Key::Override || key == Key::McSend || key == Key::McForward || key == Key::RtBandwidth || key == Key::RtSf || key == Key::RtCr))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    auto edit = facade.beginConfigEdit();
    if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    auto& config = edit.config();
    if (direction) value = relativeValue(key, config, direction);
    auto& mt = config.meshtastic_config;
    auto& mc = config.meshcore_config;
    switch (key)
    {
    case Key::Channel:
        config.chat_channel = value;
        break;
    case Key::Region:
    {
        mt.region = value;
        const auto* entry = chat::meshtastic::findRegion(static_cast<meshtastic_Config_LoRaConfig_RegionCode>(mt.region));
        if (entry && entry->power_limit_dbm > 0)
        {
            const int limit = entry->power_limit_dbm < app::AppConfig::kTxPowerMaxDbm ? entry->power_limit_dbm : app::AppConfig::kTxPowerMaxDbm;
            if (mt.tx_power == 0 || mt.tx_power > limit) mt.tx_power = limit;
        }
        break;
    }
    case Key::Preset:
        mt.modem_preset = value;
        mt.use_preset = true;
        break;
    case Key::Bandwidth:
        mt.bandwidth_khz = value;
        mt.use_preset = false;
        break;
    case Key::Sf:
        mt.spread_factor = value;
        mt.use_preset = false;
        break;
    case Key::Cr:
        mt.coding_rate = value;
        mt.use_preset = false;
        break;
    case Key::Power:
        mt.tx_power = value;
        break;
    case Key::Hop:
        mt.hop_limit = value;
        break;
    case Key::ChannelNumber:
        mt.channel_num = value;
        break;
    case Key::McRegion:
    {
        mc.meshcore_region_preset = value;
        const auto* preset = chat::meshcore::findRegionPresetById(mc.meshcore_region_preset);
        if (preset)
        {
            mc.meshcore_freq_mhz = preset->freq_mhz;
            mc.meshcore_bw_khz = preset->bw_khz;
            mc.meshcore_sf = preset->sf;
            mc.meshcore_cr = preset->cr;
            mc.tx_power = preset->tx_power_dbm;
        }
        break;
    }
    case Key::McFrequency:
        mc.meshcore_freq_mhz = value;
        mc.meshcore_region_preset = 0;
        break;
    case Key::McBandwidth:
        mc.meshcore_bw_khz = value;
        mc.meshcore_region_preset = 0;
        break;
    case Key::McSf:
        mc.meshcore_sf = value;
        mc.meshcore_region_preset = 0;
        break;
    case Key::McCr:
        mc.meshcore_cr = value;
        mc.meshcore_region_preset = 0;
        break;
    case Key::McPower:
        mc.tx_power = value;
        if (!direction) mc.meshcore_region_preset = 0;
        break;
    case Key::McDelay:
        mc.meshcore_rx_delay_base = value;
        break;
    case Key::McAirtime:
        mc.meshcore_airtime_factor = value;
        break;
    case Key::McFlood:
        mc.meshcore_flood_max = value;
        break;
    case Key::McSlot:
        mc.meshcore_channel_slot = value;
        mc.syncMeshCoreLegacyChannelMirror();
        break;
    case Key::McSend:
        mc.meshcore_send_profile = static_cast<chat::MeshCorePayloadSendProfile>(static_cast<int>(value));
        break;
    case Key::McForward:
        mc.meshcore_forward_profile = static_cast<chat::MeshCoreForwardProfile>(static_cast<int>(value));
        break;
    case Key::RtBearer:
    {
        auto& rt = config.reticulumConfig();
        rt.reticulum_interface_policy = static_cast<chat::ReticulumInterfacePolicy>(static_cast<int>(value));
        rt.reticulum_lora_enabled = rt.reticulum_interface_policy != chat::ReticulumInterfacePolicy::WifiGatewayOnly;
        rt.reticulum_wifi_gateway_enabled = rt.reticulum_interface_policy != chat::ReticulumInterfacePolicy::LoRaOnly;
        break;
    }
    case Key::RtPower:
        config.reticulumConfig().tx_power = value;
        break;
    case Key::RtBandwidth:
        config.reticulumConfig().bandwidth_khz = value;
        break;
    case Key::RtSf:
        config.reticulumConfig().spread_factor = value;
        break;
    case Key::RtCr:
        config.reticulumConfig().coding_rate = value;
        break;
    case Key::Utilization:
        config.net_channel_util = value;
        break;
    case Key::Offset:
        mt.frequency_offset_mhz = value;
        break;
    case Key::Override:
        if (chat::infra::isReticulumMeshProtocol(config.mesh_protocol))
            config.reticulumConfig().override_frequency_mhz = value;
        else
            mt.override_frequency_mhz = value;
        break;
    case Key::Privacy:
        config.privacy_encrypt_mode = value;
        break;
    default:
        break;
    }
    const auto changes = key == Key::Channel                ? app::AppConfigChangeSet::chatUi()
                         : key == Key::McSlot && !direction ? app::AppConfigChangeSet::channels()
                         : key == Key::Utilization          ? app::AppConfigChangeSet::network()
                         : key == Key::Privacy              ? app::AppConfigChangeSet::privacy()
                                                            : app::AppConfigChangeSet::mesh();
    edit.commit(changes);
    if (key == Key::Channel) facade.applyChatDefaults();
    else if (key == Key::Utilization) facade.applyNetworkLimits();
    else if (key == Key::Privacy) facade.applyPrivacyConfig();
    else
    {
        facade.applyMeshConfig();
        if (key == Key::Region) facade.applyNetworkLimits();
    }
    return ui::UiActionResult::success();
}

} // namespace ui::presentation_sources
