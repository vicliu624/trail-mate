#include "ui_chat_runtime/chat_delivery_event_projection_adapter.h"

#include "chat/delivery/chat_delivery_message_projection.h"
#include "chat/delivery/chat_delivery_send_result_projection.h"
#include "chat/delivery/chat_outbox_service.h"
#include "chat/usecase/chat_service.h"

namespace ui_chat_runtime
{

ChatDeliveryEventProjectionAdapter::ChatDeliveryEventProjectionAdapter(
    ::chat::ChatService& chat_service,
    ::chat::delivery::IChatDeliveryEventPort& delivery_events)
    : chat_service_(chat_service),
      delivery_events_(delivery_events)
{
}

void ChatDeliveryEventProjectionAdapter::onChatSendResult(
    ::chat::MessageId msg_id,
    ::chat::MessageStatus status,
    uint32_t timestamp_ms,
    ::chat::delivery::SendFailureKind failure,
    bool has_protocol,
    ::chat::MeshProtocol protocol)
{
    if (!::chat::delivery::ChatOutboxService::isOutboundStatusUpdate(status))
    {
        return;
    }

    const auto* message = chat_service_.getMessageForProtocol(
        msg_id, has_protocol ? protocol : chat_service_.getActiveProtocol());
    if (!::chat::delivery::ChatOutboxService::shouldApplyStatus(message,
                                                                status))
    {
        return;
    }
    const auto state =
        ::chat::delivery::ChatOutboxService::toDeliveryState(status);
    if (status != ::chat::MessageStatus::Failed)
    {
        failure = ::chat::delivery::SendFailureKind::None;
    }
    (void)publishSendResult(message,
                            state,
                            failure,
                            timestamp_ms);
}

void ChatDeliveryEventProjectionAdapter::onAckTimeout(
    ::chat::MessageId msg_id,
    uint32_t timestamp_ms)
{
    (void)publishSendResult(
        chat_service_.getMessageForProtocol(msg_id, chat_service_.getActiveProtocol()),
        ::chat::delivery::DeliveryState::Failed,
        ::chat::delivery::SendFailureKind::AckTimeout,
        timestamp_ms);
}

bool ChatDeliveryEventProjectionAdapter::publishSendResult(
    const ::chat::ChatMessage* message,
    ::chat::delivery::DeliveryState state,
    ::chat::delivery::SendFailureKind failure,
    uint32_t timestamp_ms)
{
    if (!message || !message->msg_id)
    {
        return false;
    }

    ::chat::delivery::ChatDeliveryEvent event =
        ::chat::delivery::makeChatSendResultDeliveryEvent(
            ::chat::delivery::toDeliveryRef(*message),
            state,
            failure,
            timestamp_ms);
    delivery_events_.publishDeliveryEvent(event);
    return true;
}

} // namespace ui_chat_runtime
