#include "platform/desktop/device_options.h"
#include "ui/menu/menu_profile.h"
#include "ui/page/page_profile.h"

#include <cassert>
#include <cstring>

const lv_font_t lv_font_montserrat_10{};
const lv_font_t lv_font_montserrat_12{};
const lv_font_t lv_font_montserrat_14{};
const lv_font_t lv_font_montserrat_16{};

lv_coord_t lv_display_get_physical_horizontal_resolution(lv_display_t*) { return 1024; }
lv_coord_t lv_display_get_physical_vertical_resolution(lv_display_t*) { return 576; }
lv_coord_t lv_obj_get_width(lv_obj_t*) { return 1024; }
lv_coord_t lv_obj_get_height(lv_obj_t*) { return 576; }
lv_obj_t* lv_screen_active() { return nullptr; }

int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto options = platform::desktop::loadDeviceOptions(argv[1]);
    assert(options.theme_target == "linux_uconsole");
    assert(options.ux_pack == "t_display_p4_touch");
    assert((options.disabled_apps == std::vector<std::string>{"walkie_talkie", "sstv", "calculator", "music"}));
    assert(options.width == 1024 && options.height == 576);
    assert(options.auto_keyboard && !options.fullscreen);
    assert(options.resize_to_window);
    assert(options.radio.driver == "sx126x");
    assert(options.radio.bus.spi_device == "/dev/spidev1.0");
    assert(options.radio.bus.reset_gpio == 25 && options.radio.bus.busy_gpio == 24);
    assert(options.radio.bus.irq_gpio == 26 && options.radio.bus.power_gpio == 16);
    assert(options.gnss.device == "/dev/ttyS0" && options.gnss.baud == 9600);
    assert(options.gnss.power.line == 27 && !options.gnss.modem_lines);
    const auto& menu = ui::menu_profile::current();
    assert(std::strcmp(menu.name, "t_display_p4") == 0);
    assert(menu.variant == ui::menu_profile::LayoutVariant::LargeTouchGrid);
    assert(menu.card_width == 140 && menu.card_height == 112);
    assert(menu.max_columns == 0 && !menu.show_top_bar);
    assert(menu.directional_key_nav && menu.input_mode == ui::menu_profile::InputMode::Hybrid);
    assert(menu.wrap_grid && menu.vertical_scroll);
    const auto& page = ui::page_profile::current();
    assert(std::strcmp(page.name, "uconsole-desktop") == 0);
    assert(!page.large_touch_hitbox && !page.compact_touch_keyboard);
    assert(page.variant == ui::page_profile::LayoutVariant::HybridCompact);
    assert(page.control_button_height == 26 && page.filter_button_height == 26);
    assert(page.list_item_height == 30 && page.list_panel_pad_row == 3);
    assert(page.body_font == &lv_font_montserrat_14);
    assert(page.ime_keyboard_height == 0 && page.icon_picker_button_size == 36);
    return 0;
}
