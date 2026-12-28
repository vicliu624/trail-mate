#include "ui/screens/chat/chat_page_runtime.h"
#include "ui/menu/menu_layout.h"

#include "app/app_config.h"
#include "app/app_facade_access.h"
#include "chat/delivery/chat_delivery_action_service.h"
#include "chat/delivery/chat_delivery_event_port.h"
#include "platform/ui/team_ui_store_runtime.h"
#include "ui/app_runtime.h"
#include "ui/presentation_sources/chat_presentation_source.h"
#include "ui/presentation_sources/communication_providers.h"
#include "ui/presentation_sources/mesh_conversations.h"
#include "ui/presentation_sources/peer_commands.h"
#include "ui/presentation_sources/runtime_chat_action_sink.h"
#include "ui/presentation_sources/runtime_peer_source.h"
#include "ui/presentation_sources/team_chat_action_sink.h"
#include "ui/presentation_sources/team_chat_presentation_source.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/screens/chat/chat_team_workflow.h"
#include "ui/screens/chat/chat_ui_controller.h"
#include "ui/team_actions/team_action_runtime_sink.h"
#include "ui/team_actions/team_runtime_adapters.h"
#include "ui/ui_common.h"
#include "ui_chat_runtime/chat_delivery_action_port_adapter.h"
#include "ui_chat_runtime/chat_delivery_event_projection_adapter.h"
#include "ui_chat_runtime/chat_page_runtime_event_pump.h"
#include "ui_key_verification_runtime/key_verification_action_sink.h"
#include "ui_key_verification_runtime/key_verification_presentation_source.h"
#include "ui_key_verification_runtime/key_verification_session_adapter.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include "ui_presentation/key_verification/key_verification_model.h"

#include <memory>

namespace
{

class ChatServiceRetryChatMessagePort final
    : public ::chat::delivery::IRetryChatMessagePort
{
  public:
    explicit ChatServiceRetryChatMessagePort(::chat::ChatService& chat_service)
        : chat_service_(chat_service)
    {
    }

    ::chat::delivery::ChatDeliveryActionResult retryMessage(
        ::chat::delivery::ChatDeliveryRef ref) override
    {
        const ::chat::MessageId msg_id = ref.protocol_id;
        if (msg_id == 0)
        {
            return ::chat::delivery::ChatDeliveryActionResult::fail(
                ::chat::delivery::ChatDeliveryActionFailure::InvalidRef);
        }

        const auto protocol = static_cast<::chat::MeshProtocol>(ref.protocol);
        if (!ref.protocol || protocol != chat_service_.getActiveProtocol())
            return ::chat::delivery::ChatDeliveryActionResult::fail(::chat::delivery::ChatDeliveryActionFailure::Unsupported);
        const auto* message = chat_service_.getMessageForProtocol(msg_id, protocol);
        if (message == nullptr)
        {
            return ::chat::delivery::ChatDeliveryActionResult::fail(
                ::chat::delivery::ChatDeliveryActionFailure::NotFound);
        }
        if (message->status != ::chat::MessageStatus::Failed)
        {
            return ::chat::delivery::ChatDeliveryActionResult::fail(
                ::chat::delivery::ChatDeliveryActionFailure::NotRetryable);
        }

        const bool resent = chat_service_.resendFailedForProtocol(msg_id, protocol);
        if (!resent)
        {
            return ::chat::delivery::ChatDeliveryActionResult::fail(
                ::chat::delivery::ChatDeliveryActionFailure::Rejected);
        }
        return ::chat::delivery::ChatDeliveryActionResult::success();
    }

  private:
    ::chat::ChatService& chat_service_;
};

const chat::ui::shell::Host* s_host = nullptr;
lv_obj_t* s_chat_container = nullptr;
std::unique_ptr<::ui::presentation_sources::ChatPresentationSource> s_chat_source = nullptr;
std::unique_ptr<::ui::presentation_sources::RuntimeChatActionSink> s_chat_sink = nullptr;
std::unique_ptr<::ui::chat::ChatWorkspaceModel> s_chat_model = nullptr;
std::unique_ptr<::chat::delivery::ChatDeliveryReadModel> s_delivery_read_model = nullptr;
std::unique_ptr<::chat::delivery::ChatDeliveryEventProjector> s_delivery_projector = nullptr;
std::unique_ptr<::chat::delivery::ProjectingChatDeliveryEventPort> s_delivery_event_port = nullptr;
std::unique_ptr<::ui_chat_runtime::ChatDeliveryEventProjectionAdapter> s_delivery_event_adapter = nullptr;
std::unique_ptr<ChatServiceRetryChatMessagePort> s_delivery_retry_port = nullptr;
std::unique_ptr<::chat::delivery::ChatDeliveryActionService> s_delivery_action_service = nullptr;
std::unique_ptr<::ui_chat_runtime::ChatDeliveryActionPortAdapter> s_delivery_action_adapter = nullptr;
std::unique_ptr<::ui_key_verification_runtime::KeyVerificationSessionAdapter> s_key_verification_session = nullptr;
std::unique_ptr<::ui_key_verification_runtime::KeyVerificationPresentationSource> s_key_verification_source = nullptr;
std::unique_ptr<::ui_key_verification_runtime::KeyVerificationActionSink> s_key_verification_sink = nullptr;
std::unique_ptr<::ui::key_verification::KeyVerificationModel> s_key_verification_model = nullptr;
std::unique_ptr<::ui::presentation_sources::TeamChatPresentationSource> s_team_chat_source = nullptr;
std::unique_ptr<::ui::presentation_sources::ITeamChatCommandPort> s_team_chat_command_port = nullptr;
std::unique_ptr<::ui::presentation_sources::TeamChatActionSink> s_team_chat_sink = nullptr;
// Owned here for exactly the lifetime of this page. The workspace borrows
// these bindings; the selected route never comes from a global on send.
using Networks = ::ui::presentation_sources::ProductCommunication;
::ui::chat::ConversationProvider s_providers[Networks::count]{};
std::unique_ptr<::ui::team_actions::ITeamLocationSource> s_team_location_source = nullptr;
std::unique_ptr<::ui::team_actions::TeamActionRuntimeSink> s_team_action_sink = nullptr;
std::unique_ptr<chat::ui::UiController> s_ui_controller = nullptr;
std::unique_ptr<chat::ui::ChatPageRuntimeEventPump> s_event_pump = nullptr;
std::unique_ptr<chat::ui::IChatUiRuntime> s_runtime_facade = nullptr;

const char* delivery_retry_failure_message(
    ::chat::delivery::ChatDeliveryActionFailure failure)
{
    switch (failure)
    {
    case ::chat::delivery::ChatDeliveryActionFailure::InvalidRef:
    case ::chat::delivery::ChatDeliveryActionFailure::NotFound:
        return "Message unavailable";
    case ::chat::delivery::ChatDeliveryActionFailure::Unsupported:
        return "Retry unavailable";
    case ::chat::delivery::ChatDeliveryActionFailure::NotRetryable:
        return "Message not retryable";
    case ::chat::delivery::ChatDeliveryActionFailure::Rejected:
        return "Retry failed";
    case ::chat::delivery::ChatDeliveryActionFailure::None:
        return "Retry failed";
    }
    return "Retry failed";
}

bool nativeThread(const ::ui::chat::ConversationId& id, ::chat::ConversationId& native)
{
    return chat_presentation_adapters::toCoreConversationId(id, native) &&
           native.channel != ::chat::ChannelId::TEAM &&
           native.protocol == app::messagingFacade().getChatService().getActiveProtocol() &&
           chat_presentation_adapters::toUiConversationId(native) == id;
}

bool meshDetails(const ::ui::chat::ConversationId& id)
{
    ::chat::ConversationId target;
    if (!s_ui_controller || !nativeThread(id, target)) return false;
    s_ui_controller->openConversationInfoModal(target);
    return true;
}

bool meshPing(const ::ui::chat::ConversationId& id)
{
    namespace commands = ::ui::presentation_sources::peer_commands;
    ::chat::ConversationId target;
    if (!nativeThread(id, target)) return false;
    const auto name = ::chat::ui::mesh::base_conversation_name(target);
    return commands::execute(commands::historyTarget(target), commands::Command::Ping, name.c_str());
}

bool clearMeshHistory(const ::ui::chat::ConversationId& id)
{
    ::chat::ConversationId target;
    return nativeThread(id, target) && app::messagingFacade().getChatService().tryClearConversation(target);
}

::ui::chat::ConversationMenu meshMenu(const ::ui::chat::ConversationId& id)
{
    namespace commands = ::ui::presentation_sources::peer_commands;
    ::chat::ConversationId target;
    if (!nativeThread(id, target)) return {};
    const auto actions = commands::available(commands::historyTarget(target));
    return {meshDetails, actions.ping ? meshPing : nullptr, clearMeshHistory};
}

const char* retryMessageInConversation(const ::ui::chat::ConversationId& target, const ::ui::chat::MessageRef& ref)
{
    ::chat::ConversationId native;
    if (!s_delivery_action_adapter || !s_chat_sink || !s_chat_sink->stillAddresses(target) ||
        ref.kind != ::ui::chat::MessageKind::Text || !ref.protocol_id ||
        !chat_presentation_adapters::toCoreConversationId(target, native) ||
        ref.protocol != static_cast<uint8_t>(native.protocol)) return "Retry unavailable";
    const auto* message = app::messagingFacade().getChatService().getMessageForProtocol(ref.protocol_id, native.protocol);
    if (::ui::presentation_sources::meshTextDispatch(native) != ::ui::UiActionFailure::None) return "Retry unavailable";
    if (!message || message->from != 0 || message->status != ::chat::MessageStatus::Failed ||
        !(::chat::conversationIdForMessage(*message) == native)) return "Message unavailable";
    const auto result = s_delivery_action_adapter->retryMessage(ref);
    return result.ok ? nullptr : delivery_retry_failure_message(result.failure);
}

const char* shareTeamMarker(const ::ui::chat::ConversationId& target, uint8_t icon)
{
    const auto result = chat::ui::ChatTeamWorkflow::sendCurrentLocationMarker(s_team_action_sink.get(), target, icon);
    return result.ok ? nullptr : chat::ui::ChatTeamWorkflow::locationSendFailureMessage(result);
}

struct ChatPagePorts
{
    ::ui::chat::ChatProtocolKind active;

    ::ui::chat::ConversationProvider mesh() const
    {
        ::ui::chat::ConversationProvider route{active,
                                               s_chat_source.get(), s_chat_sink.get(), nullptr, nullptr, meshMenu};
        route.current = [](const ::ui::chat::ConversationId& id)
        {
            ::chat::ConversationId native;
            return nativeThread(id, native);
        };
        route.retry = retryMessageInConversation;
        route.actions = [](const ::ui::chat::ConversationId& id)
        {
            if (!s_chat_sink || !s_chat_sink->stillAddresses(id)) return ::ui::chat::ConversationActions{};
            return ::ui::presentation_sources::meshActions(id);
        };
        return route;
    }

    ::ui::chat::ConversationProvider team() const
    {
        auto route = chat::ui::ChatTeamWorkflow::provider(
            *s_team_chat_source, *s_team_chat_sink, ::ui::presentation_sources::teamActions);
        route.share_marker = shareTeamMarker;
        route.refresh_ms = 1000;
        route.current = ::ui::presentation_sources::isCurrentTeam;
        route.read_committed = []
        { ::sys::EventBus::publish(new ::sys::ChatUnreadChangedEvent(static_cast<uint8_t>(::chat::ChannelId::TEAM), 0), 0); };
        return route;
    }
};

// Page transitions carry one business request. The source adapter supplies
// a native identity once and revalidates it after the destination is ready.
::ui::chat::ConversationRequest s_pending_entry{};

class ChatPageRuntimeFacade final : public chat::ui::IChatUiRuntime
{
  public:
    ChatPageRuntimeFacade(chat::ui::ChatPageRuntimeEventPump& event_pump,
                          chat::ui::UiController& controller)
        : event_pump_(event_pump), controller_(controller)
    {
    }

    void update() override
    {
#if !defined(TRAIL_MATE_PLATFORM_LINUX)
        // LinuxAppServices already drains ChatService once per frame.
        event_pump_.update();
#endif
        // Read visible projections only. Closing an overlay never loses a
        // revision: providers acknowledge publication after a successful read.
        if (!ui_is_overlay_active() && lv_tick_elaps(last_poll_) >= 200)
        {
            last_poll_ = lv_tick_get();
            bool read_committed = false;
            if (s_chat_model->pollReadResult(read_committed))
            {
                if (!read_committed) ::ui::feedback::show_notice("Save failed", 2000);
                controller_.onRuntimeUnreadChanged();
            }
            const auto routes = s_chat_model->providers();
            for (size_t i = 0; i < routes.count; ++i)
            {
                const auto& route = routes.entries[i];
                if (!route.updates) continue;
                const auto pending = s_chat_model->selectedConversation().protocol == route.protocol
                                         ? s_chat_model->pendingSubmission()
                                         : 0;
                ::ui::chat::SubmissionResult result{};
                uint64_t revision = 0;
                const bool published = route.updates->poll(pending, result, revision);
                if (result.request && s_chat_model->finishSubmission(route.protocol, result))
                    controller_.onWorkspaceSendResult(result.committed);
                if (published && revisions_[i] != revision && controller_.onWorkspaceChanged(route.protocol))
                    revisions_[i] = revision;
            }
        }
        controller_.update();
    }

    void onChatEvent(sys::Event* event) override
    {
        event_pump_.handleEvent(event);
    }

    chat::ui::ChatUiState getState() const override
    {
        return controller_.getState();
    }

    bool isTeamConversationActive() const override
    {
        return controller_.isTeamConversationActive();
    }

  private:
    chat::ui::ChatPageRuntimeEventPump& event_pump_;
    chat::ui::UiController& controller_;
    uint32_t last_poll_ = 0;
    uint64_t revisions_[std::size(s_providers)]{};
};

void request_shell_exit(void*)
{
    if (s_host)
    {
        ::ui::page::request_exit(s_host);
        return;
    }
    ui_request_exit_to_menu();
}

} // namespace

namespace chat::ui::runtime
{

bool is_available()
{
    return app::hasAppFacade();
}

lv_obj_t* get_container()
{
    return s_chat_container;
}

bool isReading(const ::ui::chat::ConversationId& target)
{
    if (!s_ui_controller) return false;
    const bool foreground = s_chat_container && lv_obj_is_valid(s_chat_container) && lv_obj_is_visible(s_chat_container);
    return s_ui_controller->isReading(target, foreground,
                                      ui_is_overlay_active() || ui_is_transition_pending() || ui_is_interruption_app_active());
}

void refreshCommittedMessages()
{
    if (s_ui_controller) s_ui_controller->onRuntimeMessageArrived(0);
}

bool openChat(const ::ui::chat::ConversationRequest& request)
{
    if (!is_available() || !request.isValid()) return false;
    if (s_ui_controller) return s_ui_controller->openWorkspaceRoute(request);
    if (s_pending_entry.isValid()) return false;
    s_pending_entry = request;
    if (::ui::menu_layout::launchAppByStableId("chat")) return true;
    s_pending_entry = {};
    return false;
}

bool openConversation(const ::ui::chat::ConversationId& conversation)
{
    return openChat({conversation});
}

void enter(const shell::Host* host, lv_obj_t* parent)
{
    const auto pending = s_pending_entry;
    s_pending_entry = {};
    if (!is_available())
    {
        s_host = host;
        if (s_chat_container && lv_obj_is_valid(s_chat_container))
        {
            lv_obj_del(s_chat_container);
        }

        s_chat_container = lv_obj_create(parent);
        lv_obj_set_size(s_chat_container, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(s_chat_container, lv_color_hex(0xFFF3DF), 0);
        lv_obj_set_style_bg_opa(s_chat_container, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_chat_container, 0, 0);
        lv_obj_set_style_pad_all(s_chat_container, 0, 0);
        lv_obj_set_style_radius(s_chat_container, 0, 0);

        lv_obj_t* label = lv_label_create(s_chat_container);
        lv_label_set_text(label, "Chat runtime unavailable");
        lv_obj_set_style_text_color(label, lv_color_hex(0x5B4632), 0);
        lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
        return;
    }

    s_host = host;

    if (s_chat_container && lv_obj_is_valid(s_chat_container))
    {
        lv_obj_del(s_chat_container);
    }
    s_chat_container = nullptr;
    s_runtime_facade.reset();
    s_event_pump.reset();
    s_ui_controller.reset();
    s_team_action_sink.reset();
    s_team_location_source.reset();
    s_chat_model.reset();
    for (auto& route : s_providers) route = {};
    s_team_chat_sink.reset();
    s_team_chat_command_port.reset();
    s_team_chat_source.reset();
    s_chat_sink.reset();
    s_chat_source.reset();
    s_key_verification_model.reset();
    s_key_verification_sink.reset();
    s_key_verification_source.reset();
    s_key_verification_session.reset();
    s_delivery_action_adapter.reset();
    s_delivery_action_service.reset();
    s_delivery_retry_port.reset();
    s_delivery_event_adapter.reset();
    s_delivery_event_port.reset();
    s_delivery_projector.reset();
    s_delivery_read_model.reset();

    lv_group_t* prev_group = lv_group_get_default();
    set_default_group(nullptr);

    s_chat_container = lv_obj_create(parent);
    lv_obj_set_size(s_chat_container, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_chat_container, lv_color_hex(0xFFF3DF), 0);
    lv_obj_set_style_bg_opa(s_chat_container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_chat_container, 0, 0);
    lv_obj_set_style_pad_all(s_chat_container, 0, 0);
    lv_obj_set_style_radius(s_chat_container, 0, 0);

    if (app_g != nullptr)
    {
        set_default_group(app_g);
    }
    else
    {
        set_default_group(prev_group);
    }

    chat::ChannelId default_channel = (app::configFacade().readConfig().chat_channel == 1)
                                          ? chat::ChannelId::SECONDARY
                                          : chat::ChannelId::PRIMARY;
    auto& chat_service = app::messagingFacade().getChatService();
    ::chat::delivery::ChatDeliveryReadModel* delivery_read_model =
        app::messagingFacade().getChatDeliveryReadModel();
    ::chat::delivery::IChatDeliveryEventPort* delivery_event_port =
        app::messagingFacade().getChatDeliveryEventPort();
    const bool using_facade_delivery =
        delivery_read_model != nullptr && delivery_event_port != nullptr;
    if (!using_facade_delivery)
    {
        s_delivery_read_model =
            std::unique_ptr<::chat::delivery::ChatDeliveryReadModel>(
                new ::chat::delivery::ChatDeliveryReadModel());
        s_delivery_projector =
            std::unique_ptr<::chat::delivery::ChatDeliveryEventProjector>(
                new ::chat::delivery::ChatDeliveryEventProjector(
                    *s_delivery_read_model));
        s_delivery_event_port =
            std::unique_ptr<::chat::delivery::ProjectingChatDeliveryEventPort>(
                new ::chat::delivery::ProjectingChatDeliveryEventPort(
                    *s_delivery_projector));
        delivery_read_model = s_delivery_read_model.get();
        delivery_event_port = s_delivery_event_port.get();
    }
    if (!using_facade_delivery)
    {
        s_delivery_event_adapter =
            std::unique_ptr<::ui_chat_runtime::ChatDeliveryEventProjectionAdapter>(
                new ::ui_chat_runtime::ChatDeliveryEventProjectionAdapter(
                    chat_service,
                    *delivery_event_port));
    }
    s_delivery_retry_port =
        std::unique_ptr<ChatServiceRetryChatMessagePort>(
            new ChatServiceRetryChatMessagePort(chat_service));
    s_delivery_action_service =
        std::unique_ptr<::chat::delivery::ChatDeliveryActionService>(
            new ::chat::delivery::ChatDeliveryActionService(
                *delivery_read_model,
                s_delivery_retry_port.get()));
    s_delivery_action_adapter =
        std::unique_ptr<::ui_chat_runtime::ChatDeliveryActionPortAdapter>(
            new ::ui_chat_runtime::ChatDeliveryActionPortAdapter(
                *s_delivery_action_service));
    s_chat_source = std::unique_ptr<::ui::presentation_sources::ChatPresentationSource>(
        new ::ui::presentation_sources::ChatPresentationSource(
            chat_service,
            &app::messagingFacade().getContactService(),
            delivery_read_model,
            ::ui::presentation_sources::selfNodeId));
    s_chat_sink = std::unique_ptr<::ui::presentation_sources::RuntimeChatActionSink>(
        new ::ui::presentation_sources::RuntimeChatActionSink(chat_service, &app::messagingFacade().getContactService(),
                                                              ::ui::presentation_sources::meshTextDispatch));
    s_key_verification_session =
        std::unique_ptr<::ui_key_verification_runtime::KeyVerificationSessionAdapter>(
            new ::ui_key_verification_runtime::KeyVerificationSessionAdapter());
    s_key_verification_source =
        std::unique_ptr<::ui_key_verification_runtime::KeyVerificationPresentationSource>(
            new ::ui_key_verification_runtime::KeyVerificationPresentationSource(
                *s_key_verification_session,
                &app::messagingFacade().getContactService(),
                app::messagingFacade().getMeshAdapter()));
    s_key_verification_sink =
        std::unique_ptr<::ui_key_verification_runtime::KeyVerificationActionSink>(
            new ::ui_key_verification_runtime::KeyVerificationActionSink(
                *s_key_verification_session,
                app::messagingFacade().getMeshAdapter(),
                &app::messagingFacade().getContactService()));
    s_key_verification_model =
        std::unique_ptr<::ui::key_verification::KeyVerificationModel>(
            new ::ui::key_verification::KeyVerificationModel(
                *s_key_verification_source,
                *s_key_verification_sink));
    s_team_chat_source =
        std::unique_ptr<::ui::presentation_sources::TeamChatPresentationSource>(
            new ::ui::presentation_sources::TeamChatPresentationSource(
                team::ui::team_ui_snapshot_store(),
                team::ui::team_ui_chat_log_store()));
    if (auto* team_controller = app::teamFacade().getTeamController())
    {
        s_team_chat_command_port =
            std::unique_ptr<::ui::presentation_sources::ITeamChatCommandPort>(
                new ::ui::team_actions::TeamControllerChatCommandPort(
                    *team_controller));
    }
    s_team_chat_sink =
        std::unique_ptr<::ui::presentation_sources::TeamChatActionSink>(
            new ::ui::presentation_sources::TeamChatActionSink(
                team::ui::team_ui_snapshot_store(),
                team::ui::team_ui_chat_log_store(),
                s_team_chat_command_port.get()));
    ChatPagePorts ports{chat_presentation_adapters::mapProtocol(chat_service.getActiveProtocol())};
    if (!Networks::bind(ports, s_providers) ||
        !::ui::chat::ConversationBindings{s_providers, std::size(s_providers)}.valid())
    {
        exit(parent);
        ::ui::feedback::show_notice("Chat destination unavailable", 2000);
        return;
    }
    s_chat_model = std::make_unique<::ui::chat::ChatWorkspaceModel>(
        ::ui::chat::ConversationBindings{s_providers, std::size(s_providers)});
    s_team_location_source =
        std::unique_ptr<::ui::team_actions::ITeamLocationSource>(
            new ::ui::team_actions::GpsTeamLocationSource());
    s_team_action_sink =
        std::unique_ptr<::ui::team_actions::TeamActionRuntimeSink>(
            new ::ui::team_actions::TeamActionRuntimeSink(
                team::ui::team_ui_snapshot_store(),
                team::ui::team_ui_chat_log_store(),
                s_team_chat_command_port.get(),
                s_team_location_source.get()));
    s_ui_controller = std::unique_ptr<chat::ui::UiController>(
        new chat::ui::UiController(s_chat_container,
                                   chat_service,
                                   *s_chat_model,
                                   s_key_verification_model.get(),
                                   default_channel,
                                   request_shell_exit,
                                   nullptr));
    s_ui_controller->init();
    if (pending.isValid() && !s_ui_controller->openWorkspaceRoute(pending))
        ::ui::feedback::show_notice("Chat destination unavailable", 2000);
    s_event_pump =
        std::unique_ptr<chat::ui::ChatPageRuntimeEventPump>(
            new chat::ui::ChatPageRuntimeEventPump(
                chat_service,
                s_delivery_event_adapter.get(),
                s_key_verification_source.get(),
                s_key_verification_model.get(),
                s_ui_controller.get()));
    s_runtime_facade =
        std::unique_ptr<chat::ui::IChatUiRuntime>(
            new ChatPageRuntimeFacade(*s_event_pump, *s_ui_controller));

    app::runtimeFacade().setChatUiRuntime(s_runtime_facade.get());
}

void exit(lv_obj_t* parent)
{
    (void)parent;

    if (!is_available())
    {
        s_host = nullptr;
        return;
    }

    app::runtimeFacade().setChatUiRuntime(nullptr);
    s_runtime_facade.reset();
    s_event_pump.reset();
    s_ui_controller.reset();
    s_team_action_sink.reset();
    s_team_location_source.reset();
    s_chat_model.reset();
    for (auto& route : s_providers) route = {};
    s_team_chat_sink.reset();
    s_team_chat_command_port.reset();
    s_team_chat_source.reset();
    s_chat_sink.reset();
    s_chat_source.reset();
    s_key_verification_model.reset();
    s_key_verification_sink.reset();
    s_key_verification_source.reset();
    s_key_verification_session.reset();
    s_delivery_action_adapter.reset();
    s_delivery_action_service.reset();
    s_delivery_retry_port.reset();
    s_delivery_event_adapter.reset();
    s_delivery_event_port.reset();
    s_delivery_projector.reset();
    s_delivery_read_model.reset();

    if (s_chat_container && !lv_obj_is_valid(s_chat_container))
    {
        s_chat_container = nullptr;
    }
    if (s_chat_container)
    {
        lv_obj_del(s_chat_container);
        s_chat_container = nullptr;
    }

    s_host = nullptr;
}

} // namespace chat::ui::runtime
