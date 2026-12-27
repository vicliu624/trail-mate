#include "native_chat.cpp"
#include <cassert>

void delivery_fixture(const std::string& state)
{
    using ui::chat::MessageDeliveryState;
    assert(conversation);
    ui::chat::MessageRow message;
    message.ref.protocol_id = 2;
    message.sender_node_id = 0x12345678;
    message.source_unverified = state == "unverified";
    message.outgoing = !message.source_unverified;
    message.delivery = message.source_unverified ? MessageDeliveryState::Received
                       : state == "queued"       ? MessageDeliveryState::Queued
                       : state == "sending"      ? MessageDeliveryState::Sending
                       : state == "sent"         ? MessageDeliveryState::Sent
                       : state == "failed"       ? MessageDeliveryState::Failed
                                                 : MessageDeliveryState::Delivered;
    ui::copyText(message.text, "Meet at the trailhead.");
    ui::copyText(message.time_label, "09:43");
    ui::copyText(message.sender_label, message.outgoing ? "You" : "Alex");
    conversation->addMessage(message);
}
