#include "chat/infra/lxmf/lxmf_announce_defaults.h"
#include "chat/runtime/user_identity_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

struct RawConfig
{
    char node_name[32]{};
    char short_name[16]{};
    chat::MeshProtocol mesh_protocol = chat::MeshProtocol::Reticulum;
    bool ble_enabled = false;
    unsigned unrelated_setting = 0;
};
struct Adapter
{
    std::string long_name, short_name;
    void setUserInfo(const char* name, const char* short_value)
    {
        long_name = name;
        short_name = short_value;
    }
    void updateNodeInfo(chat::NodeId, const char* short_value, const char* name,
                        float, float, uint32_t, uint8_t) { setUserInfo(name, short_value); }
    template <class Update>
    void applyNodeUpdate(chat::NodeId, const Update& update)
    {
        assert(update.has_is_ignored && update.is_ignored);
    }
};
namespace chat::contacts
{
struct NodeUpdate
{
    bool has_is_ignored = false, is_ignored = false;
};
} // namespace chat::contacts
namespace sys
{
inline uint32_t epoch_seconds_now() { return 1794500000; }
} // namespace sys
namespace chat::infra
{
inline chat::MeshProtocol normalizeMeshProtocol(chat::MeshProtocol protocol) { return protocol; }
} // namespace chat::infra
namespace trailmate::linux_app
{
struct LinuxAppServices
{
    RawConfig config_;
    struct
    {
        bool ble_supported = false;
    } options_;
    struct
    {
        Adapter mesh_adapter, contact_service;
        struct
        {
            void setActiveProtocol(chat::MeshProtocol) {}
        } chat_service;
    } implementation;
    void seedDefaultIdentity();
    void syncLocalIdentity();
    void applyChatDefaults() {}
    void ensureServicesReady() {}
    auto& impl() { return implementation; }
    const RawConfig& getConfig() const { return config_; }
    chat::NodeId getSelfNodeId() const { return 0x1234beef; }
};
} // namespace trailmate::linux_app
#include "linux-services.inc"

namespace trailmate::cardputer_zero::linux_ui
{
struct MinimalLinuxAppFacade
{
    trailmate::linux_app::LinuxAppServices& services_;
    void getEffectiveUserInfo(char*, std::size_t, char*, std::size_t) const;
};
} // namespace trailmate::cardputer_zero::linux_ui
#include "linux-facade.inc"

namespace app
{
struct AppContext
{
    RawConfig config_;
    Adapter adapter;
    Adapter* mesh_router_ = &adapter;
    chat::NodeId getSelfNodeId() const { return 0x1234beef; }
    void getEffectiveUserInfo(char*, size_t, char*, size_t) const;
    void applyUserInfo();
};
} // namespace app
#include "esp-context.inc"

template <class Facade>
std::string visibleName(const Facade& facade)
{
    char name[32]{}, short_name[16]{};
    facade.getEffectiveUserInfo(name, sizeof(name), short_name, sizeof(short_name));
    return name;
}
std::string announcementName(const Adapter& adapter)
{
    return chat::lxmf::announceDisplayName(adapter.long_name.c_str(), adapter.short_name.c_str());
}

int main()
{
    using Services = trailmate::linux_app::LinuxAppServices;
    using Facade = trailmate::cardputer_zero::linux_ui::MinimalLinuxAppFacade;
    unsigned cases = 0;
    const auto passed = [&](const char* name)
    { std::printf("PASS %s\n", name); ++cases; };

    Services linux;
    Facade facade{linux};
    linux.seedDefaultIdentity();
    linux.syncLocalIdentity();
    assert(visibleName(facade) == "TM-BEEF");
    assert(linux.config_.node_name[0] == 0 && linux.config_.short_name[0] == 0);
    assert(announcementName(linux.implementation.mesh_adapter) == "Anonymous Peer");
    assert(linux.implementation.contact_service.long_name == "TM-BEEF");
    passed("Linux fresh raw names empty; UI/contact TM; RNS Anonymous Peer");

    app::AppContext esp;
    esp.applyUserInfo();
    assert(visibleName(esp) == "TM-BEEF");
    assert(announcementName(esp.adapter) == "Anonymous Peer");
    assert(esp.config_.node_name[0] == 0 && esp.config_.short_name[0] == 0);
    passed("ESP actual getter/apply keep device and RNS names separate");

    for (auto protocol : {chat::MeshProtocol::Meshtastic, chat::MeshProtocol::MeshCore})
    {
        linux.config_.mesh_protocol = protocol;
        linux.syncLocalIdentity();
        esp.config_.mesh_protocol = protocol;
        esp.applyUserInfo();
        assert(linux.implementation.mesh_adapter.long_name == "TM-BEEF");
        assert(esp.adapter.long_name == "TM-BEEF");
        assert(esp.adapter.short_name == "BEEF");
    }
    passed("Non-RNS adapters receive derived device names");

    linux.config_.unrelated_setting = 17;
    const auto saved = linux.config_;
    Services restarted;
    restarted.config_ = saved;
    restarted.config_.mesh_protocol = chat::MeshProtocol::Reticulum;
    restarted.seedDefaultIdentity();
    restarted.syncLocalIdentity();
    assert(visibleName(Facade{restarted}) == "TM-BEEF");
    assert(restarted.config_.node_name[0] == 0 && restarted.config_.short_name[0] == 0);
    assert(restarted.config_.unrelated_setting == 17);
    assert(announcementName(restarted.implementation.mesh_adapter) == "Anonymous Peer");
    passed("Unrelated-config save/reload and protocol switch retain raw-empty provenance");

    for (const auto* explicit_name : {"Cardputer Zero", "Anonymous Peer", "TM-BEEF", u8"伙伴🙂"})
    {
        std::strcpy(restarted.config_.node_name, explicit_name);
        std::strcpy(restarted.config_.short_name, "Own");
        restarted.seedDefaultIdentity();
        restarted.syncLocalIdentity();
        assert(visibleName(Facade{restarted}) == explicit_name);
        assert(announcementName(restarted.implementation.mesh_adapter) == explicit_name);
        esp.config_ = restarted.config_;
        esp.applyUserInfo();
        assert(visibleName(esp) == explicit_name && announcementName(esp.adapter) == explicit_name);
        passed(explicit_name);
    }

    restarted.config_.node_name[0] = 0;
    restarted.config_.short_name[0] = 0;
    restarted.seedDefaultIdentity();
    restarted.syncLocalIdentity();
    assert(visibleName(Facade{restarted}) == "TM-BEEF");
    assert(announcementName(restarted.implementation.mesh_adapter) == "Anonymous Peer");
    passed("Clearing custom names restores derived UI and protocol fallback");

    std::strcpy(restarted.config_.short_name, "Own");
    restarted.syncLocalIdentity();
    assert(visibleName(Facade{restarted}) == "TM-BEEF");
    assert(announcementName(restarted.implementation.mesh_adapter) == "Own");
    passed("Explicit short-only name is retained without overwriting raw long name");

    char bounded[3] = {'a', 'b', 'c'};
    chat::runtime::resolveDeviceUserInfo(0xffff, "", "", bounded + 1, 1, nullptr, 0);
    assert(bounded[0] == 'a' && bounded[1] == 0 && bounded[2] == 'c');
    char label[32]{};
    chat::runtime::resolveDeviceUserInfo(0x12345678, "", "", label, sizeof(label), nullptr, 0);
    assert(std::string(label) == "TM-5678");
    passed("Bounded outputs and stable low-16-bit hexadecimal device suffix");

    std::printf("%u identity scenarios passed\n", cases);
}
