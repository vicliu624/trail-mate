#include "platform/ui/wifi_profile_catalog.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace profiles = platform::ui::wifi::profile_catalog;
using platform::ui::wifi::Config;
int main()
{
    Config entries[10]{};
    std::size_t count = 0;
    Config incoming;
    incoming.enabled = false;
    for (int i = 0; i < 10; ++i)
    {
        std::snprintf(incoming.ssid, sizeof(incoming.ssid), "profile-%d", i);
        assert(profiles::upsertFront(entries, 10, count, incoming));
    }
    assert(count == 10 && !std::strcmp(entries[0].ssid, "profile-9"));
    std::snprintf(incoming.ssid, sizeof(incoming.ssid), "new-profile");
    assert(profiles::upsertFront(entries, 10, count, incoming));
    assert(count == 10 && !std::strcmp(entries[9].ssid, "profile-1"));
    // Promoting a borrowed array element must not overwrite its identity mid-shift.
    assert(profiles::upsertFront(entries, 10, count, entries[5]));
    assert(!std::strcmp(entries[0].ssid, "profile-5") && entries[0].enabled);
    assert(profiles::validSet(entries, count, 10));
    assert(!profiles::appendUnique(entries, 10, count, incoming));
    incoming.ssid[0] = 0;
    assert(!profiles::upsertFront(entries, 10, count, incoming) && count == 10);
    assert(profiles::validConfig(incoming, false));
    std::memset(incoming.password, 'x', sizeof(incoming.password));
    assert(!profiles::validConfig(incoming, false));
    assert(profiles::replace(entries, 10, count, nullptr, 0) && count == 0);
    assert(entries[0].ssid[0] == 0 && entries[9].ssid[0] == 0);
    incoming = {};
    std::snprintf(incoming.ssid, sizeof(incoming.ssid), "one");
    assert(profiles::appendUnique(entries, 10, count, incoming));
    assert(!profiles::appendUnique(entries, 10, count, incoming) && count == 1);
    entries[1] = entries[0];
    assert(!profiles::validSet(entries, 2, 10));
    assert(!profiles::replace(entries, 10, count, entries, 2) && count == 1);
}
