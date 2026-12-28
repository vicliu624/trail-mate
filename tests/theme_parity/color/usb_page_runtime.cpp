#include "platform/ui/usb_support_runtime.h"
#include <cassert>

// Isolate this translation unit from storage. Mirror preview_sensors' normal
// messages and inject platform responses through the real 250 ms poll.
namespace platform::ui::usb_fixture
{
using usb_support::is_supported;
using usb_support::Status;
static Status status{};
static int starts = 0;
static int stops = 0;

bool start()
{
    ++starts;
    status = {true, false, "USB Active"};
    return true;
}

void stop()
{
    ++stops;
    status = {false, false, "USB Idle"};
}

Status get_status()
{
    return status;
}
} // namespace platform::ui::usb_fixture

#define usb_support usb_fixture
#include "../../../modules/ui_shared/src/ui/screens/usb/usb_page_runtime.cpp"
#undef usb_support

lv_obj_t* usb_input_control(int index)
{
    assert(s_root && s_content && s_status_label && !s_exit_started);
    assert(lv_obj_get_child_count(s_content) == 2);
    assert(platform::ui::usb_fixture::starts == 1 && !platform::ui::usb_fixture::stops);
    return index == 2 ? s_top_bar.back_btn : lv_obj_get_child(s_content, index);
}

void usb_input_update(int step)
{
    using namespace platform::ui::usb_fixture;
    if (step == 0)
    {
        // Native begin_exit and teardown both perform an idempotent stop.
        assert(!s_root && !s_status_timer && !s_exit_timer && !s_start_timer);
        assert(!status.active && starts == 1 && stops == 2);
        return;
    }
    assert(s_status_timer && starts == 1 && stops == 0);
    if (step == 1)
        status = {true, false, "Waiting for host..."};
    else if (step == 2)
        status = {false, false, "SD busy"};
    else if (step == 3)
        status = {true, false, "USB host connected"};
    else
        status.stop_requested = true;
}
