#pragma once
#include "radio_aprs/aprs_settings.h"
#include <string>
#include <string_view>

namespace aprs::runtime
{
struct SettingField
{
    const char* page;
    const char* label;
    const char* key;
    const char* kind;
    const char* target;
    const char* options; // Newline-separated display labels; numeric enum indices.
    bool read_only;
    std::string (*read)(const Settings&);
    bool (*write)(Settings&, std::string_view);
};
struct SettingsPage
{
    const char* id;
    const char* title;
    const char* parent;
};
const SettingField* settingsFields(std::size_t& count);
const SettingsPage* settingsPages(std::size_t& count);
// Makes an isolated draft. The service still performs full cross-field validation
// and durable compare/exchange before the UI may publish it as saved.
bool editField(Settings& draft, std::string_view key, std::string_view value);
} // namespace aprs::runtime
