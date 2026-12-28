#include "platform/esp/arduino_common/chat/infra/chat_event_bus_bridge.h"

#include "sys/event_bus.h"

#include <cstdio>
#include <new>

namespace chat::infra
{

ChatEventBusBridge::ChatEventBusBridge(chat::ChatService& service) : service_(service)
{
    service_.addIncomingMessageObserver(this);
}

ChatEventBusBridge::~ChatEventBusBridge()
{
    service_.removeIncomingMessageObserver(this);
}

void ChatEventBusBridge::onCommittedMessage(const chat::ChatMessage& msg, const chat::MeshIncomingText& incoming)
{
    if (msg.status != chat::MessageStatus::Incoming) return;
    auto* event = new (std::nothrow) sys::ChatCommittedTextEvent(msg, &incoming.rx_meta);
#if defined(ESP_PLATFORM) && !defined(ARDUINO)
    // Native IDF may drain this queue on the same task after service
    // polling. Never wait for our own consumer or call the UI here.
    const bool published = event && sys::EventBus::publish(event, 0);
    if (!published) missed_refresh_.store(true, std::memory_order_release);
#else
    const bool published = event && sys::EventBus::publish(event);
#endif
    std::printf("[APP][chat_event] publish ChatNewMessage msg=%lu ch=%u from=%08lX peer=%08lX len=%u origin=%u ok=%u pending=%u\n",
                static_cast<unsigned long>(msg.msg_id),
                static_cast<unsigned>(msg.channel),
                static_cast<unsigned long>(msg.from),
                static_cast<unsigned long>(msg.peer),
                static_cast<unsigned>(msg.text.size()),
                static_cast<unsigned>(incoming.rx_meta.origin),
                published ? 1U : 0U,
                static_cast<unsigned>(sys::EventBus::pendingCount()));
}

} // namespace chat::infra
