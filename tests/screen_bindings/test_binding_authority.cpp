#include "product_composition/presentation_bundle.h"
#include "ui_ascii_runtime/ascii_screen_graph_bridge.h"
#include "ui_gtk_runtime/gtk_uconsole_screen_graph_bridge.h"
#include "ui_lvgl_ux_packs/runtime/lvgl_screen_graph_bridge.h"

#include <cassert>
#include <cstring>

using Id = ui::menu::MenuScreenId;

template <typename Bridge>
void verify(Bridge& bridge, const product_composition::PresentationBundle& presentation)
{
    assert(bridge.load(presentation));
    assert(bridge.menuCount() == 1);
    assert(bridge.menuItems()[0].screen_id == Id::Chat);
    const auto& screen = bridge.screenItems()[0];
    assert(screen.screen_id == Id::Chat && screen.available);
    assert(std::strcmp(screen.binding_id, "custom-chat") == 0);
}

int main()
{
    ui::menu::MenuModel menu;
    assert(menu.add({Id::Chat, "Chat", true}));
    assert(menu.add({Id::Map, "Map", true}));
    assert(menu.add({Id::Settings, "Settings", true}));
    assert(menu.add({Id::Team, "Team", false}));
    ui::screen::ScreenBindingRegistry bindings;
    assert(bindings.add({Id::Chat, "custom-chat", true}));
    assert(bindings.add({Id::Map, "custom-map", false}));
    assert(bindings.add({Id::Team, "team", true}));
    // Reject ambiguous registrations, including a duplicate re-enable attempt.
    assert(!bindings.add({Id::Map, "map", true}));
    assert(!bindings.add({Id::Gps, nullptr, true}));
    assert(!bindings.add({Id::Gps, "", true}));
    assert(bindings.size() == 3);
    product_composition::PresentationBundle presentation;
    presentation.ux_menu = &menu;
    presentation.screen_bindings = &bindings;

    ui_lvgl_ux::LvglScreenGraphBridge lvgl;
    trailmate::uconsole::gtk::GtkUConsoleScreenGraphBridge gtk;
    trailmate::linux_sim::AsciiScreenGraphBridge ascii;
    verify(lvgl, presentation);
    verify(gtk, presentation);
    verify(ascii, presentation);
    assert(lvgl.screenCount() == 1 && gtk.screenBindingCount() == 1 && ascii.screenCount() == 1);

    // Reusing a graph cannot revive unavailable or absent bindings from its old state.
    bindings.clear();
    assert(bindings.add({Id::Chat, "custom-chat", false}));
    assert(!lvgl.load(presentation) && !gtk.load(presentation) && !ascii.load(presentation));
    assert(lvgl.menuCount() == 0 && gtk.menuCount() == 0 && ascii.menuCount() == 0);
    assert(lvgl.screenCount() == 0 && gtk.screenBindingCount() == 0 && ascii.screenCount() == 0);

    ui_lvgl_ux::LvglScreenHostEntry entry;
    assert(!ui_lvgl_ux::LvglScreenHostAdapter{}.resolve(Id::Chat, bindings, entry));
    assert(!entry.available && entry.binding_id == nullptr);
    trailmate::uconsole::GtkScreenDescriptor gtk_entry;
    trailmate::linux_sim::AsciiScreenDescriptor ascii_entry;
    const ui::screen::ScreenRoute invalid;
    assert(!trailmate::uconsole::GtkScreenHostAdapter{}.resolve(invalid, bindings, gtk_entry));
    assert(!trailmate::linux_sim::AsciiScreenHostAdapter{}.resolve(invalid, bindings, ascii_entry));
    assert(!gtk_entry.available && !ascii_entry.available);
}
