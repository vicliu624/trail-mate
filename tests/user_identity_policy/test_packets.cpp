#include "chat/infra/lxmf/lxmf_announce_defaults.h"
#include "chat/linux_reticulum_announce.h"
#include "chat/runtime/user_identity_policy.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

int main()
{
    const auto path = std::filesystem::temp_directory_path() / ("trailmate-name-wire-" + std::to_string(getpid()));
    std::filesystem::create_directory(path);
    // Announcements persist a per-destination clock alongside user settings.
    // Keep the real Linux store inside this isolated fixture.
    assert(setenv("TRAIL_MATE_SETTINGS_ROOT", path.c_str(), 1) == 0);
    assert(setenv("TRAIL_MATE_CACHE_ROOT", path.c_str(), 1) == 0);
    {
        platform::linux_runtime::LinuxReticulumIdentity identity(path / "identity.sqlite3");
        assert(identity.begin());
        trailmate::linux_app::LinuxReticulumAnnounce announce(identity);
        for (const auto* raw : {"", "Cardputer Zero", "Anonymous Peer", "TM-BEEF", "伙伴🙂"})
        {
            char visible[32]{}, short_name[16]{};
            chat::runtime::resolveDeviceUserInfo(0x1234beef, raw, "", visible, sizeof(visible), short_name, sizeof(short_name));
            assert(std::string(visible) == (raw[0] ? raw : "TM-BEEF"));
            const auto selected = chat::runtime::userInfoForProtocol(chat::MeshProtocol::Reticulum, raw, "", visible, short_name);
            const auto* label = chat::lxmf::announceDisplayName(selected.long_name, selected.short_name);
            for (auto aspect : {trailmate::linux_app::LinuxReticulumAnnounce::Aspect::Delivery,
                                trailmate::linux_app::LinuxReticulumAnnounce::Aspect::Telephony})
            {
                assert(announce.build(aspect, label, 1794500000));
                std::printf("WIRE ");
                for (size_t index = 0; index < announce.size(); ++index) std::printf("%02x", announce.data()[index]);
                std::printf("\n");
            }
        }
    }
    std::filesystem::remove_all(path);
}
