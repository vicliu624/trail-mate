#include "ui_ascii_runtime/ascii_screen_host_adapter.h"

namespace trailmate::linux_sim
{
namespace
{

void clearDescriptor(AsciiScreenDescriptor& out)
{
    out.screen_id = ui::menu::MenuScreenId::Dashboard;
    out.binding_id = nullptr;
    out.available = false;
}

} // namespace

bool AsciiScreenHostAdapter::resolve(const ui::screen::ScreenRoute& route,
                                     const ui::screen::ScreenBindingRegistry& bindings,
                                     AsciiScreenDescriptor& out) const
{
    if (!route.valid)
    {
        clearDescriptor(out);
        return false;
    }

    const auto* binding = bindings.find(route.screen_id);
    if (!binding || !binding->available || !binding->binding_id || !binding->binding_id[0])
    {
        clearDescriptor(out);
        return false;
    }

    out.screen_id = binding->screen_id;
    out.binding_id = binding->binding_id;
    out.available = binding->available;
    return true;
}

} // namespace trailmate::linux_sim
