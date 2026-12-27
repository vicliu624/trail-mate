#include "../../../modules/ui_shared/src/ui/screens/settings/settings_page_components.cpp"
#include <cassert>

// Borrow real labels and routing IDs, never the storage of a live setting.
void field_fixture(int route)
{
    using namespace settings::ui;
    using namespace settings::ui::components;
    static ItemWidget row;
    static char sample[33];
    static SettingItem item;
    item = route == 59 ? kCategories[0].items[0] : kWifiItems[route == 41 ? 5 : 4];
    assert(item.mask_text == (route == 41));
    // Retain Wi-Fi routing while keeping persistence and identity broadcasts
    // disconnected from the synthetic Save exercise.
    item.id = route == 59 ? SettingId::Unknown : item_id(item);
    item.pref_key = nullptr;
    std::strcpy(sample, route == 41 ? "xxxxxxxx" : "Moss Ridge");
    item.text_value = sample;
    item.text_max = route == 59 ? 12 : sizeof(sample);
    open_text_modal(item, row);
}

// Navigation uses the real options and selection callback. No backing
// Wi-Fi scan exists, so a synthetic selection cannot load or save a profile.
void settings_choices_fixture(int route)
{
    using namespace settings::ui;
    using namespace settings::ui::components;
    static ItemWidget row;
    if (route == 58)
    {
        g_settings.gps_init_baud = 38400;
        open_option_modal(kLocationItems[1], row);
    }
    else if (route == 60)
    {
        static const SettingOption networks[] = {
            {"Ridge shelter (-43 dBm, lock)", 0},
            {"Lake camp (-52 dBm)", 1},
            {"Upper station (-54 dBm, lock)", 2},
            {"North gate (-60 dBm)", 3},
            {"Summit lodge (-64 dBm, lock)", 4},
            {"Mountain observatory research 02 (-75 dBm, lock)", 5},
        };
        static SettingItem item = kWifiItems[3];
        assert(!kWifiNetworkOptionCount);
        item.options = networks;
        item.option_count = sizeof(networks) / sizeof(networks[0]);
        g_settings.wifi_network_index = 2;
        open_option_modal(item, row);
    }
    else
    {
        assert(route == 0);
        open_gps_diagnostics_modal();
    }
}

void settings_fixture(int route)
{
    using namespace settings::ui;
    using namespace settings::ui::components;
    static ItemWidget row;
    auto& profile = kCategories[0];
    auto& wifi = kCategories[3];
    switch (route)
    {
    case 41:
        open_text_modal(wifi.items[5], row);
        break;
    case 58:
        open_option_modal(profile.items[2], row);
        break;
    case 59:
        open_text_modal(profile.items[0], row);
        break;
    case 60:
    {
        static const SettingOption options[] = {{"Ridge shelter", 0}, {"Lake camp", 1}};
        static SettingItem item = wifi.items[3];
        item.options = options;
        item.option_count = 2;
        open_option_modal(item, row);
        break;
    }
    case 61:
        open_text_modal(wifi.items[4], row);
        break;
    case 62:
        g_state.current_category = 7;
        build_item_list();
        break;
    case 63:
        open_factory_reset_modal();
        break;
    case 79:
        for (size_t i = 0; i < g_state.filter_count; ++i)
        {
            if (!activate_filter_button(g_state.filter_buttons[i])) continue;
            for (size_t j = 0; j < g_state.item_count; ++j)
            {
                const auto& action = g_state.item_widgets[j];
                if (!action.def->pref_key || std::strcmp(action.def->pref_key, "c6_enter_download")) continue;
                lv_obj_scroll_to_view(action.btn, LV_ANIM_OFF);
                return;
            }
        }
        assert(false && "Missing C6 status");
    }
}
