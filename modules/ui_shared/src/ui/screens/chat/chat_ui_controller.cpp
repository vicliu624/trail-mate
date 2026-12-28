/**
 * @file ui_controller.cpp
 * @brief Chat UI controller implementation
 */

#include "ui/screens/chat/chat_ui_controller.h"
#include "chat/infra/voice/vmp_wire.h"
#include "chat/usecase/contact_service.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "platform/ui/screen_runtime.h"
#include "sys/event_bus.h"
#include "ui/app_runtime.h"
#include "ui/assets/fonts/font_utils.h"
#include "ui/chat_voice_runtime.h"
#include "ui/components/widget_styles.h"
#include "ui/localization.h"
#include "ui/page/page_profile.h"
#include "ui/presentation_sources/communication_providers.h"
#include "ui/presentation_sources/draft_submission.h"
#include "ui/presentation_sources/mesh_conversations.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/chat/chat_protocol_support.h"
#include "ui/ui_common.h"
#include "ui/widgets/ime/ime_widget.h"
#include "ui_lvgl_ux_packs/common/key_verification_modal_renderer.h"
#include "ui_lvgl_ux_packs/common/team_position_picker_renderer.h"
#include "ui_presentation/key_verification/key_verification_model.h"
#include "ui_presentation/map/map_overlay_snapshot.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <utility>

#ifndef CHAT_UI_LOG_ENABLE
#define CHAT_UI_LOG_ENABLE 0
#endif

#if CHAT_UI_LOG_ENABLE
#define CHAT_UI_LOG(...) std::printf(__VA_ARGS__)
#else
#define CHAT_UI_LOG(...)
#endif

namespace chat
{
namespace ui
{

namespace
{
namespace chat_support = chat::ui::support;

// While a local voice worker is encoding or sending, refresh the chat
// projection promptly so the durable outgoing `Sending` bubble is visible as
// soon as it exists.  Idle conversations retain the lower-frequency poll.
constexpr uint32_t kVoiceProjectionBusyPollMs = 150U;
constexpr uint32_t kVoiceProjectionIdlePollMs = 1000U;

void apply_info_label(lv_obj_t* label, bool muted = false)
{
    if (!label)
    {
        return;
    }
    ::ui::components::widget_styles::init_once();
    if (muted)
    {
        ::ui::components::widget_styles::apply_label_muted(label);
    }
    else
    {
        ::ui::components::widget_styles::apply_label_primary(label);
    }
    ::ui::fonts::apply_localized_font(label,
                                      lv_label_get_text(label),
                                      ::ui::fonts::ui_chrome_font());
}

void add_info_row(lv_obj_t* parent, const char* label, const char* value)
{
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(row,
                              lv_color_hex(::ui::theme::widgets::kMainPanelBg),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(row,
                                  lv_color_hex(::ui::theme::widgets::kBorder),
                                  LV_PART_MAIN);
    lv_obj_set_style_radius(row, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(row, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_row(row, 1, LV_PART_MAIN);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* key = lv_label_create(row);
    ::ui::i18n::set_label_text(key, label);
    apply_info_label(key, true);
    lv_obj_set_width(key, LV_PCT(100));
    lv_label_set_long_mode(key, LV_LABEL_LONG_DOT);

    lv_obj_t* val = lv_label_create(row);
    ::ui::i18n::set_label_text_raw(val, value && value[0] != '\0' ? value : "--");
    apply_info_label(val, false);
    lv_obj_set_width(val, LV_PCT(100));
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
}

lv_obj_t* create_info_modal_root(lv_obj_t* parent, lv_obj_t*& backdrop, int width, int height)
{
    lv_obj_t* root_parent = parent ? parent : lv_screen_active();
    if (!root_parent)
    {
        return nullptr;
    }

    lv_obj_t* bg = lv_obj_create(root_parent);
    lv_obj_set_size(bg, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(bg, 0, 0);
    lv_obj_set_style_bg_color(bg,
                              lv_color_hex(::ui::theme::widgets::kTextPrimary),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bg, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_border_width(bg, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(bg, 0, LV_PART_MAIN);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_move_foreground(bg);

    const auto resolved = ::ui::page_profile::resolve_modal_size(width, height, root_parent);
    lv_obj_t* win = lv_obj_create(bg);
    lv_obj_set_size(win, resolved.width, resolved.height);
    lv_obj_center(win);
    lv_obj_set_flex_flow(win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(win,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_color(win,
                              lv_color_hex(::ui::theme::widgets::kSurfaceBg),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(win, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(win, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(win,
                                  lv_color_hex(::ui::theme::widgets::kBorder),
                                  LV_PART_MAIN);
    lv_obj_set_style_radius(win, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(win, ::ui::page_profile::resolve_modal_pad(), LV_PART_MAIN);
    lv_obj_set_style_pad_row(win, 4, LV_PART_MAIN);
    lv_obj_clear_flag(win, LV_OBJ_FLAG_SCROLLABLE);
    backdrop = bg;
    return win;
}

chat::ConversationMeta conversationMetaFromSnapshotRow(
    const ::ui::chat::ConversationRow& row)
{
    chat::ConversationMeta meta;
    if (!chat_presentation_adapters::toCoreConversationId(row.id, meta.id))
    {
        return meta;
    }
    meta.name = row.title.c_str();
    meta.preview = row.subtitle.c_str();
    meta.unread = static_cast<int>(row.unread_count);
    meta.last_timestamp = row.last_timestamp;
    return meta;
}

::ui::map::MapOverlaySnapshot buildConversationLocationOverlay(
    const ::ui::chat::ChatWorkspaceSnapshot& snapshot)
{
    ::ui::map::MapOverlaySnapshot overlay{};
    overlay.header.valid = true;
    overlay.header.version = 1;

    for (size_t i = 0; i < snapshot.location_participant_count; ++i)
    {
        if (overlay.item_count >= ::ui::map::MapOverlaySnapshot::kMaxItems)
        {
            overlay.truncated = true;
            break;
        }

        const auto& participant = snapshot.location_participants[i];
        if (!participant.valid)
        {
            continue;
        }

        auto& item = overlay.items[overlay.item_count++];
        item.kind = participant.self
                        ? ::ui::map::MapOverlayKind::CurrentPosition
                        : ::ui::map::MapOverlayKind::TeamMember;
        item.style = participant.self
                         ? ::ui::map::MapOverlayStyle::OwnPosition
                         : ::ui::map::MapOverlayStyle::Team;
        item.point.valid = true;
        item.point.lat = participant.lat;
        item.point.lon = participant.lon;
        item.stable_id = participant.symbol_only ? i + 1 : participant.node_id;
        item.visible = true;
        if (!participant.symbol_only) ::ui::copyText(item.label, participant.label.c_str());
    }

    overlay.truncated =
        overlay.truncated || snapshot.location_participants_truncated;
    return overlay;
}

bool voiceMessageMatchesConversation(
    const ::ui::chat_voice::MessageSummary& summary,
    const ::ui::chat_voice::SendRequest& conversation)
{
    return ::ui::chat_voice::matchesConversation(summary, conversation);
}

uint32_t presentationRowTimestamp(const ::ui::chat::MessageRow& row)
{
    const char* const timestamp = row.time_label.c_str();
    if (!timestamp || timestamp[0] == '\0')
    {
        return 0U;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(timestamp, &end, 10);
    return end != timestamp && end && *end == '\0'
               ? static_cast<uint32_t>(parsed)
               : 0U;
}

void applyConversationProjection(
    const ::ui::chat::ChatWorkspaceSnapshot& snapshot,
    const ::ui::chat_voice::MessageSummary* voice_messages,
    std::size_t voice_count,
    const ::ui::chat_voice::SendRequest& voice_conversation,
    ChatConversationScreen& conversation,
    ConversationScrollAnchor scroll_anchor = ConversationScrollAnchor::Bottom)
{
    const uint32_t started_ms = lv_tick_get();
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot begin messages=%u offset=%u total=%u older=%u newer=%u anchor=%u\n",
                static_cast<unsigned>(snapshot.message_count),
                static_cast<unsigned>(snapshot.message_offset),
                static_cast<unsigned>(snapshot.message_total_count),
                snapshot.has_older_messages ? 1U : 0U,
                snapshot.has_newer_messages ? 1U : 0U,
                static_cast<unsigned>(scroll_anchor));
    conversation.clearMessages();
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot clear_done elapsed_ms=%lu\n",
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    std::size_t text_index = 0U;
    std::size_t voice_cursor = voice_count;
    const auto next_voice = [&]() -> const ::ui::chat_voice::MessageSummary*
    {
        while (voice_messages && voice_cursor > 0U)
        {
            const auto& candidate = voice_messages[--voice_cursor];
            if (voiceMessageMatchesConversation(candidate, voice_conversation))
            {
                return &candidate;
            }
        }
        return nullptr;
    };
    const ::ui::chat_voice::MessageSummary* voice = next_voice();
    while (text_index < snapshot.message_count || voice)
    {
        const bool emit_voice = voice &&
                                (text_index == snapshot.message_count ||
                                 (voice->received_at_seconds != 0U &&
                                  presentationRowTimestamp(snapshot.messages[text_index]) != 0U &&
                                  voice->received_at_seconds <
                                      presentationRowTimestamp(snapshot.messages[text_index])));
        if (emit_voice)
        {
            CHAT_UI_LOG("[ChatUiTrace][VMP] stage=apply_voice local_id=%llu outgoing=%u delivery=%u duration_ms=%u\n",
                        static_cast<unsigned long long>(voice->local_id),
                        voice->outgoing ? 1U : 0U,
                        static_cast<unsigned>(voice->delivery),
                        static_cast<unsigned>(voice->duration_ms));
#if !defined(ARDUINO_T_WATCH_S3)
            conversation.addVoiceMessage(*voice);
#endif
            voice = next_voice();
            continue;
        }

        const uint32_t item_started_ms = lv_tick_get();
        const auto& row = snapshot.messages[text_index];
        CHAT_UI_LOG("[ChatUiTrace] stage=apply_message begin index=%u local_id=%llu protocol_id=%lu outgoing=%u delivery=%u text_len=%u\n",
                    static_cast<unsigned>(text_index),
                    static_cast<unsigned long long>(row.ref.local_id),
                    static_cast<unsigned long>(row.ref.protocol_id),
                    row.outgoing ? 1U : 0U,
                    static_cast<unsigned>(row.delivery),
                    static_cast<unsigned>(std::strlen(row.text.c_str())));
        conversation.addMessage(row);
        CHAT_UI_LOG("[ChatUiTrace] stage=apply_message done index=%u elapsed_ms=%lu total_elapsed_ms=%lu\n",
                    static_cast<unsigned>(text_index),
                    static_cast<unsigned long>(lv_tick_elaps(item_started_ms)),
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
        ++text_index;
    }
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot messages_done elapsed_ms=%lu\n",
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    conversation.setHistoryPaging(snapshot.has_older_messages,
                                  snapshot.has_newer_messages,
                                  snapshot.message_offset,
                                  snapshot.message_total_count);
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot paging_done elapsed_ms=%lu\n",
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
#if !defined(ARDUINO_T_WATCH_S3)
    conversation.setLocationOverlay(buildConversationLocationOverlay(snapshot));
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot location_done participants=%u elapsed_ms=%lu\n",
                static_cast<unsigned>(snapshot.location_participant_count),
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    if (scroll_anchor == ConversationScrollAnchor::Top)
    {
        conversation.scrollToTop();
    }
    else
    {
        conversation.scrollToBottom();
    }
#else
    // The watch chat pack intentionally has no map overlay or top-anchor API.
    // Its compact list always returns to the latest visible message after a refresh.
    (void)scroll_anchor;
    conversation.scrollToBottom();
#endif
    CHAT_UI_LOG("[ChatUiTrace] stage=apply_snapshot end elapsed_ms=%lu\n",
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
}

void applySnapshotMessagesToConversation(
    const ::ui::chat::ChatWorkspaceSnapshot& snapshot,
    ChatConversationScreen& conversation,
    ConversationScrollAnchor scroll_anchor = ConversationScrollAnchor::Bottom)
{
    applyConversationProjection(snapshot,
                                nullptr,
                                0U,
                                {},
                                conversation,
                                scroll_anchor);
}

void applySnapshotAndVoiceMessagesToConversation(
    const ::ui::chat::ChatWorkspaceSnapshot& snapshot,
    const ::ui::chat_voice::MessageSummary* voice_messages,
    std::size_t voice_count,
    const ::ui::chat_voice::SendRequest& voice_conversation,
    ChatConversationScreen& conversation,
    ConversationScrollAnchor scroll_anchor = ConversationScrollAnchor::Bottom)
{
    applyConversationProjection(snapshot,
                                voice_messages,
                                voice_count,
                                voice_conversation,
                                conversation,
                                scroll_anchor);
}

const char* key_verification_action_failure_message(::ui::UiActionResult result)
{
    if (result.failure == ::ui::UiActionFailure::NotReady)
    {
        return "Key verification unavailable";
    }
    if (result.failure == ::ui::UiActionFailure::Unsupported)
    {
        return "Key verification unsupported";
    }
    if (result.failure == ::ui::UiActionFailure::InvalidInput)
    {
        return "Key verification unavailable";
    }
    return "Key verification failed";
}

void handle_message_list_action(chat::ui::ChatMessageListScreen::ActionIntent intent,
                                const UiController::ListId& conv,
                                void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (!controller)
    {
        return;
    }
    controller->handleMessageListAction(intent, conv);
}

void handle_conversation_action(chat::ui::ChatConversationScreen::ActionIntent intent, void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (controller)
    {
        controller->handleConversationAction(intent);
    }
}

void handle_conversation_message_action(
    chat::ui::ChatConversationScreen::MessageActionIntent intent,
    ::ui::chat::MessageRef ref,
    void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (controller)
    {
        controller->handleConversationMessageAction(intent, ref);
    }
}

void handle_compose_back(void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (controller)
    {
        controller->handleComposeAction(chat::ui::ChatComposeScreen::ActionIntent::Cancel);
    }
}

void handle_compose_action(chat::ui::ChatComposeScreen::ActionIntent intent, void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (controller)
    {
        controller->handleComposeAction(intent);
    }
}

void handle_conversation_back(void* user_data)
{
    auto* controller = static_cast<UiController*>(user_data);
    if (controller)
    {
        controller->backToList();
    }
}
} // namespace

UiController::UiController(lv_obj_t* parent,
                           chat::ChatService& service,
                           ::ui::chat::ChatWorkspaceModel& chat_model,
                           ::ui::key_verification::KeyVerificationModel*
                               key_verification_model,
                           chat::ChannelId initial_channel,
                           ExitRequestCallback exit_request,
                           void* exit_request_user_data)
    : parent_(parent), service_(service), chat_model_(chat_model),
      key_verification_model_(key_verification_model),
      state_(State::ChannelList),
      current_channel_(initial_channel),
      current_conv_(chat::ConversationId(initial_channel, 0, chat_support::active_mesh_protocol())),
      exit_request_(exit_request), exit_request_user_data_(exit_request_user_data)
{
}

UiController::~UiController()
{
    closeTeamPositionPicker(false);
    team_position_picker_.reset();
    closeKeyVerificationModal(false);
    closeConversationInfoModal(false);
    service_.setModelEnabled(false);
    channel_list_.reset();
    conversation_.reset();
    cleanupComposeIme();
    compose_.reset();
}

void UiController::cleanupComposeIme()
{
    if (compose_ime_)
    {
        compose_ime_->detach();
        compose_ime_.reset();
    }
}

void UiController::init()
{
    TeamPositionPickerRenderer::Callbacks callbacks;
    callbacks.on_icon_selected = [](void* user_data, uint8_t icon_id)
    {
        auto* controller = static_cast<UiController*>(user_data);
        if (controller)
        {
            controller->onTeamPositionIconSelected(icon_id);
        }
    };
    callbacks.on_cancel = [](void* user_data)
    {
        auto* controller = static_cast<UiController*>(user_data);
        if (controller)
        {
            controller->onTeamPositionCancel();
        }
    };
    callbacks.user_data = this;
    team_position_picker_.reset(
        new TeamPositionPickerRenderer(parent_, callbacks));
    switchToChannelList();
}

void UiController::update()
{
    // Eventless sources declare a refresh period at composition. A revoked
    // conversation must not be silently replaced by the newly active one.
    if ((state_ == State::Conversation || state_ == State::Compose) && !ui_is_overlay_active())
    {
        const auto period = chat_model_.refreshPeriod();
        if (period && lv_tick_elaps(last_scope_refresh_ms_) >= period)
        {
            last_scope_refresh_ms_ = lv_tick_get();
            const auto selected = chat_model_.selectedConversation();
            if (!chat_model_.isCurrent(selected))
            {
                conversation_list_dirty_ = true;
                switchToChannelList();
                return;
            }
            if (conversation_) (void)onWorkspaceChanged(selected.protocol);
        }
    }

    // Voice attachments do not pass through the text-event bus. Poll their
    // fixed metadata projection while the list is visible so received clips
    // create/update an IM thread preview and unread count even before that
    // thread is opened.
    if (channel_list_ && ::ui::chat_voice::isAvailable() &&
        lv_tick_elaps(voice_list_last_poll_ms_) >= kVoiceProjectionIdlePollMs)
    {
        voice_list_last_poll_ms_ = lv_tick_get();
        const uint64_t signature = currentVoiceListSignature();
        if (signature != rendered_voice_list_signature_)
        {
            rendered_voice_list_signature_ = signature;
            conversation_list_dirty_ = true;
            CHAT_UI_LOG("[ChatUiTrace][VMP] conversation_list_refresh signature=%llu\n",
                        static_cast<unsigned long long>(signature));
        }
    }
    // Refresh UI only when an event or the typed attachment projection marks
    // the conversation list dirty.
    if (channel_list_ && (conversation_list_dirty_ ||
                          (!retry_list_sources_.empty() && lv_tick_elaps(last_list_attempt_ms_) >= 500)))
        refreshUnreadCounts(false);
    updateVoiceComposeSession();
    if (state_ == State::Conversation && conversation_ &&
        !conversation_view_loaded_ && lv_tick_elaps(last_thread_attempt_ms_) >= 500)
    {
        // A visible thread has its own projection state. Do not let a
        // temporary not-ready result during page entry become a permanent
        // empty message list just because the conversation list has loaded.
        reloadConversationView();
    }
    if (state_ == State::Conversation && conversation_ && mesh_bound_ &&
        ::ui::chat_voice::isAvailable() && chat_model_.messageOffset() == 0)
    {
        const uint32_t projection_poll_ms = ::ui::chat_voice::isOutboundActive()
                                                ? kVoiceProjectionBusyPollMs
                                                : kVoiceProjectionIdlePollMs;
        if (lv_tick_elaps(voice_projection_last_poll_ms_) >= projection_poll_ms)
        {
            voice_projection_last_poll_ms_ = lv_tick_get();
            if (currentVoiceProjectionSignature() != rendered_voice_projection_signature_)
            {
                reloadConversationView();
            }
        }
    }
    const auto receive = mesh::receiveProgress();
    if (state_ == State::Conversation && conversation_ &&
        mesh_bound_ && (receive.active || receive_status_visible_))
    {
        const auto status = receive.active ? ::ui::i18n::format("RX %d%% C:cancel", std::max(0, static_cast<int>(receive.progress_percent)))
                                           : std::string{};
        const auto title = conversationTitle();
        conversation_->setHeaderText(title.c_str(), status.c_str());
        receive_status_visible_ = receive.active;
    }
}

void UiController::handleMessageListAction(
    ChatMessageListScreen::ActionIntent intent,
    const ListId& target)
{
    using Intent = ChatMessageListScreen::ActionIntent;
    if (intent == Intent::Back)
    {
        exitToMenu();
        return;
    }
    if (intent == Intent::SelectConversation)
    {
        if (!openWorkspaceRoute({target}))
            ::ui::feedback::show_notice("Chat destination unavailable", 2000);
        return;
    }
#if !defined(ARDUINO_T_WATCH_S3)
    using Command = ::ui::chat::ConversationCommand;
    if (!channel_list_) return;
    switch (intent)
    {
    case Intent::ShowInfo:
        if (!chat_model_.invoke(target, Command::Details).ok)
            ::ui::feedback::show_notice("Chat destination unavailable", 1800);
        break;
    case Intent::PingDestination:
        if (!chat_model_.invoke(target, Command::Ping).ok)
            ::ui::feedback::show_notice("Ping unavailable", 1800);
        break;
    case Intent::DeleteConversation:
        closeConversationInfoModal(true);
        if (!chat_model_.invoke(target, Command::DeleteHistory).ok)
        {
            ::ui::feedback::show_notice("Delete failed", 2000);
            return;
        }
        refreshUnreadCounts();
        ::ui::feedback::show_notice("Chat deleted", 1400);
        break;
    default:
        return;
    }
#endif
}

void UiController::backToList()
{
    switchToChannelList();
}

void UiController::onInput(const sys::InputEvent& event)
{
    switch (state_)
    {
    case State::ChannelList:
        if (event.input_type == sys::InputEvent::RotaryTurn)
        {
            // Handle rotary navigation
            // (Implementation depends on rotary event details)
        }
        else if (event.input_type == sys::InputEvent::RotaryPress)
        {
#if !defined(ARDUINO_T_WATCH_S3)
            if (channel_list_)
            {
                (void)channel_list_->openSelectedActionMenu();
            }
#endif
        }
        else if (event.input_type == sys::InputEvent::KeyPress && event.value == 27)
        {
            // ESC - return to main menu (handled by parent)
        }
        break;

    case State::Conversation:
        if (mesh_bound_ && event.input_type == sys::InputEvent::KeyPress &&
            (event.value == 'c' || event.value == 'C') &&
            mesh::receiveProgress().active)
        {
            const bool cancelled = mesh::cancelIncoming();
            ::ui::feedback::show_notice(
                cancelled ? "Incoming message cancelled"
                          : "Unable to cancel incoming message",
                1600);
        }
        else if (event.input_type == sys::InputEvent::KeyPress && event.value == 27)
        {
            // ESC - return to channel list
            switchToChannelList();
        }
        break;

    case State::Compose:
        if (event.input_type == sys::InputEvent::KeyPress && event.value == 27)
        {
            handleComposeAction(ChatComposeScreen::ActionIntent::Cancel);
        }
        break;

    default:
        break;
    }
}

void UiController::onRuntimeMessageArrived(uint8_t source_protocol)
{
    if (source_protocol && source_protocol != static_cast<uint8_t>(service_.getActiveProtocol())) return;
    // Native event IDs alone do not identify a row across providers.
    conversation_list_dirty_ = true;
    if (mesh_bound_) (void)onWorkspaceChanged(chat_model_.selectedConversation().protocol);
    refreshUnreadCounts(false);
}

void UiController::onRuntimeSendResult(chat::MessageId, bool has_protocol, chat::MeshProtocol protocol)
{
    if (has_protocol && protocol != service_.getActiveProtocol()) return;
    conversation_list_dirty_ = true;
    if (mesh_bound_) (void)onWorkspaceChanged(chat_model_.selectedConversation().protocol);
}

void UiController::onRuntimeUnreadChanged()
{
    conversation_list_dirty_ = true;
    refreshUnreadCounts(false);
}

bool UiController::onWorkspaceChanged(::ui::chat::ChatProtocolKind source)
{
    conversation_list_dirty_ = true;
    const auto target = chat_model_.selectedConversation();
    if (!conversation_ || target.protocol != source || chat_model_.messageOffset() != 0) return true;

    // A receipt may change an older visible row. Compare scoped identifiers,
    // without copying bodies, attachments or allocating another workspace.
    const auto& snapshot = chat_snapshot_buffer_;
    const auto previous_count = snapshot.message_count;
    struct Visible
    {
        ::ui::chat::MessageRef ref;
        uint32_t sender;
        ::ui::chat::MessageDeliveryState delivery;
        bool outgoing;
    };
    Visible previous[::ui::chat::ChatWorkspaceSnapshot::kMaxMessages]{};
    for (size_t i = 0; i < previous_count; ++i)
    {
        const auto& row = snapshot.messages[i];
        previous[i] = {row.ref, row.sender_node_id, row.delivery, row.outgoing};
    }
    if (!loadChatSnapshot())
    {
        conversation_view_loaded_ = false;
        last_thread_attempt_ms_ = lv_tick_get();
        return false;
    }
    if (!conversation_view_loaded_)
    {
        reloadConversationView();
        return conversation_view_loaded_;
    }
    bool changed = previous_count != snapshot.message_count;
    bool incoming = false;
    for (size_t i = 0; i < snapshot.message_count; ++i)
    {
        const auto& row = snapshot.messages[i];
        const auto& old = previous[i];
        const communication::business::Message before{old.ref, target, old.outgoing, false, old.sender};
        const bool same = row.sameRecord(before);
        changed |= !same || old.delivery != row.delivery || old.ref.protocol_id != row.ref.protocol_id;
        incoming |= !same && !row.outgoing;
    }
    if (changed)
    {
        appendVoiceMessagesToConversation();
        conversation_view_loaded_ = true;
        if (incoming) markVisibleConversationRead();
    }
#if !defined(ARDUINO_T_WATCH_S3)
    else conversation_->setLocationOverlay(buildConversationLocationOverlay(snapshot));
#endif
    return true;
}

void UiController::onWorkspaceSendResult(bool stored)
{
    if (state_ != State::Compose) return;
    if (!stored)
    {
        ::ui::feedback::show_notice("Message request rejected", 2000);
        return;
    }
    handleComposeSendDone(true, false);
}

void UiController::showKeyVerification(
    const ::ui::key_verification::KeyVerificationSnapshot& snapshot)
{
    renderKeyVerificationModal(snapshot);
}

void UiController::switchToChannelList()
{
    closeConversationInfoModal(true);
    closeTeamPositionPicker(true);
    state_ = State::ChannelList;
    chat_model_.cancelPending();
    mesh_bound_ = false;
    CHAT_UI_LOG("[UiController] switchToChannelList: parent=%p active=%p sleeping=%d\n",
                parent_, lv_screen_active(), platform::ui::screen::is_sleeping() ? 1 : 0);
    if (lv_obj_t* active = lv_screen_active())
    {
        CHAT_UI_LOG("[UiController] switchToChannelList active child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(active));
    }
    if (parent_)
    {
        CHAT_UI_LOG("[UiController] switchToChannelList parent child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(parent_));
    }

    if (conversation_)
    {
        conversation_.reset();
    }
    if (compose_)
    {
        cleanupComposeIme();
        compose_.reset();
    }

    if (!channel_list_)
    {
        channel_list_.reset(new ChatMessageListScreen(parent_));
#if !defined(ARDUINO_T_WATCH_S3)
        channel_list_->bindWorkspace(chat_model_);
#endif
        channel_list_->setActionCallback(handle_message_list_action, this);
    }

    service_.setModelEnabled(true);
    // The attachment projection has no text-event-bus notification. Force a
    // fixed-summary merge on return so clips received while a thread was open
    // are visible in the list immediately, not after its one-second poll.
    if (::ui::chat_voice::isAvailable())
    {
        conversation_list_dirty_ = true;
    }
    refreshUnreadCounts(false);
}

std::string UiController::conversationTitle() const
{
    if (!mesh_bound_) return chat_snapshot_buffer_.workspace_title.c_str();
    return "[" + std::string(mesh::protocol_short_label(current_conv_.protocol)) + "] " +
           resolveConversationDisplayName(current_conv_);
}

void UiController::returnToConversation()
{
    chat_model_.cancelPending();
    const auto target = chat_model_.selectedConversation();
    if (!chat_model_.isCurrent(target))
    {
        switchToChannelList();
        return;
    }
    if (!showConversation({target})) switchToChannelList();
}

bool UiController::showConversation(const ::ui::chat::ConversationRequest& request)
{
    const bool changed = request.id != chat_model_.selectedConversation();
    if (!chat_model_.open(request).ok) return false;
    chat::ConversationId conv;
    const bool mesh = chat_presentation_adapters::toCoreConversationId(request.id, conv);
    if (changed) conversation_.reset();
    const uint32_t started_ms = lv_tick_get();
    CHAT_UI_LOG("[ChatUiTrace] stage=switch_conversation begin state=%u protocol=%u channel=%u peer=%08lX team=%u compose=%p conversation=%p\n",
                static_cast<unsigned>(state_),
                static_cast<unsigned>(conv.protocol),
                static_cast<unsigned>(conv.channel),
                static_cast<unsigned long>(conv.peer),
                request.id.kind == ::ui::chat::ConversationKind::Team ? 1U : 0U,
                compose_.get(),
                conversation_.get());
    closeConversationInfoModal(true);
    closeTeamPositionPicker(true);
    state_ = State::Conversation;
    current_channel_ = conv.channel;
    current_conv_ = conv;
    mesh_bound_ = mesh;
    conversation_view_loaded_ = false;
    CHAT_UI_LOG("[UiController] switchToConversation: parent=%p active=%p sleeping=%d conv_peer=%08lX\n",
                parent_, lv_screen_active(), platform::ui::screen::is_sleeping() ? 1 : 0,
                (unsigned long)conv.peer);
    if (lv_obj_t* active = lv_screen_active())
    {
        CHAT_UI_LOG("[UiController] switchToConversation active child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(active));
    }
    if (parent_)
    {
        CHAT_UI_LOG("[UiController] switchToConversation parent child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(parent_));
    }

    if (channel_list_)
    {
        channel_list_.reset();
    }
    if (compose_)
    {
        CHAT_UI_LOG("[ChatUiTrace] stage=switch_conversation compose_cleanup begin elapsed_ms=%lu\n",
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
        cleanupComposeIme();
        compose_.reset();
        CHAT_UI_LOG("[ChatUiTrace] stage=switch_conversation compose_cleanup done elapsed_ms=%lu\n",
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    }

#if defined(ARDUINO_T_WATCH_S3)
    if (mesh_bound_ && request.id.kind == ::ui::chat::ConversationKind::Channel &&
        conv.channel == chat::ChannelId::PRIMARY && loadChatSnapshot() &&
        chat_snapshot_buffer_.selected_conversation == request.id &&
        !chat_snapshot_buffer_.message_count && !chat_snapshot_buffer_.message_total_count &&
        chat_snapshot_buffer_.composer_enabled)
    {
        if (switchToCompose()) return true;
    }
#endif

    if (!conversation_)
    {
        CHAT_UI_LOG("[ChatUiTrace] stage=switch_conversation create_screen begin elapsed_ms=%lu\n",
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
        conversation_.reset(new ChatConversationScreen(parent_, conv));
        conversation_->setActionCallback(handle_conversation_action, this);
        conversation_->setMessageActionCallback(handle_conversation_message_action, this);
        conversation_->setBackCallback(handle_conversation_back, this);
        CHAT_UI_LOG("[ChatUiTrace] stage=switch_conversation create_screen done valid=%u elapsed_ms=%lu\n",
                    conversation_ ? 1U : 0U,
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    }
    else
    {
        conversation_->setMessageActionCallback(handle_conversation_message_action, this);
    }
    last_scope_refresh_ms_ = lv_tick_get();
    reloadConversationView();
    return true;
}

bool UiController::switchToCompose(bool same_conversation)
{
    const auto target = chat_model_.selectedConversation();
    const auto actions = chat_model_.actions(target);
    if (!actions.compose)
    {
        ::ui::feedback::show_notice("Reply disabled for this protocol", 2000);
        return false;
    }
    chat::ConversationId conv;
    mesh_bound_ = chat_presentation_adapters::toCoreConversationId(target, conv);
    closeConversationInfoModal(true);
    closeTeamPositionPicker(true);
    state_ = State::Compose;
    current_channel_ = conv.channel;
    current_conv_ = conv;
    CHAT_UI_LOG("[UiController] switchToCompose: parent=%p active=%p sleeping=%d conv_peer=%08lX\n",
                parent_, lv_screen_active(), platform::ui::screen::is_sleeping() ? 1 : 0,
                (unsigned long)conv.peer);
    if (lv_obj_t* active = lv_screen_active())
    {
        CHAT_UI_LOG("[UiController] switchToCompose active child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(active));
    }
    if (parent_)
    {
        CHAT_UI_LOG("[UiController] switchToCompose parent child count=%u\n",
                    (unsigned)lv_obj_get_child_cnt(parent_));
    }

    if (channel_list_)
    {
        channel_list_.reset();
    }
    if (conversation_)
    {
        conversation_.reset();
    }

    prepareComposeScreen(same_conversation);
#if !defined(ARDUINO_T_WATCH_S3)
    compose_->setMaxInputBytes(actions.max_text_bytes);
#endif
    const auto title = actions.compose_title.c_str()[0]
                           ? std::string(actions.compose_title.c_str())
                           : conversationTitle();
    compose_->setHeaderText(title.c_str(), nullptr);
#if !defined(ARDUINO_T_WATCH_S3)
    if (actions.voice) compose_->setVoiceButton(::ui::i18n::tr("Voice"), true);
    else
#endif
        compose_->setPositionButton(actions.share_location ? "Position" : nullptr, actions.share_location);
    return true;
}

// Keep the screen construction in the caller's stack frame on ESP.
[[gnu::always_inline]] inline void UiController::prepareComposeScreen(bool same_conversation)
{
    // Pending actions and text belong to one conversation. Reuse its widget
    // tree on repeated entry, but retire it before changing the recipient.
    if (compose_ && compose_->getObj() && same_conversation) return;
    cleanupComposeIme();
    compose_.reset();
    compose_.reset(new ChatComposeScreen(parent_, current_conv_, chat_model_.selectedConversation().kind));
    compose_->setActionCallback(handle_compose_action, this);
    compose_->setBackCallback(handle_compose_back, this);
    auto* content = compose_->getContent();
    auto* textarea = compose_->getTextarea();
    if (content && textarea)
    {
        compose_ime_.reset(new ::ui::widgets::ImeWidget());
        compose_ime_->init(content, textarea);
        compose_->attachImeWidget(compose_ime_.get());
    }
}

bool UiController::openWorkspaceRoute(const ::ui::chat::ConversationRequest& request)
{
    // External navigation cannot discard a draft, swallow a verification
    // prompt or retarget a pending command.
    if (exiting_ || compose_ || isKeyVerificationModalOpen() || conversation_info_modal_ ||
        chat_model_.pendingSubmission() || (!channel_list_ && !conversation_)) return false;
    if (request.mode == ::ui::chat::ConversationMode::History) return showConversation(request);
    const bool same_conversation = request.id == chat_model_.selectedConversation();
    if (!channel_list_ || !chat_model_.open(request).ok) return false;
    // Hydrate an auxiliary title without advancing the read cursor.
    chat::ConversationId native;
    if (!chat_presentation_adapters::toCoreConversationId(request.id, native) && !loadChatSnapshot()) return false;
    return switchToCompose(same_conversation);
}

void UiController::prepareConversationInfoGroup()
{
    if (!conversation_info_group_)
    {
        conversation_info_group_ = lv_group_create();
        if (!conversation_info_group_) return;
    }
    lv_group_remove_all_objs(conversation_info_group_);
    conversation_info_prev_group_ = lv_group_get_default();
    set_default_group(conversation_info_group_);
}

void UiController::restoreConversationInfoGroup()
{
    if (conversation_info_prev_group_)
    {
        set_default_group(conversation_info_prev_group_);
    }
    conversation_info_prev_group_ = nullptr;
}

void UiController::closeConversationInfoModal(bool restore_group)
{
    if (conversation_info_modal_)
    {
        auto* closing = conversation_info_modal_;
        conversation_info_modal_ = nullptr;
        lv_obj_del(closing);
    }
    if (restore_group)
    {
        restoreConversationInfoGroup();
    }
    else if (conversation_info_prev_group_)
    {
        set_default_group(conversation_info_prev_group_);
        conversation_info_prev_group_ = nullptr;
    }
    if (conversation_info_group_ && !restore_group)
    {
        lv_group_del(conversation_info_group_);
        conversation_info_group_ = nullptr;
        conversation_info_prev_group_ = nullptr;
    }
}

void UiController::conversation_info_close_event_cb(lv_event_t* e)
{
    auto* controller = static_cast<UiController*>(lv_event_get_user_data(e));
    if (!controller)
    {
        return;
    }
    controller->closeConversationInfoModal(true);
}

void UiController::conversation_info_key_event_cb(lv_event_t* e)
{
    auto* controller = static_cast<UiController*>(lv_event_get_user_data(e));
    if (!controller || lv_event_get_code(e) != LV_EVENT_KEY)
    {
        return;
    }
    const uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_ESC || key == LV_KEY_BACKSPACE)
    {
        controller->closeConversationInfoModal(true);
        lv_event_stop_processing(e);
    }
}

void UiController::openConversationInfoModal(const chat::ConversationId& conv)
{
    if (conversation_info_modal_)
    {
        closeConversationInfoModal(true);
    }

    const auto display_name = mesh::base_conversation_name(conv);
    prepareConversationInfoGroup();
    if (!conversation_info_group_) return;
    lv_obj_t* win = create_info_modal_root(parent_, conversation_info_modal_, 288, 214);
    if (!win)
    {
        closeConversationInfoModal(true);
        return;
    }
    lv_obj_add_event_cb(conversation_info_modal_,
                        conversation_info_key_event_cb,
                        LV_EVENT_KEY,
                        this);

    lv_obj_t* title = lv_label_create(win);
    ::ui::i18n::set_label_text_raw(title, display_name.c_str());
    apply_info_label(title, false);
    lv_obj_set_width(title, LV_PCT(100));
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    lv_obj_t* content = lv_obj_create(win);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_height(content, 0);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(content, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(content, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(content, 3, LV_PART_MAIN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(content, conversation_info_key_event_cb, LV_EVENT_KEY, this);

    mesh::visitDetails(conv, [content](const char* label, const char* value)
                       { add_info_row(content, label, value); });

    lv_obj_t* close_btn = lv_btn_create(win);
    lv_obj_set_size(close_btn,
                    ::ui::page_profile::resolve_control_button_min_width(),
                    ::ui::page_profile::resolve_control_button_height());
    ::ui::components::widget_styles::apply_btn_basic(close_btn);
    lv_obj_set_style_bg_color(close_btn,
                              lv_color_hex(::ui::theme::widgets::kAccent),
                              LV_PART_MAIN);
    lv_obj_t* close_label = lv_label_create(close_btn);
    ::ui::i18n::set_label_text(close_label, "Close");
    apply_info_label(close_label, false);
    lv_obj_center(close_label);
    lv_obj_add_event_cb(close_btn,
                        conversation_info_close_event_cb,
                        LV_EVENT_CLICKED,
                        this);
    lv_obj_add_event_cb(close_btn,
                        conversation_info_key_event_cb,
                        LV_EVENT_KEY,
                        this);

    lv_group_add_obj(conversation_info_group_, content);
    lv_group_add_obj(conversation_info_group_, close_btn);
    lv_group_focus_obj(close_btn);
}

void UiController::handleSendMessage(const std::string& text)
{
    if (::ui::presentation_sources::submitDraft(chat_model_, text.c_str()) ==
        ::ui::presentation_sources::DraftOutcome::Accepted)
        handleComposeSendDone(true, false);
}

void UiController::handleComposeSendDone(bool ok, bool timeout)
{
    CHAT_UI_LOG("[ChatUiTrace] stage=compose_send_done begin ok=%u timeout=%u state=%u\n",
                ok ? 1U : 0U,
                timeout ? 1U : 0U,
                static_cast<unsigned>(state_));
    if (state_ == State::Compose && ok && !timeout)
    {
        returnToConversation();
        CHAT_UI_LOG("[ChatUiTrace] stage=compose_send_done switched state=%u\n",
                    static_cast<unsigned>(state_));
        return;
    }
    CHAT_UI_LOG("[ChatUiTrace] stage=compose_send_done skipped reason=state state=%u\n",
                static_cast<unsigned>(state_));
}

void UiController::refreshUnreadCounts()
{
    refreshUnreadCounts(true);
}

void UiController::refreshUnreadCounts(const bool force_reload)
{
    if (!channel_list_)
    {
        return;
    }

    if (force_reload || conversation_list_dirty_ || !retry_list_sources_.empty())
    {
        syncConversationListFromStore(!force_reload && !conversation_list_dirty_);
    }
    applyConversationListToUi();
}

void UiController::syncConversationListFromStore(bool retry_only)
{
    last_list_attempt_ms_ = lv_tick_get();
    conversation_list_dirty_ = false;
    const auto refresh = [&](::ui::chat::ChatProtocolKind protocol)
    {
        return !retry_only || std::find(retry_list_sources_.begin(), retry_list_sources_.end(), protocol) != retry_list_sources_.end();
    };
    std::vector<::ui::chat::ChatProtocolKind> failed;
    const auto active = service_.getActiveProtocol();
    const auto primary = chat_presentation_adapters::mapProtocol(active);
    if (refresh(primary))
    {
        std::vector<chat::ConversationMeta> next;
        const bool loaded = chat_model_.visitConversations(primary, chat_snapshot_buffer_,
                                                           [&next](const ::ui::chat::ConversationRow& row)
                                                           {
                                                               auto meta = conversationMetaFromSnapshotRow(row);
                                                               if (chat_presentation_adapters::toUiConversationId(meta.id) != row.id) return false;
                                                               next.push_back(std::move(meta));
                                                               return true;
                                                           });
        if (loaded)
        {
            const auto voice_count = ::ui::chat_voice::isAvailable()
                                         ? ::ui::chat_voice::listMessages(voice_projection_buffer_, kVoiceProjectionCapacity)
                                         : 0U;
            ::ui::chat_voice::mergeConversations(
                static_cast<uint8_t>(active), voice_projection_buffer_, voice_count, next,
                [active](uint8_t channel, uint32_t peer)
                { return chat::ConversationId(static_cast<chat::ChannelId>(channel), peer, active); },
                [](const auto& voice)
                { return ::ui::i18n::tr(::ui::chat_voice::previewKey(voice)); });
            mesh::normalizeConversationNames(next);
            cached_conversations_.swap(next);
        }
        if (!loaded) failed.push_back(primary);
        conversation_list_loaded_ = loaded;
    }
    const auto routes = chat_model_.providers();
    std::vector<::ui::chat::ConversationRow> extra;
    for (size_t i = 0; i < routes.count; ++i)
    {
        const auto protocol = routes.entries[i].protocol;
        if (protocol == primary) continue;
        const auto previous = extra.size();
        const bool requested = refresh(protocol);
        if (!requested || !chat_model_.visitConversations(protocol, chat_snapshot_buffer_,
                                                          [&extra](const ::ui::chat::ConversationRow& row)
                                                          {
                                                              extra.push_back(row);
                                                              return true;
                                                          }))
        {
            if (requested) failed.push_back(protocol);
            extra.resize(previous);
            for (const auto& row : additional_conversations_)
                if (row.id.protocol == protocol) extra.push_back(row);
        }
    }
    additional_conversations_.swap(extra);
    retry_list_sources_.swap(failed);
}

void UiController::applyConversationListToUi()
{
    if (!channel_list_)
    {
        return;
    }

#if !defined(ARDUINO_T_WATCH_S3)
    channel_list_->setDataLoading(!conversation_list_loaded_);
#endif
    channel_list_->setConversations(cached_conversations_, additional_conversations_);
    channel_list_->updateBatteryFromBoard();
}

std::string UiController::resolveConversationDisplayName(const chat::ConversationId& conv) const
{
    return mesh::displayName(conv, cached_conversations_);
}

namespace
{
const ::ui::chat::ConversationRow* selectedSummary(const ::ui::chat::ChatWorkspaceSnapshot& snapshot,
                                                   const ::ui::chat::ConversationId& target)
{
    for (size_t i = 0; i < snapshot.conversation_count; ++i)
        if (snapshot.conversations[i].id == target) return &snapshot.conversations[i];
    return nullptr;
}
} // namespace

void UiController::reloadConversationView()
{
    if (!conversation_) return;
    const auto target = chat_model_.selectedConversation();
    last_thread_attempt_ms_ = lv_tick_get();
    conversation_view_loaded_ = loadChatSnapshot();
    const auto& snapshot = chat_snapshot_buffer_;
    const auto* summary = selectedSummary(snapshot, target);
    const bool unavailable = !conversation_view_loaded_ ||
                             (summary && summary->unread_count && !snapshot.message_count);
    const auto title = conversationTitle();
    conversation_->setHeaderText(title.c_str(), unavailable ? ::ui::i18n::tr("History unavailable") : nullptr);
    conversation_->setReplyEnabled(conversation_view_loaded_ && chat_model_.actions(target).compose);
    conversation_->updateBatteryFromBoard();
    if (!conversation_view_loaded_) return;
    appendVoiceMessagesToConversation();
    if (!unavailable) markVisibleConversationRead();
}

void UiController::markVisibleConversationRead()
{
    if (!conversation_ || chat_model_.messageOffset() != 0 || !conversation_view_loaded_) return;
    const auto target = chat_model_.selectedConversation();
    const auto& snapshot = chat_snapshot_buffer_;
    if (snapshot.selected_conversation != target) return;
    const auto* summary = selectedSummary(snapshot, target);
    // A selected thread can sit outside the list's first page.
    if (snapshot.message_count && (!summary || summary->unread_count))
    {
        const auto saved = chat_model_.markVisibleRead(snapshot);
        if (!saved.ok) ::ui::feedback::show_notice("Save failed", 2000);
        else conversation_list_dirty_ = true;
    }
#if !defined(ARDUINO_T_WATCH_S3)
    const auto voice = chat_model_.actions(target).voice_target;
    if (::communication::business::voice::valid(voice) && ::ui::chat_voice::isAvailable())
    {
        ::ui::chat_voice::VisibleClips visible;
        conversation_->collectVisibleVoice(voice, visible);
        if (::ui::chat_voice::markConversationRead(voice, visible)) conversation_list_dirty_ = true;
    }
#endif
}

void UiController::appendVoiceMessagesToConversation(ConversationScrollAnchor anchor)
{
    if (!conversation_) return;
    const auto voice = chat_model_.actions(chat_model_.selectedConversation()).voice_target;
    if (!::communication::business::voice::valid(voice) || chat_model_.messageOffset() != 0)
    {
        rendered_voice_projection_signature_ = 0;
        applySnapshotMessagesToConversation(chat_snapshot_buffer_, *conversation_, anchor);
        return;
    }
    const std::size_t count = ::ui::chat_voice::isAvailable()
                                  ? ::ui::chat_voice::listMessages(
                                        voice_projection_buffer_,
                                        kVoiceProjectionCapacity)
                                  : 0U;
    // Text and typed attachment messages share the one conversation timeline.
    // The merge reads the fixed text snapshot and the fixed eight-entry VMP
    // metadata projection directly; no mixed vector is allocated on the UI
    // task stack or heap.
    applySnapshotAndVoiceMessagesToConversation(chat_snapshot_buffer_,
                                                voice_projection_buffer_,
                                                count,
                                                voice,
                                                *conversation_,
                                                anchor);
    rendered_voice_projection_signature_ = ::communication::business::voice::projectionSignature(voice_projection_buffer_, count, voice);
}

uint64_t UiController::currentVoiceProjectionSignature()
{
    if (!::ui::chat_voice::isAvailable())
    {
        return 0U;
    }
    const std::size_t count = ::ui::chat_voice::listMessages(
        voice_projection_buffer_, kVoiceProjectionCapacity);
    const auto voice = chat_model_.actions(chat_model_.selectedConversation()).voice_target;
    return ::communication::business::voice::projectionSignature(voice_projection_buffer_, count, voice);
}

uint64_t UiController::currentVoiceListSignature()
{
    if (!::ui::chat_voice::isAvailable())
    {
        return 0U;
    }
    const std::size_t count = ::ui::chat_voice::listMessages(
        voice_projection_buffer_, kVoiceProjectionCapacity);
    uint64_t signature = static_cast<uint64_t>(count);
    for (std::size_t index = 0U; index < count; ++index)
    {
        const auto& summary = voice_projection_buffer_[index];
        const uint64_t state =
            (static_cast<uint64_t>(summary.delivery) << 56U) |
            (summary.outgoing ? (uint64_t{1} << 55U) : 0U) |
            (summary.read ? (uint64_t{1} << 54U) : 0U) |
            (static_cast<uint64_t>(summary.presentation_protocol) << 46U) |
            (static_cast<uint64_t>(summary.presentation_channel) << 38U) |
            summary.received_at_seconds;
        signature ^= summary.local_id + state + 0x9E3779B97F4A7C15ULL +
                     (signature << 6U) + (signature >> 2U);
    }
    return signature;
}

void UiController::updateVoiceComposeSession()
{
#if !defined(ARDUINO_T_WATCH_S3)
    if (!voice_hold_active_ || state_ != State::Compose || !compose_)
    {
        return;
    }

    const uint32_t elapsed_ms = lv_tick_elaps(voice_hold_started_ms_);
    if (elapsed_ms >= 5000U)
    {
        (void)::ui::chat_voice::requestStopRecording();
        voice_hold_active_ = false;
        // The worker creates the durable outgoing record asynchronously. Go
        // back to the timeline now, rather than making the user wait for RF,
        // MQTT, or LXMF completion; the busy projection poll will show its
        // Sending bubble as soon as that local commit finishes.
        voice_projection_last_poll_ms_ = lv_tick_get() - kVoiceProjectionBusyPollMs;
        CHAT_UI_LOG("[ChatUiTrace][VMP] voice capture cap reached; return to timeline\n");
        returnToConversation();
        return;
    }
    else if (lv_tick_elaps(voice_hold_last_render_ms_) >= 250U)
    {
        voice_hold_last_render_ms_ = lv_tick_get();
        const uint32_t tenths = (elapsed_ms + 99U) / 100U;
        char status[16] = {};
        std::snprintf(status,
                      sizeof(status),
                      "REC %lu.%lus/5",
                      static_cast<unsigned long>(tenths / 10U),
                      static_cast<unsigned long>(tenths % 10U));
        // The compact button is the press-and-hold affordance.  Keep its
        // label stable for the entire capture; the variable-length elapsed
        // time belongs in the top bar, where it cannot overflow the control.
        compose_->setVoiceButton(::ui::i18n::tr("Release"), true);
        compose_->setHeaderText(nullptr, status);
    }

#endif
}

bool UiController::loadChatSnapshot()
{
    return chat_model_.buildSnapshot(chat_snapshot_buffer_);
}

bool UiController::isTeamPositionPickerOpen() const
{
    return team_position_picker_ && team_position_picker_->isOpen();
}

void UiController::updateTeamPositionPickerHint(uint8_t icon_id)
{
    if (team_position_picker_)
    {
        team_position_picker_->updateHint(icon_id);
    }
}

void UiController::openTeamPositionPicker()
{
    if (!compose_ || !parent_ || !chat_model_.actions(chat_model_.selectedConversation()).share_location)
    {
        return;
    }
    if (!team_position_picker_)
    {
        return;
    }
    (void)team_position_picker_->open();
}

void UiController::closeTeamPositionPicker(bool restore_group)
{
    if (team_position_picker_)
    {
        team_position_picker_->close(restore_group);
    }
}

bool UiController::isKeyVerificationModalOpen() const
{
    return key_verify_modal_.overlay != nullptr;
}

void UiController::clearKeyVerificationError()
{
    chat::ui::clearKeyVerificationError(key_verify_modal_);
}

void UiController::key_verify_submit_event_cb(lv_event_t* e)
{
    auto* controller = static_cast<UiController*>(lv_event_get_user_data(e));
    if (!controller)
    {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_KEY)
    {
        lv_key_t key = static_cast<lv_key_t>(lv_event_get_key(e));
        if (key != LV_KEY_ENTER)
        {
            return;
        }
    }
    if (code == LV_EVENT_CLICKED || code == LV_EVENT_KEY)
    {
        controller->submitKeyVerificationInput();
    }
}

void UiController::key_verify_close_event_cb(lv_event_t* e)
{
    auto* controller = static_cast<UiController*>(lv_event_get_user_data(e));
    if (!controller)
    {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_KEY)
    {
        lv_key_t key = static_cast<lv_key_t>(lv_event_get_key(e));
        if (key != LV_KEY_ENTER && key != LV_KEY_ESC && key != LV_KEY_BACKSPACE)
        {
            return;
        }
    }
    if (code == LV_EVENT_CLICKED || code == LV_EVENT_KEY)
    {
        controller->closeKeyVerificationModal(true);
    }
}

void UiController::key_verify_trust_event_cb(lv_event_t* e)
{
    auto* controller = static_cast<UiController*>(lv_event_get_user_data(e));
    if (!controller)
    {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_KEY)
    {
        lv_key_t key = static_cast<lv_key_t>(lv_event_get_key(e));
        if (key != LV_KEY_ENTER)
        {
            return;
        }
    }
    if (code == LV_EVENT_CLICKED || code == LV_EVENT_KEY)
    {
        controller->trustKeyFromVerificationModal();
    }
}

void UiController::destroyKeyVerificationModal(bool restore_group)
{
    chat::ui::destroyKeyVerificationModal(
        key_verify_modal_,
        key_verify_ime_,
        restore_group);
}

void UiController::renderKeyVerificationModal(
    const ::ui::key_verification::KeyVerificationSnapshot& snapshot)
{
    KeyVerificationModalCallbacks callbacks;
    callbacks.submit = key_verify_submit_event_cb;
    callbacks.close = key_verify_close_event_cb;
    callbacks.trust = key_verify_trust_event_cb;
    callbacks.user_data = this;
    chat::ui::renderKeyVerificationModal(
        parent_,
        snapshot,
        callbacks,
        key_verify_modal_,
        key_verify_ime_);
}

void UiController::closeKeyVerificationModal(bool restore_group)
{
    destroyKeyVerificationModal(restore_group);
    if (key_verification_model_ != nullptr)
    {
        key_verification_model_->clearSelection();
    }
}

void UiController::submitKeyVerificationInput()
{
    if (!key_verify_modal_.textarea || key_verification_model_ == nullptr)
    {
        return;
    }

    clearKeyVerificationError();
    const char* text = lv_textarea_get_text(key_verify_modal_.textarea);
    if (!text || text[0] == '\0')
    {
        if (key_verify_modal_.error_label)
        {
            ::ui::i18n::set_label_text(
                key_verify_modal_.error_label,
                "Enter the 6-digit number");
        }
        return;
    }

    char* end_ptr = nullptr;
    unsigned long parsed = std::strtoul(text, &end_ptr, 10);
    if (!end_ptr || *end_ptr != '\0' || parsed > 999999UL)
    {
        if (key_verify_modal_.error_label)
        {
            ::ui::i18n::set_label_text(
                key_verify_modal_.error_label,
                "Invalid number");
        }
        return;
    }

    const auto result = key_verification_model_->submitNumber(
        static_cast<uint32_t>(parsed));
    if (!result.ok)
    {
        if (key_verify_modal_.error_label)
        {
            ::ui::i18n::set_label_text_raw(
                key_verify_modal_.error_label,
                key_verification_action_failure_message(result));
        }
        return;
    }

    ::ui::feedback::show_notice("Verification number sent", 2000);
    closeKeyVerificationModal(true);
}

void UiController::trustKeyFromVerificationModal()
{
    if (key_verification_model_ == nullptr)
    {
        closeKeyVerificationModal(true);
        return;
    }

    const auto result = key_verification_model_->accept();
    ::ui::feedback::show_notice(
        result.ok ? "Key marked trusted"
                  : key_verification_action_failure_message(result),
        2000);
    closeKeyVerificationModal(true);
}

void UiController::onTeamPositionCancel()
{
    closeTeamPositionPicker(true);
}

void UiController::onTeamPositionIconSelected(uint8_t icon_id)
{
    closeTeamPositionPicker(true);
    const char* failure = chat_model_.shareMarker(icon_id);
    if (failure)
    {
        ::ui::feedback::show_notice(failure, 2000);
        return;
    }
    returnToConversation();
}

void UiController::handleConversationAction(ChatConversationScreen::ActionIntent intent)
{
    if (intent == ChatConversationScreen::ActionIntent::LoadOlder)
    {
        if (!conversation_)
        {
            return;
        }
        if (!loadChatSnapshot())
        {
            conversation_->setHistoryPaging(false, false, 0, 0);
            ::ui::feedback::show_notice("No more messages", 1400);
            return;
        }
        if (!chat_snapshot_buffer_.has_older_messages)
        {
            conversation_->setHistoryPaging(false,
                                            chat_snapshot_buffer_.has_newer_messages,
                                            chat_snapshot_buffer_.message_offset,
                                            chat_snapshot_buffer_.message_total_count);
            ::ui::feedback::show_notice("No more messages", 1400);
            return;
        }
        const uint16_t page_size =
            ::ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
        const uint16_t total_count = chat_snapshot_buffer_.message_total_count;
        if (total_count <= page_size)
        {
            conversation_->setHistoryPaging(false,
                                            chat_snapshot_buffer_.has_newer_messages,
                                            chat_snapshot_buffer_.message_offset,
                                            total_count);
            ::ui::feedback::show_notice("No more messages", 1400);
            return;
        }
        const uint16_t current_offset = chat_snapshot_buffer_.message_offset;
        const uint16_t max_offset =
            static_cast<uint16_t>(total_count - page_size);
        const uint32_t requested_offset =
            static_cast<uint32_t>(current_offset) +
            page_size;
        const uint16_t next_offset =
            requested_offset > max_offset
                ? max_offset
                : static_cast<uint16_t>(requested_offset);
        if (next_offset == current_offset)
        {
            conversation_->setHistoryPaging(false,
                                            chat_snapshot_buffer_.has_newer_messages,
                                            current_offset,
                                            total_count);
            ::ui::feedback::show_notice("No more messages", 1400);
            return;
        }
        chat_model_.setMessageOffset(next_offset);
        if (!loadChatSnapshot() || chat_snapshot_buffer_.message_count == 0)
        {
            chat_model_.setMessageOffset(current_offset);
            (void)loadChatSnapshot();
            conversation_->setHistoryPaging(false,
                                            chat_snapshot_buffer_.has_newer_messages,
                                            current_offset,
                                            chat_snapshot_buffer_.message_total_count);
            ::ui::feedback::show_notice("No more messages", 1400);
            return;
        }
        appendVoiceMessagesToConversation();
        return;
    }

#if defined(ARDUINO_T_WATCH_S3)
    if (intent == ChatConversationScreen::ActionIntent::LoadLatest)
    {
        if (!conversation_)
        {
            return;
        }
        chat_model_.setMessageOffset(0);
        reloadConversationView();
        return;
    }
#else
    if (intent == ChatConversationScreen::ActionIntent::LoadNewer)
    {
        if (!conversation_)
        {
            return;
        }
        if (!loadChatSnapshot())
        {
            conversation_->setHistoryPaging(false, false, 0, 0);
            ::ui::feedback::show_notice("Latest messages", 1400);
            return;
        }
        if (!chat_snapshot_buffer_.has_newer_messages)
        {
            conversation_->setHistoryPaging(chat_snapshot_buffer_.has_older_messages,
                                            false,
                                            chat_snapshot_buffer_.message_offset,
                                            chat_snapshot_buffer_.message_total_count);
            ::ui::feedback::show_notice("Latest messages", 1400);
            return;
        }
        const uint16_t page_size =
            ::ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
        const uint16_t current_offset = chat_snapshot_buffer_.message_offset;
        const uint16_t next_offset =
            current_offset > page_size
                ? static_cast<uint16_t>(current_offset - page_size)
                : 0;
        if (next_offset == current_offset)
        {
            conversation_->setHistoryPaging(chat_snapshot_buffer_.has_older_messages,
                                            false,
                                            current_offset,
                                            chat_snapshot_buffer_.message_total_count);
            ::ui::feedback::show_notice("Latest messages", 1400);
            return;
        }
        chat_model_.setMessageOffset(next_offset);
        if (!loadChatSnapshot() || chat_snapshot_buffer_.message_count == 0)
        {
            chat_model_.setMessageOffset(current_offset);
            (void)loadChatSnapshot();
            conversation_->setHistoryPaging(chat_snapshot_buffer_.has_older_messages,
                                            false,
                                            current_offset,
                                            chat_snapshot_buffer_.message_total_count);
            ::ui::feedback::show_notice("Latest messages", 1400);
            return;
        }
        // A second programmatic scroll can look like an opposite page
        // request to the boundary detector. Set the anchor only once.
        appendVoiceMessagesToConversation(ConversationScrollAnchor::Top);
        markVisibleConversationRead();
        return;
    }
#endif

    if (intent == ChatConversationScreen::ActionIntent::Reply)
    {
        switchToCompose();
    }
}

void UiController::handleConversationMessageAction(
    ChatConversationScreen::MessageActionIntent intent,
    ::ui::chat::MessageRef ref)
{
    if (intent != ChatConversationScreen::MessageActionIntent::Retry)
    {
        return;
    }
    const char* failure = chat_model_.retry(ref);
    if (failure)
    {
        ::ui::feedback::show_notice(failure, 1800);
        return;
    }

    ::ui::feedback::show_notice("Retry queued", 1400);
    conversation_list_dirty_ = true;
    reloadConversationView();
}

void UiController::handleComposeAction(ChatComposeScreen::ActionIntent intent)
{
    const uint32_t started_ms = lv_tick_get();
    CHAT_UI_LOG("[ChatUiTrace] stage=compose_action begin intent=%u state=%u compose=%p team=%u\n",
                static_cast<unsigned>(intent),
                static_cast<unsigned>(state_),
                compose_.get(),
                chat_model_.selectedConversation().kind == ::ui::chat::ConversationKind::Team ? 1U : 0U);
    if (!compose_)
    {
        CHAT_UI_LOG("[ChatUiTrace] stage=compose_action reject reason=no_compose\n");
        return;
    }
    if (isTeamPositionPickerOpen())
    {
        if (intent == ChatComposeScreen::ActionIntent::Cancel)
        {
            onTeamPositionCancel();
        }
        return;
    }
    if (intent == ChatComposeScreen::ActionIntent::Cancel)
    {
        if (voice_hold_active_) (void)::ui::chat_voice::requestStopRecording();
        voice_hold_active_ = false;
        voice_projection_last_poll_ms_ = lv_tick_get() - kVoiceProjectionBusyPollMs;
        returnToConversation();
        return;
    }
    if (chat_model_.pendingSubmission()) return;
    if (intent == ChatComposeScreen::ActionIntent::Position)
    {
        if (chat_model_.actions(chat_model_.selectedConversation()).share_location)
            openTeamPositionPicker();
        return;
    }

#if !defined(ARDUINO_T_WATCH_S3)
    if (intent == ChatComposeScreen::ActionIntent::VoiceStop)
    {
        if (!voice_hold_active_)
        {
            CHAT_UI_LOG("[ChatUiTrace][VMP] voice release ignored reason=no_active_hold\n");
            return;
        }
        const bool stop_requested = ::ui::chat_voice::requestStopRecording();
        voice_hold_active_ = false;
        voice_projection_last_poll_ms_ = lv_tick_get() - kVoiceProjectionBusyPollMs;
        CHAT_UI_LOG("[ChatUiTrace][VMP] voice release stop_requested=%u; return to timeline\n",
                    stop_requested ? 1U : 0U);
        returnToConversation();
        return;
    }

    if (intent == ChatComposeScreen::ActionIntent::VoiceStart)
    {
        const auto actions = chat_model_.actions(chat_model_.selectedConversation());
        const auto& request = actions.voice_target;
        if (!actions.voice || !::ui::chat_voice::supportsRecording(request)) return;
        switch (::ui::chat_voice::requestRecordAndSend(request))
        {
        case ::ui::chat_voice::StartResult::Queued:
            // Press-to-talk is visible in-place. A notification is neither a
            // timer nor a reliable release affordance, especially on Pager.
            voice_hold_active_ = true;
            voice_hold_started_ms_ = lv_tick_get();
            voice_hold_last_render_ms_ = voice_hold_started_ms_;
            compose_->setVoiceButton(::ui::i18n::tr("Release"), true);
            compose_->setHeaderText(nullptr, "REC 0.0s/5");
            CHAT_UI_LOG("[ChatUiTrace][VMP] voice press queued target=%08lX\n",
                        static_cast<unsigned long>(current_conv_.peer));
            return;
        case ::ui::chat_voice::StartResult::PrivateContactUnverified:
            ::ui::feedback::show_notice(
                ::ui::i18n::tr("Verify contact for private voice"), 2400);
            return;
        case ::ui::chat_voice::StartResult::Busy:
            ::ui::feedback::show_notice(::ui::i18n::tr("Voice busy; wait"), 1800);
            return;
        case ::ui::chat_voice::StartResult::ResourceUnavailable:
            CHAT_UI_LOG("[ChatUiTrace][VMP] voice press rejected result=resources\n");
            ::ui::feedback::show_notice(
                ::ui::i18n::tr("Voice memory busy; retry"), 2000);
            return;
        case ::ui::chat_voice::StartResult::Unsupported:
        default:
            CHAT_UI_LOG("[ChatUiTrace][VMP] voice press rejected result=unsupported bound=%u send_ready=%u\n",
                        ::ui::chat_voice::isRuntimeBound() ? 1U : 0U,
                        ::ui::chat_voice::canRecordAndSend(request) ? 1U : 0U);
            ::ui::feedback::show_notice(
                ::ui::i18n::tr("Voice storage loading; try again"), 2000);
            return;
        }
    }
#endif

    if (intent == ChatComposeScreen::ActionIntent::Send)
    {
        CHAT_UI_LOG("[ChatUiTrace] stage=compose_action read_text begin elapsed_ms=%lu\n",
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
        std::string text = compose_->getText();
        CHAT_UI_LOG("[ChatUiTrace] stage=compose_action read_text done len=%u elapsed_ms=%lu\n",
                    static_cast<unsigned>(text.size()),
                    static_cast<unsigned long>(lv_tick_elaps(started_ms)));
        if (!text.empty())
        {
            handleSendMessage(text);
            CHAT_UI_LOG("[ChatUiTrace] stage=compose_action send_return elapsed_ms=%lu\n",
                        static_cast<unsigned long>(lv_tick_elaps(started_ms)));
            return;
        }
    }
    CHAT_UI_LOG("[ChatUiTrace] stage=compose_action fallback_switch elapsed_ms=%lu\n",
                static_cast<unsigned long>(lv_tick_elaps(started_ms)));
    returnToConversation();
}

void UiController::exitToMenu()
{
    if (exiting_)
    {
        return;
    }
    closeTeamPositionPicker(false);
    closeConversationInfoModal(false);
    exiting_ = true;
    if (exit_request_)
    {
        exit_request_(exit_request_user_data_);
    }
    else
    {
        ui_request_exit_to_menu();
    }
}

} // namespace ui
} // namespace chat
