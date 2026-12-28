#include "chat/infra/store/ram_store.h"
#include "platform/esp/arduino_common/chat/infra/chat_event_bus_bridge.h"
#include "sys/event_bus.h"

#include <cassert>

namespace
{
sys::Event* queued = nullptr;
unsigned writes = 0;

struct Receiver final : chat::IMeshAdapter
{
    chat::MessageId pending = 0;
    bool pollIncomingText(chat::MeshIncomingText* out) override
    {
        if (!pending) return false;
        out->channel = chat::ChannelId::PRIMARY;
        out->from = 12;
        out->to = 0;
        out->msg_id = pending;
        out->text = "inbound";
        out->rx_meta.hop_count = 3;
        pending = 0;
        return true;
    }
    bool pollIncomingData(chat::MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    void applyConfig(const chat::MeshConfig&) override {}
    bool isReady() const override { return true; }
    bool sendText(chat::ChannelId, const std::string&, chat::MessageId*, chat::NodeId) override
    {
        assert(false);
        return false;
    }
    bool sendAppData(chat::ChannelId, uint32_t, const uint8_t*, size_t, chat::NodeId, bool, chat::MessageId, bool) override
    {
        assert(false);
        return false;
    }
};

struct History final : chat::RamStore
{
    bool blocked = true;
    chat::IncomingWriteResult recordIncoming(const chat::ChatMessage& row, bool duplicate) override
    {
        if (blocked) return chat::IncomingWriteResult::Deferred;
        return RamStore::recordIncoming(row, duplicate);
    }
};
} // namespace

// A single-slot queue makes a blocking producer a visible test failure.
QueueHandle_t xQueueCreate(std::size_t length, std::size_t item)
{
    assert(length == 1 && item == sizeof(queued));
    return &queued;
}
BaseType_t xQueueSend(QueueHandle_t, const void* item, TickType_t wait)
{
    assert(wait == 0);
    ++writes;
    if (queued) return 0;
    queued = *static_cast<sys::Event* const*>(item);
    return pdPASS;
}
BaseType_t xQueueReceive(QueueHandle_t, void* item, TickType_t)
{
    if (!queued) return 0;
    *static_cast<sys::Event**>(item) = queued;
    queued = nullptr;
    return pdPASS;
}
std::size_t uxQueueMessagesWaiting(QueueHandle_t) { return queued != nullptr; }
void vQueueDelete(QueueHandle_t) { assert(!queued); }

int main()
{
    assert(sys::EventBus::init(1));
    Receiver receiver;
    History store;
    chat::ChatModel model;
    chat::ChatService service(model, receiver, store, chat::MeshProtocol::Meshtastic);
    const chat::ConversationId thread(chat::ChannelId::PRIMARY, 0, chat::MeshProtocol::Meshtastic);
    {
        chat::infra::ChatEventBusBridge bridge(service);
        receiver.pending = 5;
        service.processIncoming();
        assert(!writes && !store.getUnread(thread));
        service.setActiveProtocol(chat::MeshProtocol::MeshCore);
        store.blocked = false;
        service.processIncoming();
        assert(writes == 1 && store.getUnread(thread) == 1 && queued);
        const auto* arrival = static_cast<sys::ChatNewMessageEvent*>(queued);
        chat::ConversationId captured;
        assert(arrival->committedConversation(captured) && captured == thread);
        assert(arrival->rx_meta.hop_count == 3 && arrival->msg_id == 5);
        service.setActiveProtocol(chat::MeshProtocol::Meshtastic);
        receiver.pending = 5;
        service.processIncoming();
        assert(writes == 1 && !bridge.takeMissedRefresh());
        receiver.pending = 6;
        service.processIncoming();
        assert(writes == 2 && store.getUnread(thread) == 2);
        assert(bridge.takeMissedRefresh() && !bridge.takeMissedRefresh());
        sys::EventBus::clear();
    }
    receiver.pending = 7;
    service.processIncoming();
    assert(!queued && writes == 2 && store.getUnread(thread) == 3);
}
