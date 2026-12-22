#include "screen_app_internal.h"

#include "ui/mono/screens/screen_240x320/runtime_feature_port.h"

namespace ui::mono::screens::screen_240x320::detail
{
namespace
{

::ui::mono::screens::screen_240x320::UsbStorageView s_usb_storage_view;

} // namespace

void render_usb_storage()
{
    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    s_usb_storage_view = {};
    if (port != nullptr)
    {
        port->readUsbStorage(s_usb_storage_view);
    }

#if TRAIL_MATE_PHONE_UI
    const auto& disk = s_usb_storage_view;
    set_text(s_state.subtitle, !disk.supported ? "Offline" : disk.stop_requested ? "Stopping"
                                                         : disk.active           ? "Sharing"
                                                                                 : "Idle");
    set_action(0, disk.active ? "STOP" : "SHARE", Action::ToggleUsb);
    set_action_visible(0, disk.supported && !disk.stop_requested);
    clear_lines_from(0);
    set_section(0, "SD card");
    set_multiline(1, 3, !disk.supported ? "USB storage unavailable" : disk.stop_requested ? "Waiting for sharing to stop."
                                                                  : disk.active           ? "Eject the disk on your computer before stopping."
                                                                                          : "Connect a USB cable and select Share to browse files on your computer.");
    if (disk.message[0])
    {
        set_section(5, "Status");
        set_multiline(6, 4, disk.message);
    }
}

void add_usb_storage_actions()
{
    add_action("SHARE", Action::ToggleUsb, kMargin, kActionTop, 112);
    add_action("REFRESH", Action::Refresh, 126, kActionTop, 106);
#else
    set_linef(0, "USB STORAGE %s", s_usb_storage_view.supported ? "READY" : "UNAVAILABLE");
    set_linef(1, "MASS STORAGE %s", s_usb_storage_view.active ? "ACTIVE" : "OFF");
    set_linef(2, "STOP REQUEST %s", s_usb_storage_view.stop_requested ? "YES" : "NO");
    set_linef(3, "STATUS %s",
              s_usb_storage_view.message[0] != '\0' ? s_usb_storage_view.message : "--");
    set_line(4, s_state.notice[0] != '\0' ? s_state.notice : "START / STOP USB DISK");
    clear_lines_from(5);
}

void add_usb_storage_actions()
{
    add_action("START/STOP", Action::ToggleUsb, kMargin, kActionTop, 112);
#endif
}

bool handle_usb_storage_action(Action action)
{
    if (action != Action::ToggleUsb)
    {
        return false;
    }

    ::ui::mono::screens::screen_240x320::RuntimeFeaturePort* const port =
        ::ui::mono::screens::screen_240x320::runtimeFeaturePort();
    if (port == nullptr)
    {
#if TRAIL_MATE_PHONE_UI
        set_notice("USB storage unavailable");
#else
        set_notice("USB STORAGE UNAVAILABLE");
#endif
        return true;
    }
    port->readUsbStorage(s_usb_storage_view);
    if (!s_usb_storage_view.supported)
    {
#if TRAIL_MATE_PHONE_UI
        set_notice("USB storage unavailable");
    }
    else if (s_usb_storage_view.active)
    {
        port->stopUsbStorage();
        set_notice("Stopping file sharing");
    }
    else
    {
        set_notice(port->startUsbStorage() ? "Sharing started" : "Could not share SD card");
#else
        set_notice("USB STORAGE UNAVAILABLE");
    }
    else if (s_usb_storage_view.active)
    {
        port->stopUsbStorage();
        set_notice("USB STORAGE STOP REQUESTED");
    }
    else
    {
        set_notice(port->startUsbStorage() ? "USB STORAGE STARTED"
                                           : "USB STORAGE START FAILED");
#endif
    }
    return true;
}

} // namespace ui::mono::screens::screen_240x320::detail
