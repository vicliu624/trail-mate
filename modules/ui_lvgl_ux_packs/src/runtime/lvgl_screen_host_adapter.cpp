#include "ui_lvgl_ux_packs/runtime/lvgl_screen_host_adapter.h"

namespace ui_lvgl_ux
{
namespace
{

void clearEntry(LvglScreenHostEntry& out)
{
    out.screen_id = ui::menu::MenuScreenId::Dashboard;
    out.binding_id = nullptr;
    out.available = false;
}

} // namespace

bool LvglScreenHostAdapter::resolve(ui::menu::MenuScreenId screen_id,
                                    const ui::screen::ScreenBindingRegistry& bindings,
                                    LvglScreenHostEntry& out) const
{
    const auto* binding = bindings.find(screen_id);
    if (!binding || !binding->available || !binding->binding_id || !binding->binding_id[0])
    {
        clearEntry(out);
        return false;
    }

    out.screen_id = binding->screen_id;
    out.binding_id = binding->binding_id;
    out.available = binding->available;
    return true;
}

} // namespace ui_lvgl_ux
