#include "chat/ports/i_mesh_adapter.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"
#include "ui_presentation/common/ui_action_result.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <string>

#define CHAT_UI_LOG(...) \
    do                   \
    {                    \
    } while (false)
#define CHAT_ACTION_TRACE(...) \
    do                         \
    {                          \
    } while (false)

struct Service
{
    chat::MeshSendResult result{};
    unsigned calls = 0;
    bool stored_failed = false;
    chat::ChatMessage stored{};
    chat::MeshSendResult sendTextToConversationDetailed(const chat::ConversationId&, const std::string& text)
    {
        assert(text == "unsent draft");
        ++calls;
        return result;
    }
    const chat::ChatMessage* getMessage(chat::MessageId)
    {
        stored.status = stored_failed ? chat::MessageStatus::Failed : chat::MessageStatus::Queued;
        return &stored;
    }
};
namespace ui::presentation_sources
{
class RuntimeChatActionSink
{
  public:
    Service& chat_service_;
    ui::UiActionResult sendMessage(const ui::chat::SendMessageView&);
};
#include "failure_map.inc"
#include "send_action.inc"
} // namespace ui::presentation_sources

#include "send_feedback.inc"
class UiController
{
  public:
    enum class State
    {
        Compose,
        Conversation
    };
    State state_ = State::Compose;
    int current_conv_ = 42;
    std::string draft = "unsent draft";
    unsigned navigations = 0;
    void switchToConversation(int conversation)
    {
        assert(conversation == current_conv_);
        ++navigations;
        state_ = State::Conversation;
        draft.clear();
    }
    void handleComposeSendDone(bool, bool);
};
#include "compose_done.inc"

int main()
{
    ui::chat::ConversationId destination;
    destination.kind = ui::chat::ConversationKind::DirectPeer;
    destination.protocol = ui::chat::ChatProtocolKind::Reticulum;
    destination.has_reticulum_destination_hash = true;
    destination.reticulum_destination_hash[0] = 0x11;
    Service service;
    ui::presentation_sources::RuntimeChatActionSink sink{service};
    ui::chat::SendMessageView send{destination, "unsent draft", 12};
    for (int detail : {1, 2})
    {
        service.result = chat::MeshSendResult::fail(chat::MeshOperationFailure::NotReady, 0, detail);
        const auto result = sink.sendMessage(send);
        assert(!result.ok && result.failure == ui::UiActionFailure::PeerUnresolved);
        assert(std::strcmp(local_text_send_failure_message(result), "Peer unresolved; retry Send") == 0);
        UiController controller;
        controller.handleComposeSendDone(result.ok, false);
        assert(controller.navigations == 0 && controller.draft == "unsent draft");
    }
    service.result = chat::MeshSendResult::fail(chat::MeshOperationFailure::NotReady);
    assert(sink.sendMessage(send).failure == ui::UiActionFailure::NotReady);
    send.conversation.protocol = ui::chat::ChatProtocolKind::Meshtastic;
    send.conversation.has_reticulum_destination_hash = false;
    send.conversation.primary = 1234;
    service.result = chat::MeshSendResult::fail(chat::MeshOperationFailure::NotReady, 0, 1);
    assert(sink.sendMessage(send).failure == ui::UiActionFailure::NotReady);
    send.conversation = destination;
    service.result = chat::MeshSendResult::fail(chat::MeshOperationFailure::PeerKeyMissing);
    const auto failed = sink.sendMessage(send);
    assert(failed.failure == ui::UiActionFailure::PeerKeyMissing);
    UiController retry;
    retry.handleComposeSendDone(failed.ok, false);
    assert(retry.draft == "unsent draft" && retry.navigations == 0);
    service.result = chat::MeshSendResult::success(123);
    const auto accepted = sink.sendMessage(send);
    assert(accepted.ok);
    retry.handleComposeSendDone(accepted.ok, false);
    assert(retry.draft.empty() && retry.navigations == 1);
    service.stored_failed = true;
    assert(!sink.sendMessage(send).ok);
    for (bool ok : {false, true})
    {
        UiController timed_out;
        timed_out.handleComposeSendDone(ok, true);
        assert(timed_out.navigations == 0 && timed_out.draft == "unsent draft");
    }
    UiController elsewhere;
    elsewhere.state_ = UiController::State::Conversation;
    elsewhere.handleComposeSendDone(true, false);
    assert(elsewhere.navigations == 0);
}
