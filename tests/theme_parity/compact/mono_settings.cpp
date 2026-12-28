// Walk the production option list without applying values or saving settings.
#include "parity.h"
#include "settings_page.cpp"
#include <cassert>
#include <string>

void settings_cases()
{
    using namespace ui::mono::screens::screen_240x320::detail;
    auto& state = *s_settings_page_state_storage;
    using View = SettingsPageState::Route;
    using Control = ui::settings::SettingControlKind;
    static const char* groups[]{"profile", "mesh", "radio", "wifi", "location", "device", "maintenance"};
    static_assert(sizeof(groups) / sizeof(groups[0]) == kFilterCount);
    for (size_t group = 0; group < kFilterCount; ++group)
    {
        state.selected_filter = static_cast<SettingsFilter>(group);
        state.route = View::OptionList;
        state.selected_option = 0;
        refresh_page();
        parity::frame(state.selected_filter == SettingsFilter::Maintenance ? "Maintenance" : "MonoSettings", groups[group]);
        for (size_t i = 0; i < state.filtered_option_count; ++i)
        {
            state.selected_option = i;
            state.route = View::OptionDetail;
            refresh_page();
            auto* option = selected_option();
            assert(option);
            const std::string name = std::string(groups[group]) + "-" + std::to_string(i);
            const auto wifi = is_wifi_option(option);
            const bool scan = wifi && (wifi_key_equals(*option, "wifi_scan") || wifi_key_equals(*option, "wifi_network"));
            const bool connect = wifi && (wifi_key_equals(*option, "wifi_ssid") || wifi_key_equals(*option, "wifi_connect"));
            parity::frame(scan ? "WifiScan" : connect ? "WifiConnect"
                                                      : "SettingsDetail",
                          name.c_str());
            if (option->enabled && option->control == Control::Text)
            {
                assert(handle_settings_action(Action::SettingsOpen));
                if (state.route != View::TextEdit) continue;
                refresh_page();
                parity::frame(is_secret(*option) ? "Secret" : connect ? "WifiConnect"
                                                                      : "SettingsEditor",
                              (name + "-edit").c_str());
                assert(handle_settings_action(Action::Back));
            }
        }
    }
}
