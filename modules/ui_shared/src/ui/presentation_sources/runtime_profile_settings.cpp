#include "ui/presentation_sources/runtime_profile_settings.h"

#include "app/app_facades.h"

#include <cstdlib>
#include <cstring>

namespace ui::presentation_sources
{
namespace
{
bool equal(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

bool controlValue(const char* value)
{
    return equal(value, "next") || equal(value, "previous") || equal(value, "toggle");
}

void copy(char* destination, size_t capacity, const char* text)
{
    const size_t length = std::strlen(text);
    const size_t count = length < capacity ? length : capacity - 1;
    std::memcpy(destination, text, count);
    destination[count] = '\0';
}

bool boolean(const char* text, bool current, bool& out)
{
    if (equal(text, "toggle")) out = !current;
    else if (equal(text, "1") || equal(text, "true") || equal(text, "TRUE") || equal(text, "on") || equal(text, "ON")) out = true;
    else if (equal(text, "0") || equal(text, "false") || equal(text, "FALSE") || equal(text, "off") || equal(text, "OFF")) out = false;
    else return false;
    return true;
}

enum class Field : uint8_t
{
    Enabled,
    Uplink,
    Downlink,
    Host,
    Port,
    Root,
    User,
    Password,
    Unknown
};
Field mqttField(const char* key)
{
    if (equal(key, "enabled")) return Field::Enabled;
    if (equal(key, "uplink")) return Field::Uplink;
    if (equal(key, "downlink")) return Field::Downlink;
    if (equal(key, "host")) return Field::Host;
    if (equal(key, "port")) return Field::Port;
    if (equal(key, "root")) return Field::Root;
    if (equal(key, "user")) return Field::User;
    if (equal(key, "pass") || equal(key, "password")) return Field::Password;
    return Field::Unknown;
}
} // namespace

ui::UiActionResult applyProfileSetting(app::IAppConfigFacade& facade,
                                       const ui::settings::SettingsPatchView& patch)
{
    const char* key = patch.key.c_str();
    const char* text = patch.value.c_str();
    const bool node = equal(key, "node_name") || equal(key, "chat_user");
    const bool short_name = equal(key, "short_name") || equal(key, "chat_short");
    if (node || short_name)
    {
        // Page commands can clear an override; the existing Mono command vocabulary
        // reserves empty/control values. Both use the same storage/application rule.
        if ((equal(key, "node_name") || equal(key, "short_name")) && (!text[0] || controlValue(text)))
            return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
        auto edit = facade.beginConfigEdit();
        if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
        auto& config = edit.config();
        copy(node ? config.node_name : config.short_name,
             node ? sizeof(config.node_name) : sizeof(config.short_name), text);
        edit.commit(app::AppConfigChangeSet::identity());
        facade.applyUserInfo();
        return ui::UiActionResult::success();
    }

    const bool saved_mt = std::strncmp(key, "mt_mqtt_", 8) == 0;
    const bool saved_mc = std::strncmp(key, "mc_mqtt_", 8) == 0;
    const bool active = std::strncmp(key, "mqtt_", 5) == 0;
    if (!saved_mt && !saved_mc && !active) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    const Field field = mqttField(key + (active ? 5 : 8));
    if (field == Field::Unknown) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    const bool is_text = field >= Field::Host && field != Field::Port;
    if (active && is_text && (!text[0] || controlValue(text)))
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    auto edit = facade.beginConfigEdit();
    if (!edit) return ui::UiActionResult::fail(ui::UiActionFailure::NotReady);
    auto& config = edit.config();
    const bool mc = saved_mc || (active && config.mesh_protocol == chat::MeshProtocol::MeshCore);
    auto& mesh = config.meshcore_config;
    if (field <= Field::Downlink)
    {
        bool& target = field == Field::Enabled  ? (mc ? mesh.meshcore_mqtt_enabled : config.meshtastic_mqtt_enabled)
                       : field == Field::Uplink ? (mc ? mesh.meshcore_mqtt_uplink_enabled : config.meshtastic_mqtt_uplink_enabled)
                                                : (mc ? mesh.meshcore_mqtt_downlink_enabled : config.meshtastic_mqtt_downlink_enabled);
        bool value = false;
        if (!boolean(text, target, value)) return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
        target = value;
    }
    else if (field == Field::Port)
    {
        uint16_t& target = mc ? mesh.meshcore_mqtt_port : config.meshtastic_mqtt_port;
        if (active && (equal(text, "next") || equal(text, "previous")))
        {
            constexpr uint16_t values[] = {1883, 8883, 9001, 1884};
            size_t index = 0;
            while (index < 4 && values[index] != target) ++index;
            if (index == 4) index = 0;
            index = equal(text, "next") ? (index + 1) % 4 : (index == 0 ? 3 : index - 1);
            target = values[index];
        }
        else
        {
            char* end = nullptr;
            const long number = std::strtol(text, &end, 10);
            if (end == text || !end || *end || number < 1 || number > 65535)
                return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
            target = static_cast<uint16_t>(number);
        }
    }
    else
    {
        char* destination = nullptr;
        size_t capacity = 0;
        switch (field)
        {
        case Field::Host:
            destination = mc ? mesh.meshcore_mqtt_host : config.meshtastic_mqtt_host;
            capacity = mc ? sizeof(mesh.meshcore_mqtt_host) : sizeof(config.meshtastic_mqtt_host);
            break;
        case Field::Root:
            destination = mc ? mesh.meshcore_mqtt_root : config.meshtastic_mqtt_root;
            capacity = mc ? sizeof(mesh.meshcore_mqtt_root) : sizeof(config.meshtastic_mqtt_root);
            if (!text[0]) text = mc ? app::AppConfig::kDefaultMeshCoreMqttRoot : app::AppConfig::kDefaultMeshtasticMqttRoot;
            break;
        case Field::User:
            destination = mc ? mesh.meshcore_mqtt_username : config.meshtastic_mqtt_username;
            capacity = mc ? sizeof(mesh.meshcore_mqtt_username) : sizeof(config.meshtastic_mqtt_username);
            break;
        case Field::Password:
            destination = mc ? mesh.meshcore_mqtt_password : config.meshtastic_mqtt_password;
            capacity = mc ? sizeof(mesh.meshcore_mqtt_password) : sizeof(config.meshtastic_mqtt_password);
            break;
        default:
            break;
        }
        copy(destination, capacity, text);
    }
    edit.commit(app::AppConfigChangeSet::mesh());
    // Explicit profile edits retain the page's save-only behavior; active commands
    // retain the Mono page's immediate application. No second mutation path exists.
    if (active) facade.applyMeshConfig();
    return ui::UiActionResult::success();
}

} // namespace ui::presentation_sources
