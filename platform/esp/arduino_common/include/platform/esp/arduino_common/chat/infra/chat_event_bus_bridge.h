#pragma once

#include "chat/usecase/chat_service.h"
#include <atomic>

namespace chat::infra
{

class ChatEventBusBridge : public chat::ChatService::IncomingMessageObserver
{
  public:
    explicit ChatEventBusBridge(chat::ChatService& service);
    ~ChatEventBusBridge() override;

    void onCommittedMessage(const chat::ChatMessage& msg, const chat::MeshIncomingText& incoming) override;
    bool takeMissedRefresh() { return missed_refresh_.exchange(false, std::memory_order_acq_rel); }

  private:
    chat::ChatService& service_;
    std::atomic<bool> missed_refresh_{false};
};

} // namespace chat::infra
