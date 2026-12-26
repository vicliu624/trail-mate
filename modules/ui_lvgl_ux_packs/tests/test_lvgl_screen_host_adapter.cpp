#include "ui_lvgl_ux_packs/runtime/lvgl_screen_host_adapter.h"

#include <cassert>
#include <cstring>

int main()
{
    ui_lvgl_ux::LvglScreenHostAdapter adapter;
    ui_lvgl_ux::LvglScreenHostEntry entry;

    ui::screen::ScreenBindingRegistry bindings;
    assert(bindings.add({ui::menu::MenuScreenId::Chat, "custom-chat", true}));
    assert(bindings.add({ui::menu::MenuScreenId::Settings, "settings", true}));
    assert(adapter.resolve(ui::menu::MenuScreenId::Chat, bindings, entry));
    assert(entry.available);
    assert(entry.screen_id == ui::menu::MenuScreenId::Chat);
    assert(std::strcmp(entry.binding_id, "custom-chat") == 0);

    assert(adapter.resolve(ui::menu::MenuScreenId::Settings, bindings, entry));
    assert(entry.available);
    assert(std::strcmp(entry.binding_id, "settings") == 0);
    return 0;
}
