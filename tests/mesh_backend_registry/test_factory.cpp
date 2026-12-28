#include "app/app_config.h"
#include "chat/infra/mesh_adapter_router_core.h"
#include "chat/infra/meshcore/mc_region_presets.h"
#include "chat/infra/meshtastic/mt_region.h"
#include "platform/esp/arduino_common/chat/infra/protocol_factory.h"
#include "radio_fixture.h"

#include <cassert>
#include <memory>

using Protocol = chat::MeshProtocol;
using Status = platform::nrf52::arduino_common::settings_file::StoreStatus;
namespace nrf = platform::nrf52::protocol;
#include "linux_backend.inc"

struct ScopedGpsSuspend
{
    explicit ScopedGpsSuspend(void* = nullptr) {}
};
namespace platform::nrf52::debug_console
{
void printf(const char*, ...) {}
} // namespace platform::nrf52::debug_console

namespace target_board
{
constexpr const char* kLogTag = "test";
namespace settings_store
{
using StoreStatus = Status;
struct
{
    void printf(const char*, ...) {}
} Serial, Serial2;
struct Cache
{
    app::AppConfig config;
    uint8_t tone_volume = 0;
} s_cache, persisted;
Status s_last_load_status, s_last_save_status;
bool s_cache_loaded, s_save_in_progress, s_deferred_save_pending;
uint32_t s_last_dirty_ms, s_last_save_attempt_ms;
unsigned writes;
constexpr uint32_t kImmediateSaveRetryDelayMs = 1, kDeferredSaveDebounceMs = 1;
uint32_t millis()
{
    static uint32_t now;
    return ++now;
}
void delay(uint32_t) {}
const char* statusToText(Status) { return ""; }
int clampTxPower(int value) { return value; }
uint8_t clampToneVolume(uint8_t volume) { return volume; }
void resetCacheToDefaults() { s_cache = Cache{}; }
bool loadFromFs()
{
    if (s_last_load_status != Status::Ok) return false;
    s_cache = persisted;
    return true;
}
bool saveToFsOnce()
{
    ++writes;
    persisted = s_cache;
    return true;
}
#include "store.inc"
} // namespace settings_store
} // namespace target_board

namespace store = target_board::settings_store;
struct AppFacadeRuntime
{
    app::AppConfig config_;
    std::unique_ptr<chat::MeshAdapterRouterCore> mesh_router_ = std::make_unique<chat::MeshAdapterRouterCore>();
    std::unique_ptr<chat::contacts::ContactService, void (*)(chat::contacts::ContactService*)> contact_service_{nullptr, [](auto*) {}};
    bool config_save_pending_ = false;
    void* board_ = nullptr;
    bool rebooted = false;
    const chat::runtime::SelfIdentityProvider* identityProvider() { return nullptr; }
    void clearPostSaveApplySkips() {}
    void applyMeshConfig() { mesh_router_->applyConfig(*config_.meshConfigFor(config_.mesh_protocol)); }
    void applyUserInfo() {}
    void applyNetworkLimits() {}
    void applyPrivacyConfig() {}
    void restartDevice() { rebooted = true; }
    bool switchMeshProtocol(Protocol protocol, bool persist);
};
#include "switch_backend.inc"

void boot(Status status, Protocol saved, Protocol expected, bool online)
{
    store::s_cache_loaded = false;
    store::s_last_load_status = status;
    store::writes = 0;
    store::persisted.config.mesh_protocol = saved;
    store::persisted.config.gps_interval_ms = 74000;
    fixture::constructions = fixture::transmissions = 0;
    AppFacadeRuntime app;
    store::loadAppConfig(app.config_);
    assert(app.config_.mesh_protocol == expected);
    auto& router = *app.mesh_router_;
    assert(nrf::selectProtocol(router, expected, nullptr, nullptr) == online);
    assert(router.hasBackend() == online);
    assert(fixture::constructions == (online ? 2u : 0u));
    assert(!router.backendForProtocol(Protocol::RNode) && !router.backendForProtocol(Protocol::Reticulum));
    assert(!app.switchMeshProtocol(Protocol::RNode, true));
    assert(!app.switchMeshProtocol(Protocol::Reticulum, true));
    assert(!app.switchMeshProtocol(static_cast<Protocol>(255), true));
    assert(!store::writes && !app.rebooted && app.config_.mesh_protocol == expected);

    store::queueSaveMessageToneVolume(3);
    assert(store::tickDeferredSave() == online);
    if (online)
    {
        assert(router.backendProtocol() == expected);
        assert(store::writes == 1 && store::persisted.config.mesh_protocol == expected);
        if (status == Status::Ok) assert(store::persisted.config.gps_interval_ms == 74000);
    }
    else
    {
        router.processSendQueue();
        assert(!router.isReady() && !router.sendText(chat::ChannelId::PRIMARY, "offline", nullptr, 0));
        assert(!router.sendAppData(chat::ChannelId::PRIMARY, 1, nullptr, 0, 0, false, 0, false));
        assert(!store::saveAppConfig(app.config_));
        assert(!store::writes && !store::hasDeferredSavePending() && store::persisted.config.mesh_protocol == saved);
    }
    const auto next = expected == Protocol::MeshCore ? Protocol::Meshtastic : Protocol::MeshCore;
    assert(app.switchMeshProtocol(next, true));
    assert(app.rebooted && router.hasBackend() && router.backendProtocol() == next);
    assert(store::persisted.config.mesh_protocol == next && !fixture::transmissions);
    if (status == Status::Ok) assert(store::persisted.config.gps_interval_ms == 74000);
    assert(fixture::constructions == 2);
}

int main()
{
    LoraBoard board;
    app::AppConfig config;
    for (unsigned raw = 0; raw < 256; ++raw)
    {
        const auto protocol = static_cast<Protocol>(raw);
        const auto canonical = chat::infra::canonicalMeshProtocol(protocol);
        const bool declared = chat::infra::protocolTraits(protocol) != nullptr;
        const auto before = fixture::constructions;
        auto backend = chat::ProtocolFactory::createAdapter(protocol, board, nullptr);
        assert(bool(backend) == declared);
        assert(fixture::constructions == before + unsigned(declared));
        if (backend) assert(backend->backendProtocol() == canonical);
        assert(is_supported_protocol(config, protocol) == (declared && config.meshConfigFor(protocol)));
        assert(nrf::supportsProtocol(protocol) == (canonical == Protocol::Meshtastic || canonical == Protocol::MeshCore));
    }
    boot(Status::NotFound, Protocol::Reticulum, Protocol::Meshtastic, true);
    for (auto p : {Protocol::Meshtastic, Protocol::MeshCore, Protocol::Reticulum, Protocol::RNode, static_cast<Protocol>(255)})
        boot(Status::Ok, p, p, nrf::supportsProtocol(p));
    for (auto status : {Status::OpenFailed, Status::ReadFailed, Status::FsInitFailed, Status::CrcMismatch})
        boot(status, Protocol::MeshCore, static_cast<Protocol>(0), false);
}
