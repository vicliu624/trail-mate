/**
 * @file chat_voice_runtime.cpp
 * @brief Global binding for the optional isolated VMP voice UI port.
 */

#include "ui/chat_voice_runtime.h"

namespace ui::chat_voice
{
namespace
{

IVoiceMessageRuntime* s_runtime = nullptr;

} // namespace

void setRuntime(IVoiceMessageRuntime* runtime)
{
    s_runtime = runtime;
}

bool isRuntimeBound()
{
    return s_runtime != nullptr;
}

bool isAvailable()
{
    return s_runtime && s_runtime->isAvailable();
}

bool canRecordAndSend()
{
    return s_runtime && s_runtime->canRecordAndSend();
}

bool supportsRecording(const SendRequest& request)
{
    return s_runtime && ::communication::business::voice::valid(request) && s_runtime->supportsRecording(request);
}

bool canRecordAndSend(const SendRequest& request)
{
    return supportsRecording(request) && canRecordAndSend();
}

StartResult requestRecordAndSend(const SendRequest& request)
{
    return supportsRecording(request) ? s_runtime->requestRecordAndSend(request)
                                      : StartResult::Unsupported;
}

bool requestStopRecording()
{
    return s_runtime && s_runtime->requestStopRecording();
}

bool isOutboundActive()
{
    return s_runtime && s_runtime->isOutboundActive();
}

std::size_t listMessages(MessageSummary* out_messages, std::size_t capacity)
{
    if (!s_runtime || !out_messages || !capacity)
    {
        return 0U;
    }
    const auto count = s_runtime->listMessages(out_messages, capacity);
    return count <= capacity ? count : 0U;
}

int unreadCount(uint8_t active_protocol)
{
    if (!s_runtime || !active_protocol)
    {
        return 0;
    }
    MessageSummary messages[kMaxMessages];
    const auto count = listMessages(messages, kMaxMessages);
    int unread = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& message = messages[i];
        if (message.presentation_protocol == active_protocol && ::communication::business::voice::unread(message))
        {
            ++unread;
        }
    }
    return unread;
}

const char* previewKey(const MessageSummary& summary)
{
    if (summary.outgoing && summary.delivery == DeliveryState::Sending)
    {
        return "Voice message (Sending...)";
    }
    if (summary.outgoing && summary.delivery == DeliveryState::Failed)
    {
        return "Voice message (Failed)";
    }
    return "Voice message";
}

bool markConversationRead(const SendRequest& target, const VisibleClips& visible)
{
    if (!s_runtime || !::communication::business::voice::valid(target) || !visible.count || visible.count > kMaxMessages)
        return false;
    const bool broadcast = target.target_id == UINT32_MAX;
    return s_runtime->markConversationRead(target.presentation_protocol, target.presentation_channel,
                                           broadcast ? 0U : target.target_id, broadcast, &visible);
}

bool markConversationRead(uint8_t presentation_protocol,
                          uint8_t presentation_channel,
                          uint32_t peer_id,
                          bool broadcast)
{
    if (!presentation_protocol || presentation_channel > 7U ||
        broadcast != (peer_id == 0U) || peer_id == UINT32_MAX)
    {
        return false;
    }
    return s_runtime && s_runtime->markConversationRead(presentation_protocol,
                                                        presentation_channel,
                                                        peer_id,
                                                        broadcast);
}

std::size_t listReceivedMessages(MessageSummary* out_messages,
                                 std::size_t capacity)
{
    return listMessages(out_messages, capacity);
}

bool requestPlayback(uint64_t local_id, const SendRequest* expected)
{
    return s_runtime && local_id && (!expected || ::communication::business::voice::valid(*expected)) &&
           s_runtime->requestPlayback(local_id, expected);
}

} // namespace ui::chat_voice
