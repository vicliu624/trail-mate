// The top-level portrait catalog dispatches to the shared settings shell.
#include "parity.h"
#include "settings_page_components.cpp"
#include "sys/clock.h"
#include "ui/screens/settings/settings_page_shell.h"
#include <cassert>

void preview_bind_app();
lv_group_t* app_g = nullptr;
lv_group_t* menu_g = nullptr;
lv_obj_t* main_screen = nullptr;
void ui_request_exit_to_menu() { assert(false); }
void set_default_group(lv_group_t* group) { lv_group_set_default(group); }

int main()
{
    using namespace settings::ui;
    using namespace settings::ui::components;
    parity::display(240, 320);
    sys::set_epoch_seconds_provider([]() -> uint32_t
                                    { return 1768500000; });
    sys::set_millis_provider([]() -> uint32_t
                             { return lv_tick_get(); });
    preview_bind_app();
    app_g = lv_group_create();
    main_screen = lv_screen_active();
    shell::enter(nullptr, main_screen);
    assert(g_state.root);
    static const char* labels[] = {"profile", "mesh", "radio", "wifi", "reticulum", "location", "device", "maintenance"};
    assert(g_state.filter_count <= std::size(labels));
    for (size_t i = 0; i < g_state.filter_count; ++i)
    {
        if (!activate_filter_button(g_state.filter_buttons[i])) continue;
        parity::frame(i == 7 ? "Maintenance" : "MonoSettings", labels[i]);
        if (g_state.item_count)
        {
            auto* last = g_state.item_widgets[g_state.item_count - 1].btn;
            lv_obj_scroll_to_view(last, LV_ANIM_OFF);
            parity::frame("MonoSettings", (std::string(labels[i]) + "-end").c_str());
        }
    }

    auto inspect = [](const char* route, const char* state)
    {
        assert(g_state.modal_root);
        parity::frame(route, state);
        modal_close(false);
        lv_tick_inc(50);
        lv_timer_handler();
    };
    static ItemWidget row{};
    activate_filter_button(g_state.filter_buttons[0]);
    open_option_modal(kCategories[0].items[2], row);
    inspect("SettingsDetail", "profile-choice");
    open_text_modal(kCategories[0].items[0], row);
    inspect("SettingsEditor", "name");
    activate_filter_button(g_state.filter_buttons[3]);
    auto& wifi = kCategories[3];
    static const SettingOption networks[] = {{"Ridge shelter", 0}, {"Lake camp", 1}};
    auto selected = wifi.items[3];
    selected.options = networks;
    selected.option_count = std::size(networks);
    open_option_modal(selected, row);
    inspect("WifiScan", "networks");
    open_text_modal(wifi.items[4], row);
    inspect("WifiConnect", "ssid");
    open_text_modal(wifi.items[5], row);
    inspect("Secret", "wifi-password");
    activate_filter_button(g_state.filter_buttons[7]);
    open_factory_reset_modal();
    inspect("Maintenance", "factory-reset");
    shell::exit(nullptr, main_screen);
    lv_deinit();
}
