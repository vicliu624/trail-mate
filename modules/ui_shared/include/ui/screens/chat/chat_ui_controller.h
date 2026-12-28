/**
 * @file chat_ui_controller.h
 * @brief Public shared Chat UI controller header
 */

#pragma once

#include "chat/domain/chat_types.h"
#include "chat/usecase/chat_service.h"
#include "lvgl.h"
#include "sys/event_bus.h"
#include "ui/chat_ui_runtime.h"
#include "ui/chat_voice_runtime.h"
#include "ui/screens/chat/chat_compose_components.h"
#include "ui/screens/chat/chat_conversation_components.h"
#include "ui/screens/chat/chat_message_list_components.h"
#include "ui/screens/chat/chat_reading.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui_chat_runtime/chat_ui_refresh_sink.h"
#include "ui_lvgl_ux_packs/common/key_verification_modal_renderer.h"
#include "ui_lvgl_ux_packs/common/team_position_picker_renderer.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ui::key_verification
{
class KeyVerificationModel;
struct KeyVerificationSnapshot;
} // namespace ui::key_verification

namespace chat
{
namespace ui
{

enum class ConversationScrollAnchor
{
    Top,
    Bottom
};

// One workspace owns the selected identity and routes every text operation.
// The controller owns the live widgets, presentation scratch and navigation.
class UiController : public IChatUiRefreshSink
{
  public:
    using State = ChatUiState;
    using ListId = ChatMessageListScreen::ListId;
    bool onWorkspaceChanged(::ui::chat::ChatProtocolKind source);
    void onWorkspaceSendResult(bool stored);
    using ExitRequestCallback = void (*)(void*);

    UiController(lv_obj_t* parent,
                 chat::ChatService& service,
                 ::ui::chat::ChatWorkspaceModel& chat_model,
                 ::ui::key_verification::KeyVerificationModel*
                     key_verification_model = nullptr,
                 chat::ChannelId initial_channel = chat::ChannelId::PRIMARY,
                 ExitRequestCallback exit_request = nullptr,
                 void* exit_request_user_data = nullptr);
    ~UiController();

    void init();
    void update();
    void onInput(const sys::InputEvent& event);
    void backToList();
    void handleConversationAction(ChatConversationScreen::ActionIntent intent);
    void handleConversationMessageAction(
        ChatConversationScreen::MessageActionIntent intent,
        ::ui::chat::MessageRef ref);
    void handleComposeAction(ChatComposeScreen::ActionIntent intent);
    void exitToMenu();

    // History and drafts share admission even when navigation starts outside Chat.
    bool openWorkspaceRoute(const ::ui::chat::ConversationRequest& request);

    State getState() const { return state_; }
    bool isReading(const ::ui::chat::ConversationId& target, bool foreground, bool covered) const
    {
        return readingTimeline(target, chat_snapshot_buffer_, state_, conversation_ && conversation_view_loaded_,
                               foreground, covered) &&
               !chat_model_.messageOffset() && chat_model_.selectedConversation() == target && chat_model_.isCurrent(target);
    }
    bool isTeamConversationActive() const
    {
        const auto selected = chat_model_.selectedConversation();
        if (selected.kind != ::ui::chat::ConversationKind::Team) return false;
        const bool latest = state_ == State::Conversation && conversation_view_loaded_ &&
                            !chat_model_.messageOffset() && !chat_snapshot_buffer_.has_newer_messages;
        return (latest || state_ == State::Compose) && chat_model_.isCurrent(selected);
    }
    lv_obj_t* getParent() const { return parent_; }
    void openConversationInfoModal(const chat::ConversationId& conv);
    void handleMessageListAction(ChatMessageListScreen::ActionIntent intent,
                                 const ListId& target);
    void onRuntimeMessageArrived(uint8_t source_protocol) override;
    void onRuntimeSendResult(
        chat::MessageId msg_id,
        bool has_protocol = false,
        chat::MeshProtocol protocol = chat::MeshProtocol::Meshtastic) override;
    void onRuntimeUnreadChanged() override;
    void showKeyVerification(
        const ::ui::key_verification::KeyVerificationSnapshot& snapshot) override;

  private:
    lv_obj_t* parent_;
    // Runtime ownership:
    // ChatService is retained for event processing, Team workflow, key
    // verification, and controller refresh flows. Presentation state is owned
    // by ChatWorkspaceModel and runtime projection ports.
    chat::ChatService& service_;
    ::ui::chat::ChatWorkspaceModel& chat_model_;
    ::ui::key_verification::KeyVerificationModel* key_verification_model_ =
        nullptr;
    State state_;

    std::unique_ptr<ChatMessageListScreen> channel_list_;
    std::unique_ptr<ChatConversationScreen> conversation_;
    std::unique_ptr<ChatComposeScreen> compose_;
    std::unique_ptr<::ui::widgets::ImeWidget> compose_ime_;
    std::unique_ptr<TeamPositionPickerRenderer> team_position_picker_;

    chat::ChannelId current_channel_;
    chat::ConversationId current_conv_;
    std::vector<::ui::chat::ConversationRow> additional_conversations_;
    uint32_t last_scope_refresh_ms_ = 0;
    bool exiting_ = false;
    lv_obj_t* conversation_info_modal_ = nullptr;
    lv_group_t* conversation_info_group_ = nullptr;
    lv_group_t* conversation_info_prev_group_ = nullptr;
    ExitRequestCallback exit_request_ = nullptr;
    void* exit_request_user_data_ = nullptr;

    void switchToChannelList();
    bool showConversation(const ::ui::chat::ConversationRequest& request);
    void returnToConversation();
    bool mesh_bound_ = false;
    std::string conversationTitle() const;
    bool switchToCompose(bool same_conversation = true);
    void appendVoiceMessagesToConversation(ConversationScrollAnchor anchor = ConversationScrollAnchor::Bottom);
    uint64_t currentVoiceProjectionSignature();
    uint64_t currentVoiceListSignature();
    void updateVoiceComposeSession();
    void closeConversationInfoModal(bool restore_group);
    void prepareConversationInfoGroup();
    void restoreConversationInfoGroup();
    void handleSendMessage(const std::string& text);
    void handleComposeSendDone(bool ok, bool timeout);
    void refreshUnreadCounts();
    void refreshUnreadCounts(bool force_reload);
    void cleanupComposeIme();
    void prepareComposeScreen(bool same_conversation);
    bool loadChatSnapshot();
    void syncConversationListFromStore(bool retry_only = false);
    std::string resolveConversationDisplayName(const chat::ConversationId& conv) const;
    void applyConversationListToUi();
    void reloadConversationView();
    void markVisibleConversationRead();
    void openTeamPositionPicker();
    void closeTeamPositionPicker(bool restore_group);
    void updateTeamPositionPickerHint(uint8_t icon_id);
    void onTeamPositionIconSelected(uint8_t icon_id);
    void onTeamPositionCancel();
    bool isTeamPositionPickerOpen() const;
    bool isKeyVerificationModalOpen() const;
    void destroyKeyVerificationModal(bool restore_group);
    void renderKeyVerificationModal(
        const ::ui::key_verification::KeyVerificationSnapshot& snapshot);
    void closeKeyVerificationModal(bool restore_group);
    void submitKeyVerificationInput();
    void trustKeyFromVerificationModal();
    void clearKeyVerificationError();

    KeyVerificationModalRefs key_verify_modal_;
    std::unique_ptr<::ui::widgets::ImeWidget> key_verify_ime_;
    std::vector<chat::ConversationMeta> cached_conversations_;
    // Chat snapshots are large enough to overflow ESP loopTask when copied on
    // the stack during page entry. Reuse controller-owned buffers instead.
    ::ui::chat::ChatWorkspaceSnapshot chat_snapshot_buffer_{};
    static constexpr std::size_t kVoiceProjectionCapacity = 8U;
    ::ui::chat_voice::MessageSummary voice_projection_buffer_[kVoiceProjectionCapacity] = {};
    uint64_t rendered_voice_projection_signature_ = 0U;
    uint64_t rendered_voice_list_signature_ = 0U;
    uint32_t voice_projection_last_poll_ms_ = 0U;
    uint32_t voice_list_last_poll_ms_ = 0U;
    uint32_t voice_hold_started_ms_ = 0U;
    uint32_t voice_hold_last_render_ms_ = 0U;
    bool voice_hold_active_ = false;
    // Only populated on a transient read failure. The frame loop retries
    // those providers alone and never clears a healthy neighbor's projection.
    std::vector<::ui::chat::ChatProtocolKind> retry_list_sources_;
    uint32_t last_list_attempt_ms_ = 0;
    uint32_t last_thread_attempt_ms_ = 0;
    bool conversation_list_dirty_ = true;
    bool conversation_list_loaded_ = false;
    bool conversation_view_loaded_ = false;
    bool receive_status_visible_ = false;

    static void key_verify_submit_event_cb(lv_event_t* e);
    static void key_verify_close_event_cb(lv_event_t* e);
    static void key_verify_trust_event_cb(lv_event_t* e);
    static void conversation_info_close_event_cb(lv_event_t* e);
    static void conversation_info_key_event_cb(lv_event_t* e);
};

} // namespace ui
} // namespace chat
