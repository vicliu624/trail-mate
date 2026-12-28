#pragma once

#include "app/app_config.h"
#include "app/app_facades.h"
#include "chat/domain/contact_types.h"
#include "chat/domain/peer_browse_entry.h"
#include "chat/runtime/meshtastic_runtime.h"
#include "chat/runtime/protocol_runtime_factory.h"
#include "chat/usecase/chat_service.h"
#include "platform/ui/compass_runtime.h"
#include "platform/ui/device_runtime.h"
#include "platform/ui/gps_runtime.h"
#include "ui/mono/text_renderer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>

namespace ui::mono
{

class MonoDisplay
{
  public:
    virtual ~MonoDisplay() = default;

    virtual bool begin() = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual void clear() = 0;
    virtual void drawPixel(int x, int y, bool on) = 0;
    virtual void drawHLine(int x, int y, int w) = 0;
    virtual void fillRect(int x, int y, int w, int h, bool on) = 0;
    virtual void present() = 0;
    virtual bool powerSavesOnSleep() const { return false; }
    virtual void setPowerSave(bool enabled) { (void)enabled; }
    virtual void onWakeFromSleep() {}
};

enum class InputAction : uint8_t
{
    None = 0,
    Up,
    Down,
    Left,
    Right,
    Select,
    Back,
    Primary,
    Secondary,
};

struct HostCallbacks
{
    enum class VirtualKeyboardLayout : uint8_t
    {
        PagedGrid = 0,
        FullKeyboard,
    };

    struct ResourceUsage
    {
        bool available = false;
        uint32_t used_bytes = 0;
        uint32_t total_bytes = 0;
    };

    app::IAppFacade* app = nullptr;
    bool (*app_ready_fn)() = nullptr;
    // Platform-owned mono UI font. NRF is expected to provide the selected
    // Fusion Pixel mono asset here so the renderer stays decoupled from a
    // specific platform font size.
    const MonoFont* ui_font = nullptr;
    const MonoFont* accent_font = nullptr;
    uint32_t (*millis_fn)() = nullptr;
    time_t (*utc_now_fn)() = nullptr;
    int (*timezone_offset_min_fn)() = nullptr;
    void (*set_timezone_offset_min_fn)(int offset_min) = nullptr;
    time_t (*apply_timezone_offset_fn)(time_t utc_seconds) = nullptr;
    uint32_t (*active_lora_frequency_hz_fn)() = nullptr;
    bool (*format_frequency_fn)(uint32_t freq_hz, char* out, size_t out_len) = nullptr;
    platform::ui::device::BatteryInfo (*battery_info_fn)() = nullptr;
    platform::ui::compass::CompassState (*compass_state_fn)() = nullptr;
    platform::ui::gps::GpsState (*gps_data_fn)() = nullptr;
    bool (*gps_enabled_fn)() = nullptr;
    bool (*gps_powered_fn)() = nullptr;
    void (*gps_acquire_power_lease_fn)(const char* reason) = nullptr;
    void (*gps_release_power_lease_fn)(const char* reason) = nullptr;
    ResourceUsage (*ram_usage_fn)() = nullptr;
    ResourceUsage (*flash_usage_fn)() = nullptr;
    bool (*clear_volatile_storage_fn)() = nullptr;
    uint8_t (*message_tone_volume_fn)() = nullptr;
    void (*set_message_tone_volume_fn)(uint8_t volume_percent) = nullptr;
    void (*play_message_tone_fn)() = nullptr;
    bool (*message_light_enabled_fn)() = nullptr;
    void (*set_message_light_enabled_fn)(bool enabled) = nullptr;
    void (*play_message_light_fn)() = nullptr;
    uint8_t (*status_led_color_index_fn)() = nullptr;
    void (*set_status_led_color_index_fn)(uint8_t color_index) = nullptr;
    uint8_t (*status_led_color_count_fn)() = nullptr;
    const char* (*status_led_color_label_fn)(uint8_t color_index) = nullptr;
    bool (*keyboard_light_enabled_fn)() = nullptr;
    void (*set_keyboard_light_enabled_fn)(bool enabled) = nullptr;
    void (*debug_log_fn)(const char* text) = nullptr;
    bool physical_text_input = false;
    size_t compose_candidate_page_size = 5;
    VirtualKeyboardLayout virtual_keyboard_layout = VirtualKeyboardLayout::PagedGrid;
};

class Runtime : public chat::ChatService::IncomingMessageObserver,
                public chat::ChatService::IncomingDataObserver
{
  public:
    Runtime(MonoDisplay& display, const HostCallbacks& host);

    bool begin();
    void appendBootLog(const char* line);
    void tick(InputAction action);
    void typeText(char ch);
    void bindChatObservers();
    void showNotice(const char* title, const char* message, uint32_t duration_ms = 2000U);
    void onCommittedMessage(const chat::ChatMessage& message, const chat::MeshIncomingText& incoming) override;
    void onIncomingData(const chat::MeshIncomingData& msg) override;

    enum class ComposeMode : uint8_t
    {
        AbcLower = 0,
        AbcUpper,
        Num,
        Sym,
        Cn,
    };

    enum class ComposeFocus : uint8_t
    {
        Body = 0,
        Candidate,
        Action,
    };

    enum class ComposeAction : uint8_t
    {
        Mode = 0,
        Space,
        Back,
        Delete,
        Send,
    };

  private:
    enum class Page : uint8_t
    {
        BootLog = 0,
        Screensaver,
        Sleep,
        MainMenu,
        ChatList,
        NewChatPage,
        NodeList,
        NodeActionMenu,
        NodeInfo,
        NodeCompass,
        Conversation,
        MessageMenu,
        MessageInfo,
        Compose,
        DiscoverPage,
        SettingsMenu,
        RadioSettings,
        DeviceSettings,
        InfoPage,
        GnssPage,
        CompassPage,
        ActionPage,
    };

    enum class EditTarget : uint8_t
    {
        None = 0,
        Message,
        MeshCoreChannelName,
        MeshtasticPrimaryKey,
        MeshCoreChannelKey,
    };

    void handleInput(InputAction action);
    void render();

    void renderBootLog();
    void renderScreensaver();
    void renderSleep();
    void renderMainMenu();
    void renderChatList();
    void renderNewChatPage();
    void renderNodeList();
    void renderNodeActionMenu();
    void renderNodeInfo();
    void renderNodeCompass();
    const chat::ChatMessage* renderConversation();
    void renderMessageMenu();
    void renderMessageInfo();
    void renderCompose();
    void renderDiscoverPage();
    void renderSettingsMenu();
    void renderRadioSettings();
    void renderDeviceSettings();
    void renderInfoPage();
    void renderGnssPage();
    void renderCompassPage();
    void renderActionPage();
    void renderSettingPopup();
    void renderTransientPopup();

    void enterPage(Page page);
    void openCompose(EditTarget target, const char* seed_text = nullptr);
    void finishTextEdit(bool accept);
    void rebuildConversationList();
    void rebuildNodeList();
    void buildNodeInfo();
    void rebuildMessages();
    void buildMessageInfo();
    bool canSendActiveConversation() const;
    void sendComposeMessage();
    void retrySelectedMessage();
    void executeNewChatPageItem(size_t index);
    void executeDiscoverPageItem(size_t index);
    void ensureBootExit();
    void ensureSleepTimeout(InputAction action);
    void beginSettingPopup(Page owner, size_t index);
    void cancelSettingPopup();
    void confirmSettingPopup();
    void adjustSettingPopup(int delta);
    void formatSettingPopupValue(char* out, size_t out_len) const;
    void adjustComposeSelection(int delta);
    void adjustComposeCandidate(int delta);
    void adjustComposeT9PinyinCandidate(int delta);
    void adjustComposeAction(int delta);
    void addComposeChar();
    void removeComposeChar();
    void cycleComposeMode();
    bool handlePhysicalComposeText(char ch);
    bool commitPhysicalComposePreedit(bool prefer_candidate);
    bool commitPhysicalComposeToText(bool prefer_candidate);
    void rebuildComposeCandidates();
    bool hasPhysicalChinesePreedit() const;
    void clearComposeT9State();
    bool selectComposeT9PinyinCandidate();
    bool commitComposeCandidate();
    bool commitComposePreedit(bool prefer_candidate);
    void appendComposeChar(char ch);
    void appendComposeWord(const char* text);
    void appendComposeRawText(const char* text);
    void activateComposeAction();
    bool saveEditedTextToConfig();
    void formatTime(char* out_time, size_t out_len, char* out_date, size_t date_len) const;
    void formatTimestamp(char* out, size_t out_len, uint32_t timestamp_s) const;
    void formatConversationTime(char* out, size_t out_len, uint32_t timestamp_s, bool expanded = false) const;
    void formatConversationSender(char* out, size_t out_len, const chat::ChatMessage& msg, bool expanded = false) const;
    void formatProtocol(char* out, size_t out_len) const;
    void formatNodeLabel(char* out, size_t out_len) const;
    void formatComposeTarget(char* out, size_t out_len) const;
    void drawTitleBar(const char* left, const char* right);
    void drawMenuList(const char* title, const char* const* items, size_t count, size_t selected);
    void drawFooterHint(const char* hint);
    void drawTextClipped(int x, int y, int w, const char* text, bool inverse = false);
    size_t visibleRowsFrom(int start_y, int bottom_margin = 0) const;
    int rowStrideFor(size_t count, int start_y, int bottom_margin = 0) const;
    void drawConversationText(int x, int y, int w, const char* text, bool selected, bool align_right);
    void drawConversationBubble(int x, int y, int w, const char* sender, const char* time_text,
                                const char* text, bool selected, bool align_right);
    void refreshGnssSnapshot(bool force = false);
    bool editUsesHexCharset() const;
    bool editUsesKeyCharset() const;
    bool editUsesDirectTextEntry() const;
    bool editAllowsChineseInput() const;
    bool editAcceptsTextInput() const;
    bool usesSmartCompose() const;
    bool usesPhysicalTextInput() const;
    bool usesFullVirtualKeyboard() const;
    bool usesLargeScreensaverLayout() const;
    bool shouldRenderForTick(InputAction action);
    void executeActionPageItem(size_t index);
    bool mainMenuShowsDiscover() const;
    bool mainMenuShowsCompass() const;
    size_t mainMenuItemCount() const;
    const char* const* mainMenuItems() const;
    Page mainMenuPageForIndex(size_t index) const;
    size_t nodeActionCount() const;
    const char* nodeActionLabel(size_t index) const;
    bool pageUsesGpsPowerLease(Page page) const;
    void updateGpsPowerLease(Page previous, Page next);

    uint32_t nowMs() const;
    app::IAppFacade* app() const;
    const chat::ChatMessage* selectedMessage() const;
    const chat::contacts::PeerDirectoryItem* selectedNode() const;
    void executeNodeAction();
    void requestNodePositionExchange();
    chat::MessageId nextMeshtasticActionRequestId(chat::NodeId peer);
    chat::runtime::RuntimeContext buildMeshtasticProtocolContext() const;
    void handleMeshtasticFacadeResult(const chat::runtime::MeshProtocolFacadeResult& result);
    void handleMeshtasticActionResult(const chat::runtime::EmitActionResultEffect& result);
    void showTransientPopup(const char* title, const char* message, uint32_t duration_ms = 2000U);
    void expireTransientPopup();

    MonoDisplay& display_;
    TextRenderer text_renderer_;
    TextRenderer accent_text_renderer_;
    HostCallbacks host_{};
    bool initialized_ = false;
    Page page_ = Page::BootLog;
    Page page_before_compose_ = Page::MainMenu;
    Page page_before_sleep_ = Page::Screensaver;
    uint32_t boot_started_ms_ = 0;
    uint32_t page_entered_ms_ = 0;
    uint32_t last_interaction_ms_ = 0;
    static constexpr size_t kBootLogLines = 8;
    static constexpr size_t kBootLogWidth = 32;
    char boot_log_[kBootLogLines][kBootLogWidth] = {};
    size_t boot_log_count_ = 0;

    size_t main_menu_index_ = 0;
    size_t discover_index_ = 0;
    size_t settings_menu_index_ = 0;
    size_t radio_index_ = 0;
    size_t device_index_ = 0;
    bool setting_popup_active_ = false;
    Page setting_popup_owner_ = Page::SettingsMenu;
    size_t setting_popup_index_ = 0;
    app::AppConfig setting_popup_config_{};
    bool setting_popup_ble_enabled_ = false;
    uint32_t setting_popup_screen_timeout_ms_ = 30000;
    int setting_popup_timezone_min_ = 0;
    uint8_t setting_popup_message_tone_volume_ = 45;
    bool setting_popup_message_light_enabled_ = true;
    uint8_t setting_popup_status_led_color_index_ = 0;
    bool setting_popup_keyboard_light_enabled_ = false;
    size_t info_scroll_ = 0;
    size_t action_index_ = 0;
    size_t chat_list_index_ = 0;
    size_t node_list_index_ = 0;
    size_t node_action_index_ = 0;
    size_t node_info_scroll_ = 0;
    bool transient_popup_active_ = false;
    uint32_t transient_popup_expires_ms_ = 0;
    char transient_popup_title_[24] = {};
    char transient_popup_message_[32] = {};
    size_t message_index_ = 0;
    uint32_t message_focus_started_ms_ = 0;
    size_t message_menu_index_ = 0;
    size_t new_chat_index_ = 0;
    chat::MeshProtocol new_chat_protocol_{};
    size_t message_info_scroll_ = 0;
    size_t gnss_page_index_ = 0;
    uint32_t last_compass_render_ms_ = 0;
    chat::runtime::MeshtasticRuntime meshtastic_protocol_runtime_{};
    chat::runtime::ProtocolEffectWorkspace meshtastic_protocol_effect_workspace_{};
    chat::MessageId next_meshtastic_action_request_id_ = 0;

    static constexpr size_t kMaxConversationItems = 8;
    chat::ConversationMeta conversations_[kMaxConversationItems]{};
    size_t conversation_count_ = 0;
    size_t conversation_total_ = 0;

    static constexpr size_t kMaxNodeItems = 16;
    chat::contacts::PeerDirectoryItem nodes_[kMaxNodeItems]{};
    size_t node_count_ = 0;
    static constexpr size_t kNodeInfoLines = 24;
    static constexpr size_t kNodeInfoWidth = 40;
    char node_info_lines_[kNodeInfoLines][kNodeInfoWidth] = {};
    size_t node_info_count_ = 0;

    static constexpr size_t kMaxMessageItems = 12;
    chat::ChatMessage messages_[kMaxMessageItems]{};
    size_t message_count_ = 0;
    chat::ConversationId active_conversation_{};
    // Only the open thread needs a pinned contact, not every list entry.
    chat::contacts::PeerBrowseEntry active_peer_{};
    uint64_t last_read_sequence_ = 0;

    struct MessageMetaEntry
    {
        bool used = false;
        chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic;
        chat::ChannelId channel = chat::ChannelId::PRIMARY;
        chat::NodeId from = 0;
        chat::MessageId msg_id = 0;
        chat::NodeId to = 0;
        uint8_t hop_limit = 0xFF;
        bool encrypted = false;
        chat::RxMeta rx_meta{};
    };
    static constexpr size_t kMessageMetaCapacity = 24;
    MessageMetaEntry message_meta_[kMessageMetaCapacity]{};
    size_t message_meta_cursor_ = 0;
    bool chat_observers_bound_ = false;

    static constexpr size_t kMessageInfoLines = 18;
    static constexpr size_t kMessageInfoWidth = 40;
    char message_info_lines_[kMessageInfoLines][kMessageInfoWidth] = {};
    size_t message_info_count_ = 0;

    EditTarget edit_target_ = EditTarget::None;
    static constexpr size_t kComposeMax = 96;
    char compose_buffer_[kComposeMax] = {};
    size_t compose_len_ = 0;
    size_t compose_charset_index_ = 0;
    ComposeMode compose_mode_ = ComposeMode::AbcLower;
    ComposeFocus compose_focus_ = ComposeFocus::Body;
    size_t compose_action_index_ = 0;
    size_t compose_abc_group_index_ = 0;
    size_t compose_abc_tap_index_ = 0;
    uint32_t compose_abc_last_tap_ms_ = 0;
    int compose_abc_last_group_index_ = -1;
    char compose_physical_last_key_ = '\0';
    static constexpr size_t kComposePreeditMax = 24;
    char compose_preedit_[kComposePreeditMax] = {};
    size_t compose_preedit_len_ = 0;
    static constexpr size_t kComposeCandidateMax = 64;
    static constexpr size_t kComposeCandidateWidth = 24;
    char compose_candidates_[kComposeCandidateMax][kComposeCandidateWidth] = {};
    size_t compose_candidate_count_ = 0;
    size_t compose_candidate_index_ = 0;
    static constexpr size_t kComposeT9DigitsMax = 16;
    static constexpr size_t kComposeT9PinyinWidth = 16;
    char compose_t9_digits_[kComposeT9DigitsMax] = {};
    size_t compose_t9_digit_len_ = 0;
    char compose_t9_pinyin_candidates_[kComposeCandidateMax][kComposeT9PinyinWidth] = {};
    size_t compose_t9_pinyin_candidate_count_ = 0;
    size_t compose_t9_pinyin_candidate_index_ = 0;
    char compose_t9_selected_pinyin_[kComposeT9PinyinWidth] = {};
    platform::ui::gps::GpsState gnss_snapshot_state_{};
    platform::ui::gps::GnssStatus gnss_snapshot_status_{};
    std::array<platform::ui::gps::GnssSatInfo, ::gps::kMaxGnssSats> gnss_snapshot_sats_{};
    size_t gnss_snapshot_count_ = 0;
    uint32_t gnss_snapshot_updated_ms_ = 0;
    uint32_t last_screensaver_render_ms_ = 0;
    bool gnss_snapshot_valid_ = false;
};

} // namespace ui::mono
