#include "platform/ui/firmware_update_runtime.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace firmware_update_runtime = platform::ui::firmware_update;
using firmware_update_runtime::Phase;
static firmware_update_runtime::Status current;
static int reads, notices, refreshes;
static std::string notice, overlay;
static uint32_t duration_ms;
static bool s_last_firmware_busy;
static struct
{
    char fw_current_version[24], fw_latest_version[24], fw_update_status[96];
} g_settings;

firmware_update_runtime::Status platform::ui::firmware_update::status()
{
    ++reads;
    return current;
}
static void refresh_visible_item_values() { ++refreshes; }
namespace ui::feedback
{
void show_notice(const char* text, uint32_t duration)
{
    ++notices;
    notice = text;
    duration_ms = duration;
}
} // namespace ui::feedback
namespace ui::widgets::foreground_operation
{
enum class Slot
{
    FirmwareUpdate
};
enum class Priority
{
    Critical
};
enum class Policy
{
    Overlay
};
const char* make_snapshot(Slot, Policy, Priority, const char* title, const char*, int) { return title; }
void publish(const char* title) { overlay = title; }
void clear(Slot) { overlay.clear(); }
} // namespace ui::widgets::foreground_operation

#include "firmware_actual.inc"

int main()
{
    load_firmware_fields();
    assert(reads == 1 && !std::strcmp(g_settings.fw_update_status, "OTA unsupported"));
    current.supported = true;
    current.busy = true;
    current.phase = Phase::Downloading;
    sync_firmware_update_ui(false, "failure");
    assert(reads == 2 && refreshes == 1 && overlay == "Downloading update...");
    assert(notices == 1 && notice == "Update task already running" && duration_ms == 3000);
    current.busy = false;
    current.phase = Phase::Error;
    std::strcpy(current.message, "Failed");
    std::strcpy(current.detail, "Offline");
    sync_firmware_update_ui(true);
    assert(reads == 3 && overlay.empty() && notices == 2 && duration_ms == 3800);
    assert(notice == "Failed: Offline" && notice == g_settings.fw_update_status);
    sync_firmware_update_ui(true);
    assert(notices == 2);
    sync_firmware_update_ui(false, "failure");
    assert(notices == 3 && notice == "Failed: Offline" && duration_ms == 3000);
    current.message[0] = 0;
    sync_firmware_update_ui(false, "fallback");
    assert(notices == 4 && notice == "fallback" && reads == refreshes + 1);
}
