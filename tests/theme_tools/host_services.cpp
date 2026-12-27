// Host-only substitutes for optional hardware services not provided by the simulator.
#include "platform/ui/map_search_runtime.h"
#include "platform/ui/navigation_runtime.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/wifi_runtime.h"
namespace platform::ui::settings_store
{
BlobReadResult read_blob_into(const char*, const char*, void*, size_t, size_t* n)
{
    if (n) *n = 0;
    return BlobReadResult::Missing;
}
bool put_blob(const char*, const char*, const void*, size_t) { return false; }
} // namespace platform::ui::settings_store
namespace platform::ui::wifi
{
bool set_user_enabled(bool) { return false; }
} // namespace platform::ui::wifi
namespace platform::ui::navigation
{
bool supported() { return false; }
bool submit(const Request&) { return false; }
bool poll(Snapshot&) { return false; }
bool save() { return false; }
void cancel() {}
bool list(std::vector<std::string>&, size_t) { return false; }
const char* directory() { return "/routes/navigation"; }
} // namespace platform::ui::navigation
namespace platform::ui::map_search
{
bool submit(const char*, double, double) { return false; }
bool poll(Snapshot&, Result*, size_t) { return false; }
void cancel() {}
uint32_t submitRegion(double, double) { return 0; }
bool pollRegion(uint32_t, RegionResult&) { return false; }
} // namespace platform::ui::map_search

#include "platform/ui/wireless_companion_runtime.h"
#include <cassert>

namespace platform::ui::wireless_companion
{
bool is_supported() { return true; }
Status status() { return {}; }
bool enter_download_mode()
{
    assert(false && "layout must not perform the action");
    return false;
}
} // namespace platform::ui::wireless_companion
