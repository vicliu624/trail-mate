/**
 * @file chat_voice_runtime.h
 * @brief Narrow UI port for the isolated VMP voice-message feature.
 *
 * The shared chat UI depends on this port instead of a radio, MQTT, or chat
 * transport implementation. Registering an implementation is optional; on
 * devices without VMP support the compose screen simply has no voice action.
 *
 * A registered runtime and a runtime that is immediately ready to send are
 * intentionally different states.  The latter can be delayed while the
 * durable attachment inbox is restored after boot. Compose checks the
 * requested target and capture capability before offering Voice.
 */

#pragma once

#include "../../../core_communication/include/communication/voice.h"
#include <cstddef>
#include <cstdint>

namespace ui::chat_voice
{

using ::communication::business::voice::conversationPeer;
using ::communication::business::voice::DeliveryState;
using ::communication::business::voice::kMaxMessages;
using ::communication::business::voice::matchesConversation;
using ::communication::business::voice::mergeConversations;
using ::communication::business::voice::MessageSummary;
using ::communication::business::voice::VisibleClips;

enum class StartResult : uint8_t
{
    Queued = 1,
    Unsupported = 2,
    Busy = 3,
    PrivateContactUnverified = 4,
    ResourceUnavailable = 5,
};

using SendRequest = ::communication::business::VoiceTarget;

class IVoiceMessageRuntime
{
  public:
    virtual ~IVoiceMessageRuntime() = default;

    virtual bool isAvailable() const = 0;
    virtual bool supportsRecording(const SendRequest& request) const = 0;
    virtual bool canRecordAndSend() const = 0;
    virtual StartResult requestRecordAndSend(const SendRequest& request) = 0;
    /** Requests that the current press-to-talk capture stop after its current frame. */
    virtual bool requestStopRecording() = 0;
    /** True from accepted press-to-talk until its carrier attempt finishes. */
    virtual bool isOutboundActive() const = 0;
    /**
     * Returns newest-first local VMP messages in both directions.  The
     * presentation layer uses this to merge incoming and outgoing voice
     * attachment messages into one conversation timeline.
     */
    virtual std::size_t listMessages(MessageSummary* out_messages,
                                     std::size_t capacity) const = 0;
    virtual bool markConversationRead(uint8_t presentation_protocol,
                                      uint8_t presentation_channel,
                                      uint32_t peer_id,
                                      bool broadcast, const VisibleClips* visible = nullptr) = 0;
    virtual bool requestPlayback(uint64_t local_id, const SendRequest* expected = nullptr) = 0;
};

/** @brief Binds the device-specific VMP service during platform startup. */
void setRuntime(IVoiceMessageRuntime* runtime);

/** @brief True for any VMP binding, including playback-only devices. */
bool isRuntimeBound();

/** @brief True only when this device has initialized an isolated VMP service. */
bool isAvailable();

/** @brief True when the active VMP carrier currently permits recording/sending. */
bool canRecordAndSend();
bool supportsRecording(const SendRequest& request);
bool canRecordAndSend(const SendRequest& request);

/** @brief Requests an asynchronous record-and-send operation through VMP only. */
StartResult requestRecordAndSend(const SendRequest& request);

/** @brief Ends the current press-to-talk capture without aborting a valid send. */
bool requestStopRecording();

/** @brief True while an accepted local voice capture/send is still active. */
bool isOutboundActive();

/**
 * @brief Retrieves newest-first local VMP summaries; never exposes audio bytes.
 *
 * The result contains both received and locally composed voice messages.  It
 * is intentionally named after a chat timeline, not an inbox, so future
 * attachment presenters do not mistake outgoing VMP records for unavailable
 * data.
 */
std::size_t listMessages(MessageSummary* out_messages, std::size_t capacity);

int unreadCount(uint8_t active_protocol);
const char* previewKey(const MessageSummary& summary);
bool markConversationRead(const SendRequest& target, const VisibleClips& visible);

/** Persists read state for accepted VMP objects in one displayed thread. */
bool markConversationRead(uint8_t presentation_protocol,
                          uint8_t presentation_channel,
                          uint32_t peer_id,
                          bool broadcast);

/**
 * @deprecated Use listMessages().  Kept as a source-compatible wrapper for
 * older UI integrations; it also returns outgoing messages.
 */
std::size_t listReceivedMessages(MessageSummary* out_messages,
                                 std::size_t capacity);

/** @brief Requests asynchronous playback of a local VMP object. */
bool requestPlayback(uint64_t local_id, const SendRequest* expected = nullptr);

} // namespace ui::chat_voice
