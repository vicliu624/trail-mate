#include "ui/presentation_sources/wifi_settings_commands.h"
#include <cassert>
#include <cstring>

namespace platform::ui::wifi
{
int writes, enables, connects, toggles, disconnects;
bool stored, accepted, known;
bool save_config(const Config&)
{
    ++writes;
    return stored;
}
bool apply_enabled(bool enabled)
{
    ++enables;
    return enabled && accepted;
}
bool connect(const Config* config)
{
    ++connects;
    return config && config->enabled;
}
bool set_user_enabled(bool)
{
    ++toggles;
    return accepted;
}
void disconnect() { ++disconnects; }
bool find_saved_config(const char*, Config& profile)
{
    if (!known) return false;
    std::strcpy(profile.ssid, "known");
    std::strcpy(profile.password, "saved");
    return true;
}
bool scan(ScanResult*, size_t capacity, size_t& count)
{
    count = capacity + !accepted;
    return true;
}
} // namespace platform::ui::wifi

int main()
{
    namespace commands = ui::presentation_sources::wifi_settings;
    using namespace platform::ui::wifi;
    Config config{};
    assert(commands::connect(config) == commands::Result::Rejected && !writes);
    std::strcpy(config.ssid, "new");
    std::strcpy(config.password, "previous");
    assert(!commands::selectProfile("other", false, config) && !config.password[0]);
    assert(!std::strcmp(config.ssid, "other"));
    assert(!commands::setEnabled(true) && toggles == 1 && !writes && !enables);
    assert(commands::connect(config) == commands::Result::SaveFailed && writes == 1 && !enables);
    stored = known = true;
    std::strcpy(config.ssid, "known");
    assert(commands::selectProfile("known", true, config) && !std::strcmp(config.password, "saved") && config.enabled);
    assert(commands::connect(config) == commands::Result::Rejected && enables == 1 && !connects);
    ScanResult entries[2]{};
    size_t count = 42;
    assert(!commands::scan(entries, 2, count) && !count);
    accepted = true;
    assert(commands::scan(entries, 2, count) && count == 2);
    assert(commands::connect(config) == commands::Result::Applied);
    assert(writes == 3 && enables == 2 && connects == 1);
    commands::disconnect();
    assert(disconnects == 1);
    assert(commands::setEnabled(false) && toggles == 2 && writes == 3);
}
