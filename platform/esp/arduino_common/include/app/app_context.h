/**
 * @file app_context.h
 * @brief ESP Arduino application context implementation.
 */

#pragma once

#include "app/app_config.h"
#include "app/app_context_platform_bindings.h"
#include "app/app_event_runtime.h"
#include "app/app_facades.h"
#include "app/config_persistence_runtime.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <cstddef>
#include <cstdint>
#include <memory>

class BoardBase;
class GpsBoard;
class LoraBoard;
class MotionBoard;

namespace ble
{
class BleManager;
}

namespace chat
{
class ChatModel;
class ChatService;
class IChatStore;
class IMeshAdapter;
class IMeshPeerDirectory;
namespace contacts
{
class ContactService;
} // namespace contacts
namespace ui
{
class IChatUiRuntime;
class GlobalChatUiRuntime;
} // namespace ui
} // namespace chat

namespace team
{
class TeamController;
class TeamPairingService;
class TeamService;
class TeamTrackSampler;
class ITeamCrypto;
class ITeamEventSink;
class ITeamRuntime;
class ITeamTrackSource;
class ITeamPairingTransport;
class ITeamPairingEventSink;
} // namespace team

namespace app
{

class AppContext final : public IAppBleFacade
{
  public:
    static AppContext& getInstance();

    // Loads the one resident AppConfig before board services are allowed to
    // start. This phase has no radio, GPS, BLE, or task side effects.
    bool preloadConfig();
    bool init(BoardBase& board, LoraBoard* lora_board = nullptr, GpsBoard* gps_board = nullptr,
              MotionBoard* motion_board = nullptr, bool use_mock_adapter = true, uint32_t disable_hw_init = 0);
    void startDeferredStorage();

    chat::ChatService& getChatService() override
    {
        return *chat_service_;
    }

    chat::contacts::ContactService& getContactService() override
    {
        return *contact_service_;
    }

    chat::ui::IChatUiRuntime* getChatUiRuntime() override;
    void setChatUiRuntime(chat::ui::IChatUiRuntime* runtime) override;

    team::TeamController* getTeamController() override
    {
        return team_controller_.get();
    }

    team::TeamPairingService* getTeamPairing() override
    {
        return team_pairing_service_.get();
    }

    team::TeamService* getTeamService() override
    {
        return team_service_.get();
    }

    const team::TeamService* getTeamService() const override
    {
        return team_service_.get();
    }

    team::TeamTrackSampler* getTeamTrackSampler() override
    {
        return team_track_sampler_.get();
    }

    void setTeamModeActive(bool active) override
    {
        if (platform_bindings_.set_team_mode_active)
        {
            platform_bindings_.set_team_mode_active(active);
        }
    }

  protected:
    const AppConfig& getConfig() const override
    {
        return config_;
    }

  public:
    chat::MeshProtocol getMeshProtocol() const override
    {
        return config_.mesh_protocol;
    }

    chat::NodeId getSelfNodeId() const override;
    chat::IMeshAdapter* getMeshAdapter() override;
    const chat::IMeshAdapter* getMeshAdapter() const override;

    LoraBoard* getLoraBoard()
    {
        return lora_board_;
    }

    const LoraBoard* getLoraBoard() const
    {
        return lora_board_;
    }

    BoardBase* getBoard() override
    {
        return board_;
    }

    const BoardBase* getBoard() const override
    {
        return board_;
    }

    bool getDeviceMacAddress(uint8_t out_mac[6]) const override;
    bool syncCurrentEpochSeconds(uint32_t epoch_seconds) override;
    void restartDevice() override;

    void saveConfig() override;
    void requestSaveConfig() override;
    void saveConfig(AppConfigChangeSet changes) override;
    void requestSaveConfig(AppConfigChangeSet changes) override;
    AppConfigEdit beginConfigEdit() override;

    void applyMeshConfig() override;
    void applyUserInfo() override;
    void applyPositionConfig() override;
    void broadcastNodeInfo() override;
    void getEffectiveUserInfo(char* out_long, size_t long_len,
                              char* out_short, size_t short_len) const override;
    void applyNetworkLimits() override;
    void applyPrivacyConfig() override;
    bool switchMeshProtocol(chat::MeshProtocol protocol, bool persist = true) override;

    void applyChatDefaults() override
    {
        if (chat_service_)
        {
            chat::ChannelId ch = (config_.chat_channel == 1) ? chat::ChannelId::SECONDARY
                                                             : chat::ChannelId::PRIMARY;
            chat_service_->switchChannel(ch);
        }
    }

    void resetMeshConfig() override
    {
        if (config_.mesh_protocol == chat::MeshProtocol::MeshCore)
        {
            config_.meshcore_config = chat::MeshConfig();
            config_.applyMeshCoreFactoryDefaults();
        }
        else if (chat::infra::isReticulumMeshProtocol(config_.mesh_protocol))
        {
            config_.reticulumConfig() = chat::MeshConfig();
            config_.applyReticulumFactoryDefaults();
        }
        else
        {
            config_.meshtastic_config = chat::MeshConfig();
            config_.meshtastic_config.region = AppConfig::kDefaultRegionCode;
        }
        saveConfig(AppConfigChangeSet::mesh());
        applyMeshConfig();
    }

    void clearNodeDb() override;
    void clearMessageDb() override;
    void updateCoreServices() override;
    void tickEventRuntime() override;
    void dispatchPendingEvents(size_t max_events = 32) override;

    void attachEventRuntimeHooks(const AppEventRuntimeHooks& hooks);
    void configurePlatformBindings(const AppContextPlatformBindings& bindings);

    ble::BleManager* getBleManager() override
    {
        return ble_manager_.get();
    }

    const ble::BleManager* getBleManager() const override
    {
        return ble_manager_.get();
    }

    void attachBleManager(std::unique_ptr<ble::BleManager> ble_manager);
    void setBleEnabled(bool enabled) override;
    bool isBleEnabled() const override;
    bool isInitialStorageHydrationPending() const override;

  private:
    AppContext();
    ~AppContext();
    AppContext(const AppContext&) = delete;
    AppContext& operator=(const AppContext&) = delete;

    void assignBoards(BoardBase& board, LoraBoard* lora_board, GpsBoard* gps_board,
                      MotionBoard* motion_board);
    void initGpsRuntime(uint32_t disable_hw_init);
    void initTrackRecorder();
    std::unique_ptr<chat::IMeshAdapter> createMeshBackend(chat::MeshProtocol protocol) const;
    void initChatRuntime(bool use_mock_adapter);
    void initTeamServices();
    void initContactServices();
    void ensureConfigPersistenceLock();
    void enqueueConfigSave(AppConfigChangeSet requested_changes);
    bool enqueueConfigSaveLocked(AppConfigChangeSet requested_changes,
                                 uint32_t* out_generation,
                                 AppConfigChangeSet* out_changes);
    void finishConfigEdit(AppConfigChangeSet changes);
    void flushConfigPersistence(uint32_t now_ms);
    static void commitConfigEdit(void* context, AppConfigChangeSet changes);
    static void cancelConfigEdit(void* context);
    static bool persistConfigEdit(void* context, AppConfigChangeSet changes);

    std::unique_ptr<chat::ChatModel> chat_model_;

    std::unique_ptr<chat::IChatStore> chat_store_;
    std::unique_ptr<chat::IProtocolPeerRepository> mesh_peer_directory_;
    std::unique_ptr<chat::IMeshAdapter> mesh_router_;

    std::unique_ptr<chat::ChatService> chat_service_;
    std::unique_ptr<chat::contacts::ContactService> contact_service_;
    std::unique_ptr<chat::ChatService::IncomingMessageObserver> chat_event_bus_bridge_;
    std::unique_ptr<chat::ChatService::IncomingMessageObserver> auto_reply_observer_;
    std::unique_ptr<team::ITeamCrypto> team_crypto_;
    std::unique_ptr<team::ITeamEventSink> team_event_sink_;
    std::unique_ptr<team::TeamService::UnhandledAppDataObserver> team_app_data_bridge_;
    std::unique_ptr<team::ITeamPairingEventSink> team_pairing_event_sink_;
    std::unique_ptr<team::ITeamRuntime> team_runtime_;
    std::unique_ptr<team::ITeamTrackSource> team_track_source_;
    std::unique_ptr<team::TeamService> team_service_;
    std::unique_ptr<team::TeamController> team_controller_;
    std::unique_ptr<team::TeamTrackSampler> team_track_sampler_;
    std::unique_ptr<team::ITeamPairingTransport> team_pairing_transport_;
    std::unique_ptr<team::TeamPairingService> team_pairing_service_;

    std::unique_ptr<chat::ui::GlobalChatUiRuntime> chat_ui_runtime_proxy_;
    std::unique_ptr<ble::BleManager> ble_manager_;
    AppEventRuntimeHooks event_runtime_hooks_{};

    AppConfig config_;
    AppContextPlatformBindings platform_bindings_{};
    bool config_preloaded_ = false;
    SemaphoreHandle_t config_state_mutex_ = nullptr;
    ConfigPersistenceRuntime config_persistence_runtime_{};
    bool deferred_storage_started_ = false;
    app::ChatServicesBundle::DeferredStorageStarter deferred_storage_starter_ =
        nullptr;
    void* deferred_storage_store_context_ = nullptr;
    void* deferred_storage_peer_context_ = nullptr;

    BoardBase* board_ = nullptr;
    LoraBoard* lora_board_ = nullptr;
    GpsBoard* gps_board_ = nullptr;
    MotionBoard* motion_board_ = nullptr;
};

} // namespace app
