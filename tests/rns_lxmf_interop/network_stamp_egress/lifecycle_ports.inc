// Actual switch/router retirement bodies execute below. Board task pause,
// persistence, GROUP sync, factory and unrelated adapter operations are ports.
#include "chat/infra/mesh_adapter_router_core.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/runtime/user_identity_policy.h"
static unsigned reticulum_live = 0, reticulum_peak = 0, factory_calls = 0;
static bool factory_fails = false;
namespace chat
{
class LifecycleAdapter : public IMeshAdapter
{
  public:
    bool sendText(ChannelId, const std::string&, MessageId*, NodeId) override { return false; }
    bool pollIncomingText(MeshIncomingText*) override { return false; }
    bool sendAppData(ChannelId, uint32_t, const uint8_t*, size_t, NodeId, bool, MessageId, bool) override { return false; }
    bool pollIncomingData(MeshIncomingData*) override { return false; }
    void applyConfig(const MeshConfig&) override {}
    bool isReady() const override { return true; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
};
namespace reticulum
{
class ReticulumAdapter final : public LifecycleAdapter
{
  public:
    std::unique_ptr<lxmf::LxmfAdapter> service_{new lxmf::LxmfAdapter};
    ReticulumAdapter() { ++reticulum_live; reticulum_peak = std::max(reticulum_live, reticulum_peak); }
    ~ReticulumAdapter() override { --reticulum_live; }
    void retireNetworkPreparation();
    void applyConfig(const MeshConfig&) override { service_->retireNetworkPreparation(); }
};
}
class MeshAdapterRouter : public LifecycleAdapter
{
  public:
    std::mutex mutex_;
    class LockGuard
    {
        std::lock_guard<std::mutex> lock_;
      public:
        explicit LockGuard(std::mutex& mutex) : lock_(mutex) {}
        bool locked() const { return true; }
    };
    MeshAdapterRouterCore core_;
    bool retireReticulumPreparation();
    bool discardInactiveReticulumForReplacement();
    bool reuseActiveReticulum(MeshProtocol);
    MeshProtocol backendProtocol() const override { return core_.backendProtocol(); }
    IMeshAdapter* backendForProtocol(MeshProtocol protocol) override { return core_.backendForProtocol(protocol); }
    bool installBackend(MeshProtocol protocol, std::unique_ptr<IMeshAdapter> backend) override { return core_.installBackend(protocol, std::move(backend)); }
    void applyConfig(const MeshConfig& config) override { core_.applyConfig(config); }
};
}
namespace app
{
struct LifecycleConfig
{
    chat::MeshProtocol mesh_protocol = chat::MeshProtocol::Meshtastic;
    char node_name[32] = "device", short_name[8] = "test";
    bool net_duty_cycle = false;
    uint8_t net_channel_util = 0, privacy_encrypt_mode = 0;
    chat::MeshConfig mesh{};
    chat::MeshProtocol unavailable{};
    const chat::MeshConfig* meshConfigFor(chat::MeshProtocol protocol) const
    {
        const auto owner = chat::infra::canonicalMeshProtocol(protocol);
        return owner != unavailable && chat::infra::protocolTraits(owner) ? &mesh : nullptr;
    }
    const chat::MeshConfig& activeMeshConfig() const { return mesh; }
};
static void sync_reticulum_group_config(const LifecycleConfig&) {}
struct AppConfigChangeSet { static int mesh() { return 1; } };
struct AppTasks
{
    static inline bool paused = false, can_pause = true;
    static bool pauseRadioTasks() { paused = can_pause; return paused; }
    static void resumeRadioTasks() { paused = false; }
    static void setRadioReceiveSuppressed(bool) {}
};
struct ServicePort { void setActiveProtocol(chat::MeshProtocol) {} };
class AppContext
{
  public:
    std::unique_ptr<chat::IMeshAdapter> mesh_router_;
    void* lora_board_ = this;
    LifecycleConfig config_;
    ServicePort* chat_service_ = nullptr;
    ServicePort* contact_service_ = nullptr;
    unsigned saves = 0;
    explicit AppContext(std::unique_ptr<chat::IMeshAdapter> router) : mesh_router_(std::move(router)) {}
    bool switchMeshProtocol(chat::MeshProtocol, bool);
    std::unique_ptr<chat::IMeshAdapter> createMeshBackend(chat::MeshProtocol protocol)
    {
        ++factory_calls;
        if (factory_fails) return {};
        if (chat::infra::isReticulumMeshProtocol(protocol)) return std::make_unique<chat::reticulum::ReticulumAdapter>();
        return std::make_unique<chat::LifecycleAdapter>();
    }
    void getEffectiveUserInfo(char* name, size_t size, char* short_name, size_t short_size)
    {
        std::snprintf(name, size, "device"); std::snprintf(short_name, short_size, "test");
    }
    void saveConfig(int) { ++saves; }
};
}
#include "lifecycle_actual.inc"
// Configuration admission does not require a call or radio session.
static void configurationSwitchControls()
{
    using Protocol = chat::MeshProtocol;
    auto owned = std::make_unique<chat::MeshAdapterRouter>();
    auto& router = *owned;
    check(router.installBackend(Protocol::Meshtastic, std::make_unique<chat::LifecycleAdapter>()));
    app::AppContext context(std::move(owned));
    auto* original = router.backendForProtocol(Protocol::Meshtastic);
    const auto factories = factory_calls;
    context.config_.unavailable = Protocol::MeshCore;
    check(!context.switchMeshProtocol(Protocol::MeshCore, true));
    check(context.config_.mesh_protocol == Protocol::Meshtastic && router.backendProtocol() == Protocol::Meshtastic);
    check(router.backendForProtocol(Protocol::Meshtastic) == original);
    check(factory_calls == factories && context.saves == 0 && !app::AppTasks::paused);

    context.config_.unavailable = {};
    check(context.switchMeshProtocol(Protocol::MeshCore, true));
    check(context.config_.mesh_protocol == Protocol::MeshCore && router.backendProtocol() == Protocol::MeshCore);
    check(factory_calls == factories + 1 && context.saves == 1 && !app::AppTasks::paused);
}

static void lifecycleControls()
{
    using Protocol = chat::MeshProtocol;
    check(reticulum_live == 0);
    {
        auto owned_router = std::make_unique<chat::MeshAdapterRouter>();
        auto& router = *owned_router;
        auto adapter = std::make_unique<chat::reticulum::ReticulumAdapter>();
        auto* original = adapter.get(); bind(*adapter->service_);
        chat::lxmf::LxmfIdentity remote; peer(*adapter->service_, remote);
        check(adapter->service_->startReticulumAudioCall(chat::makeReticulumPeerIdentity(remote.destinationHash(), remote.identityHash())).ok);
        check(router.installBackend(Protocol::Reticulum, std::move(adapter)));
        app::AppContext context(std::move(owned_router)); context.config_.mesh_protocol = Protocol::Reticulum;
        const auto factories = factory_calls;
        check(context.switchMeshProtocol(Protocol::MeshCore, true));
        check(!call::snapshot().preparing && !original->service_->network_link_.live && original->service_->network_stamp_egress_.occupied() == 0);
        check(router.backendProtocol() == Protocol::MeshCore && router.backendForProtocol(Protocol::Reticulum) == original && reticulum_live == 1);
        check(factory_calls == factories + 1 && context.saves == 1 && !app::AppTasks::paused);
        check(context.switchMeshProtocol(Protocol::Reticulum, false));
        check(reticulum_live == 1 && reticulum_peak == 1 && router.backendProtocol() == Protocol::Reticulum);
        auto* reused = router.backendForProtocol(Protocol::Reticulum);
        const auto before_reuse = factory_calls;
        check(context.switchMeshProtocol(Protocol::Reticulum, false));
        check(router.backendForProtocol(Protocol::Reticulum) == reused && factory_calls == before_reuse && reticulum_peak == 1);
        app::AppTasks::can_pause = false;
        check(!context.switchMeshProtocol(Protocol::MeshCore, false) && factory_calls == before_reuse && router.backendForProtocol(Protocol::Reticulum) == reused);
        app::AppTasks::can_pause = true;
        check(context.switchMeshProtocol(Protocol::MeshCore, false));
        factory_fails = true;
        check(!context.switchMeshProtocol(Protocol::Reticulum, false));
        check(router.backendProtocol() == Protocol::MeshCore && router.backendForProtocol(Protocol::MeshCore) && !router.backendForProtocol(Protocol::Reticulum));
        check(reticulum_live == 0 && !app::AppTasks::paused && !call::snapshot().preparing);
        factory_fails = false;
        check(router.core_.installServiceBackend(Protocol::Reticulum, std::make_unique<chat::reticulum::ReticulumAdapter>()));
        check(context.switchMeshProtocol(Protocol::Reticulum, false));
        check(reticulum_live == 1 && reticulum_peak == 1);
    }
    check(reticulum_live == 0 && !call::snapshot().preparing);
}
