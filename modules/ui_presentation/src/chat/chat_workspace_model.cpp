#include "ui_presentation/chat/chat_workspace_model.h"

#include <chrono>
#include <cstdio>
#include <cstring>

#ifndef CHAT_UI_SEND_TRACE_ENABLE
#define CHAT_UI_SEND_TRACE_ENABLE 0
#endif

#if CHAT_UI_SEND_TRACE_ENABLE
#define CHAT_WORKSPACE_TRACE(...) std::printf(__VA_ARGS__)
#else
#define CHAT_WORKSPACE_TRACE(...)
#endif

namespace ui::chat
{

ChatWorkspaceModel::ChatWorkspaceModel(IChatPresentationSource& source,
                                       IChatActionSink& sink)
    : source_(&source),
      sink_(&sink)
{
}

ChatWorkspaceModel::ChatWorkspaceModel(ConversationBindings providers)
{
    if (providers.valid()) providers_ = providers;
}

bool ChatWorkspaceModel::isCurrent(const ConversationId& id) const
{
    if (!id.isValid()) return false;
    const auto* binding = provider(id);
    return binding ? !binding->current || binding->current(id) : source_ && sink_;
}

uint16_t ChatWorkspaceModel::refreshPeriod() const
{
    const auto* binding = provider(selected_);
    return binding ? binding->refresh_ms : 0;
}

ConversationActions ChatWorkspaceModel::actions(ConversationId id) const
{
    if (!isCurrent(id)) return {};
    if (const auto* route = provider(id))
    {
        auto actions = route->actions(id);
        actions.voice &= actions.voice_target.target_id && actions.voice_target.presentation_protocol &&
                         actions.voice_target.presentation_channel <= 7;
        actions.retry &= route->retry != nullptr;
        actions.share_location &= route->share_marker != nullptr;
        return actions;
    }
    return {};
}

ConversationMenu::Handler ChatWorkspaceModel::resolve(const ConversationId& id, ConversationCommand command) const
{
    const auto* route = provider(id);
    if (!route || !route->menu || !isCurrent(id)) return nullptr;
    const auto menu = route->menu(id);
    switch (command)
    {
    case ConversationCommand::Details:
        return menu.details;
    case ConversationCommand::Ping:
        return menu.ping;
    case ConversationCommand::DeleteHistory:
        return menu.delete_history;
    }
    return nullptr;
}

bool ChatWorkspaceModel::supports(const ConversationId& id, ConversationCommand command) const
{
    return resolve(id, command) != nullptr;
}

UiActionResult ChatWorkspaceModel::invoke(const ConversationId& id, ConversationCommand command)
{
    if (!id.isValid()) return UiActionResult::fail(UiActionFailure::InvalidInput);
    const auto handler = resolve(id, command);
    if (!handler) return UiActionResult::fail(UiActionFailure::Unsupported);
    return handler(id) ? UiActionResult::success() : UiActionResult::fail(UiActionFailure::Rejected);
}

const char* ChatWorkspaceModel::retry(const MessageRef& ref)
{
    const auto* route = provider(selected_);
    if (!route || !ref.isValid() || !communication::business::isConversationContent(ref.kind) ||
        !actions(selected_).retry) return "Retry unavailable";
    return route->retry(selected_, ref);
}

const char* ChatWorkspaceModel::shareMarker(uint8_t icon)
{
    const auto* route = provider(selected_);
    if (!route || !actions(selected_).share_location) return "Message unavailable";
    return route->share_marker(selected_, icon);
}

bool ChatWorkspaceModel::finishSubmission(ChatProtocolKind owner, const SubmissionResult& result)
{
    if (!pending_.request || pending_.request != result.request || owner != selected_.protocol) return false;
    if (result.committed && pending_.conversation.isValid() && pending_.conversation.protocol == owner)
    {
        if (selected_ != pending_.conversation) read_ticket_ = 0;
        selected_ = pending_.conversation;
        message_offset_ = 0;
    }
    cancelPending();
    return true;
}

namespace
{
bool validProjection(const ChatWorkspaceSnapshot& snapshot, const ConversationProvider& route,
                     const ConversationId& selected)
{
    if (!snapshot.header.valid || snapshot.message_count > snapshot.kMaxMessages ||
        snapshot.location_participant_count > snapshot.kMaxLocationParticipants ||
        snapshot.conversation_count > sizeof(snapshot.conversations) / sizeof(snapshot.conversations[0]) ||
        (selected.isValid() && snapshot.selected_conversation != selected)) return false;
    for (size_t i = 0; i < snapshot.conversation_count; ++i)
    {
        const auto& id = snapshot.conversations[i].id;
        if (!id.isValid() || id.protocol != route.protocol) return false;
    }
    for (size_t i = 0; i < snapshot.message_count; ++i)
    {
        const auto& message = snapshot.messages[i];
        if (!selected.isValid() || message.conversation != selected ||
            (!communication::business::isConversationContent(message.ref.kind) &&
             (message.ref.kind != MessageKind::Unsupported || message.retry_allowed || message.text.empty()))) return false;
    }
    return true;
}
} // namespace

bool ChatWorkspaceModel::buildSnapshot(ChatWorkspaceSnapshot& out) const
{
#if CHAT_UI_SEND_TRACE_ENABLE
    const auto started = std::chrono::steady_clock::now();
#endif
    ChatWorkspaceRequest request;
    request.selected = selected_;
    request.conversation_offset = conversation_offset_;
    request.message_offset = message_offset_;
    CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_snapshot begin kind=%u protocol=%u primary=%lu secondary=%lu conv_offset=%u msg_offset=%u\n",
                         static_cast<unsigned>(selected_.kind),
                         static_cast<unsigned>(selected_.protocol),
                         static_cast<unsigned long>(selected_.primary),
                         static_cast<unsigned long>(selected_.secondary),
                         static_cast<unsigned>(conversation_offset_),
                         static_cast<unsigned>(message_offset_));

    const auto* binding = provider(selected_);
    if (!binding && !selected_.isValid() && providers_.count) binding = providers_.entries;
    const auto* source = binding ? binding->source : source_;
    if (!source || (binding && selected_.isValid() && !isCurrent(selected_)) ||
        !source->buildChatWorkspaceSnapshot(request, out) ||
        (binding && !validProjection(out, *binding, selected_)))
    {
        resetChatWorkspaceSnapshot(out);
        out.header.valid = false;
        CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_snapshot reject source=0 elapsed_ms=%lld\n",
                             static_cast<long long>(
                                 std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - started)
                                     .count()));
        return false;
    }
    CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_snapshot end valid=%u conversations=%u messages=%u total=%u elapsed_ms=%lld\n",
                         out.header.valid ? 1U : 0U,
                         static_cast<unsigned>(out.conversation_count),
                         static_cast<unsigned>(out.message_count),
                         static_cast<unsigned>(out.message_total_count),
                         static_cast<long long>(
                             std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - started)
                                 .count()));
    return out.header.valid;
}

bool ChatWorkspaceModel::buildConversationPage(ChatProtocolKind protocol, uint16_t offset,
                                               ChatWorkspaceSnapshot& out) const
{
    ChatWorkspaceRequest request;
    request.conversation_protocol = protocol;
    request.conversation_offset = offset;
    const auto* binding = providers_.find(protocol);
    const auto* source = binding ? binding->source : source_;
    if (!source || !source->buildChatWorkspaceSnapshot(request, out) || !out.header.valid ||
        out.conversation_count > sizeof(out.conversations) / sizeof(out.conversations[0]))
    {
        resetChatWorkspaceSnapshot(out);
        return false;
    }
    for (size_t i = 0; binding && i < out.conversation_count; ++i)
    {
        if (!out.conversations[i].id.isValid() || out.conversations[i].id.protocol != protocol)
        {
            resetChatWorkspaceSnapshot(out);
            return false;
        }
    }
    return true;
}

ChatWorkspaceSnapshot ChatWorkspaceModel::snapshot() const
{
    ChatWorkspaceSnapshot out{};
    (void)buildSnapshot(out);
    return out;
}

ui::UiActionResult ChatWorkspaceModel::selectConversation(ConversationId id)
{
    return open({id});
}

UiActionResult ChatWorkspaceModel::open(const ConversationRequest& request)
{
    if (!request.isValid())
    {
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    const auto& id = request.id;
    const auto* binding = provider(id);
    auto* sink = binding ? binding->sink : sink_;
    if (!sink) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    if (!isCurrent(id)) return UiActionResult::fail(UiActionFailure::NotReady);
    if (request.hasPeer() && !sink->bindRecipient(id, request.peer))
        return UiActionResult::fail(UiActionFailure::PeerUnresolved);
    if (request.mode == ConversationMode::Compose && !actions(id).compose)
        return UiActionResult::fail(UiActionFailure::Unsupported);
    const auto result = sink->selectConversation(id);
    if (result.ok)
    {
        if (id != selected_)
        {
            cancelPending();
            read_ticket_ = 0;
        }
        selected_ = id;
        message_offset_ = 0;
    }
    return result;
}

ui::UiActionResult ChatWorkspaceModel::sendMessage(const char* text)
{
#if CHAT_UI_SEND_TRACE_ENABLE
    const auto started = std::chrono::steady_clock::now();
#endif
    CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_send begin selected=%u kind=%u protocol=%u primary=%lu secondary=%lu text_len=%u\n",
                         selected_.isValid() ? 1U : 0U,
                         static_cast<unsigned>(selected_.kind),
                         static_cast<unsigned>(selected_.protocol),
                         static_cast<unsigned long>(selected_.primary),
                         static_cast<unsigned long>(selected_.secondary),
                         text ? static_cast<unsigned>(std::strlen(text)) : 0U);
    if (!selected_.isValid() || text == nullptr || text[0] == '\0')
    {
        CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_send reject reason=invalid_input elapsed_ms=%lld\n",
                             static_cast<long long>(
                                 std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - started)
                                     .count()));
        return ui::UiActionResult::fail(ui::UiActionFailure::InvalidInput);
    }

    SendMessageView message;
    message.conversation = selected_;
    message.text = text;
    message.text_len = std::strlen(text);
    if (pending_.request) return ui::UiActionResult::fail(ui::UiActionFailure::Busy);
    const auto* binding = provider(selected_);
    auto* sink = binding ? binding->sink : sink_;
    if (!sink) return ui::UiActionResult::fail(ui::UiActionFailure::Unsupported);
    if (binding)
    {
        const auto capability = actions(selected_);
        if (capability.send_failure != UiActionFailure::None)
            return UiActionResult::fail(capability.send_failure);
        if (!capability.compose) return UiActionResult::fail(UiActionFailure::Unsupported);
        if (capability.max_text_bytes && message.text_len > capability.max_text_bytes)
            return UiActionResult::fail(UiActionFailure::InvalidInput);
    }
    Submission ticket{};
    const ui::UiActionResult result = binding ? sink->submit(message, ticket) : sink->sendMessage(message);
    if (result.ok && ticket.request)
    {
        if (!binding->updates || !ticket.conversation.isValid() || ticket.conversation.protocol != selected_.protocol)
            return UiActionResult::fail(UiActionFailure::StorageError);
        pending_ = ticket;
    }
    CHAT_WORKSPACE_TRACE("[ChatUiTrace] stage=workspace_send end ok=%u failure=%u elapsed_ms=%lld\n",
                         result.ok ? 1U : 0U,
                         static_cast<unsigned>(result.failure),
                         static_cast<long long>(
                             std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - started)
                                 .count()));
    return result;
}

UiActionResult ChatWorkspaceModel::markVisibleRead(const ChatWorkspaceSnapshot& page)
{
    if (!selected_.isValid() || !page.header.valid || page.selected_conversation != selected_ ||
        message_offset_ || page.message_offset || page.has_newer_messages ||
        page.message_count > page.kMaxMessages) return UiActionResult::fail(UiActionFailure::InvalidInput);
    if (!page.message_count) return UiActionResult::success();
    const auto* route = provider(selected_);
    auto* sink = route ? route->sink : sink_;
    if (!sink) return UiActionResult::fail(UiActionFailure::Unsupported);
    const MessageRef* last = nullptr;
    for (size_t i = 0; i < page.message_count; ++i)
    {
        const auto& row = page.messages[i];
        if (row.conversation != selected_) return UiActionResult::fail(UiActionFailure::InvalidInput);
        if (!row.outgoing) last = &row.ref;
    }
    if (!last) return UiActionResult::success();
    if (!last->local_id) return UiActionResult::fail(UiActionFailure::InvalidInput);
    uint64_t ticket = 0;
    if (!isCurrent(selected_)) return UiActionResult::fail(UiActionFailure::NotReady);
    const auto result = sink->markReadThrough(selected_, *last, ticket);
    if (result.ok)
    {
        read_ticket_ = ticket;
        if (!ticket && route && route->read_committed) route->read_committed();
    }
    return result;
}

bool ChatWorkspaceModel::pollReadResult(bool& committed)
{
    const auto* route = provider(selected_);
    if (!read_ticket_ || !route || !route->updates ||
        !route->updates->takeReadResult(read_ticket_, committed)) return false;
    read_ticket_ = 0;
    if (committed && route->read_committed) route->read_committed();
    return true;
}

ConversationId ChatWorkspaceModel::selectedConversation() const
{
    return selected_;
}

void ChatWorkspaceModel::setConversationOffset(uint16_t offset)
{
    conversation_offset_ = offset;
}

void ChatWorkspaceModel::setMessageOffset(uint16_t offset)
{
    message_offset_ = offset;
}

uint16_t ChatWorkspaceModel::conversationOffset() const
{
    return conversation_offset_;
}

uint16_t ChatWorkspaceModel::messageOffset() const
{
    return message_offset_;
}

} // namespace ui::chat
