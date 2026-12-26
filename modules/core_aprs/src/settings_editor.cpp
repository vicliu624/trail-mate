#include "aprs_runtime/settings_editor.h"
#include "weave/protocol.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <type_traits>

namespace aprs::runtime
{
namespace
{
template <class T>
std::string get(const T& value)
{
    if constexpr (std::is_same_v<T, bool>) return value ? "ON" : "OFF";
    else if constexpr (std::is_enum_v<T>) return std::to_string(static_cast<unsigned>(value));
    else return std::to_string(value);
}
template <std::size_t N>
std::string get(const communication::Text<N>& value)
{
    return {value.bytes.data(), std::min<std::size_t>(value.size, N)};
}
std::string get(const std::array<char, 2>& value) { return {value.data(), value.size()}; }
std::string get(const StationId& value)
{
    std::string text = get(value.callsign);
    if (value.ssid) text += "-" + std::to_string(value.ssid);
    return text;
}
template <class T>
bool set(T& value, std::string_view text)
{
    if constexpr (std::is_enum_v<T>)
    {
        std::underlying_type_t<T> v{};
        if (!set(v, text)) return false;
        value = static_cast<T>(v);
        return true;
    }
    else if constexpr (std::is_same_v<T, bool>)
    {
        if (text == "ON" || text == "1") value = true;
        else if (text == "OFF" || text == "0") value = false;
        else return false;
        return true;
    }
    else
    {
        if (text.empty() || text.size() > 32) return false;
        std::string input(text);
        char* end = nullptr;
        const double number = std::strtod(input.c_str(), &end);
        if (end != input.c_str() + input.size() || !std::isfinite(number) || number < std::numeric_limits<T>::lowest() || number > std::numeric_limits<T>::max()) return false;
        if constexpr (std::is_integral_v<T>)
            if (std::floor(number) != number) return false;
        value = static_cast<T>(number);
        return true;
    }
}
template <std::size_t N>
bool set(communication::Text<N>& value, std::string_view text)
{
    if (text.size() > N) return false;
    value = {};
    value.size = static_cast<std::uint16_t>(text.size());
    std::copy(text.begin(), text.end(), value.bytes.begin());
    return true;
}
bool set(std::array<char, 2>& value, std::string_view text)
{
    if (text.size() != 2) return false;
    std::copy(text.begin(), text.end(), value.begin());
    return true;
}
bool set(StationId& value, std::string_view text)
{
    if (text.empty())
    {
        value = {};
        return true;
    }
    weave::protocol::Address parsed;
    if (!weave::protocol::parse_address(text, parsed)) return false;
    value = {};
    value.callsign.size = parsed.length;
    std::copy_n(parsed.call.data(), parsed.length, value.callsign.bytes.data());
    value.ssid = parsed.ssid;
    return true;
}

#include "settings_catalog.inc"
} // namespace
const SettingField* settingsFields(std::size_t& count)
{
    count = sizeof(fields) / sizeof(fields[0]);
    return fields;
}
const SettingsPage* settingsPages(std::size_t& count)
{
    count = sizeof(pages) / sizeof(pages[0]);
    return pages;
}
bool editField(Settings& draft, std::string_view key, std::string_view value)
{
    for (const auto& field : fields)
        if (field.key && key == field.key && !field.read_only && field.write) return field.write(draft, value);
    return false;
}
} // namespace aprs::runtime
