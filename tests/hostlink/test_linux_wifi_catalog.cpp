#include "platform/linux/runtime_paths.h"
#include "platform/ui/settings_store.h"
#include "platform/ui/wifi_runtime.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sqlite3.h>
#include <sys/wait.h>
#include <unistd.h>

namespace wifi = platform::ui::wifi;
namespace store = platform::ui::settings_store;
wifi::Config profile(unsigned index)
{
    wifi::Config value;
    value.enabled = true;
    std::snprintf(value.ssid, sizeof(value.ssid), "Network-%u", index);
    std::snprintf(value.password, sizeof(value.password), "password-%u", index);
    return value;
}
struct Snapshot
{
    std::array<wifi::Config, wifi::kMaxSavedProfileCount> profiles{};
    bool enabled = false;
    size_t count = 0;
    Snapshot() { assert(wifi::read_saved_profiles_into(&enabled, &count, profiles.data(), profiles.size())); }
};
int main(int argc, char** argv)
{
    if (argc == 3)
    {
        assert(setenv("TRAIL_MATE_SETTINGS_ROOT", argv[2], 1) == 0);
        const Snapshot restored;
        assert(restored.enabled && restored.count == 10);
        assert(!std::strcmp(restored.profiles[0].ssid, "Network-11"));
        return 0;
    }
    char pattern[] = "/tmp/trailmate-wifi-catalog-XXXXXX";
    const auto* temporary = mkdtemp(pattern);
    assert(temporary && setenv("TRAIL_MATE_SETTINGS_ROOT", temporary, 1) == 0);
    assert(store::put_string("settings", "wifi_ssid", "Legacy"));
    assert(store::put_string("settings", "wifi_password", "legacy-password"));
    assert(Snapshot{}.count == 1);
    for (unsigned i = 0; i < 11; ++i) assert(wifi::save_config(profile(i)));
    auto state = Snapshot{};
    assert(state.count == 10 && state.enabled);
    for (unsigned i = 0; i < state.count; ++i) assert(!std::strcmp(state.profiles[i].ssid, profile(10 - i).ssid));
    assert(wifi::save_config(profile(5)));
    state = Snapshot{};
    assert(state.count == 10 && !std::strcmp(state.profiles[0].ssid, "Network-5") && !std::strcmp(state.profiles[1].ssid, "Network-10"));
    auto malformed = profile(50);
    std::memset(malformed.password, 'x', sizeof(malformed.password));
    assert(!wifi::save_config(malformed));
    auto duplicate = state.profiles;
    duplicate[1] = duplicate[0];
    assert(!wifi::replace_saved_profiles(true, duplicate.data(), duplicate.size()));
    sqlite3* db = nullptr;
    assert(sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TRIGGER reject_wifi BEFORE INSERT ON settings WHEN NEW.key='wifi_password_1' BEGIN SELECT RAISE(ABORT,'injected'); END;", nullptr, nullptr, nullptr) == SQLITE_OK);
    assert(!wifi::save_config(profile(11)));
    const Snapshot rolled_back;
    assert(rolled_back.count == state.count && rolled_back.enabled == state.enabled);
    for (size_t i = 0; i < state.count; ++i)
    {
        assert(!std::strcmp(state.profiles[i].ssid, rolled_back.profiles[i].ssid));
        assert(!std::strcmp(state.profiles[i].password, rolled_back.profiles[i].password));
    }
    wifi::Config primary;
    assert(wifi::load_config(primary) && !std::strcmp(primary.ssid, "Network-5"));
    assert(sqlite3_exec(db, "DROP TRIGGER reject_wifi;", nullptr, nullptr, nullptr) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(wifi::save_config(profile(11)));
    const auto verifier = fork();
    assert(verifier >= 0);
    if (!verifier)
    {
        execl("/proc/self/exe", argv[0], "--verify", temporary, nullptr);
        _exit(127);
    }
    int status = 0;
    assert(waitpid(verifier, &status, 0) == verifier && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(wifi::replace_saved_profiles(false, nullptr, 0));
    const Snapshot empty;
    assert(empty.count == 0 && !empty.enabled);
    assert(wifi::load_config(primary) && !primary.ssid[0]);
    std::filesystem::remove_all(temporary);
}
