#include "ui/chat_voice_runtime.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace
{

class FakeVoiceRuntime final : public ui::chat_voice::IVoiceMessageRuntime
{
  public:
    bool isAvailable() const override
    {
        return available;
    }

    bool canRecordAndSend() const override
    {
        return send_available;
    }

    bool supportsRecording(const ui::chat_voice::SendRequest&) const override
    {
        return capture;
    }

    ui::chat_voice::StartResult requestRecordAndSend(
        const ui::chat_voice::SendRequest& request) override
    {
        last_target = request.target_id;
        last_protocol = request.presentation_protocol;
        last_channel = request.presentation_channel;
        ++request_count;
        return result;
    }

    bool requestStopRecording() override
    {
        ++stop_request_count;
        return stop_result;
    }

    bool isOutboundActive() const override
    {
        return outbound_active;
    }

    std::size_t listMessages(ui::chat_voice::MessageSummary* out_messages,
                             std::size_t capacity) const override
    {
        if (!out_messages || capacity == 0U)
        {
            return 0U;
        }
        const auto count = retained < capacity ? retained : capacity;
        for (std::size_t i = 0; i < count; ++i)
        {
            out_messages[i] = summary;
            out_messages[i].local_id += i;
        }
        return count;
    }

    bool markConversationRead(uint8_t protocol,
                              uint8_t channel,
                              uint32_t peer_id,
                              bool broadcast, const ui::chat_voice::VisibleClips* visible) override
    {
        read_visible = visible ? *visible : ui::chat_voice::VisibleClips{};
        read_protocol = protocol;
        read_channel = channel;
        read_peer = peer_id;
        read_broadcast = broadcast;
        ++read_request_count;
        return read_result;
    }

    bool requestPlayback(uint64_t local_id, const ui::chat_voice::SendRequest* expected) override
    {
        if (expected && !ui::chat_voice::matchesConversation(summary, *expected)) return false;
        played_id = local_id;
        return playback_result;
    }

    bool available = true;
    ui::chat_voice::VisibleClips read_visible{};
    bool capture = true;
    std::size_t retained = 1U;
    bool send_available = true;
    uint32_t last_target = 0U;
    uint32_t request_count = 0U;
    uint8_t last_protocol = 0U;
    uint8_t last_channel = 0U;
    uint8_t read_protocol = 0U;
    uint8_t read_channel = 0U;
    uint32_t read_peer = 0U;
    bool read_broadcast = false;
    uint32_t read_request_count = 0U;
    bool read_result = true;
    mutable ui::chat_voice::MessageSummary summary{
        0xF00DU,
        9U,
        0U,
        123U,
        2000U,
        false,
        true,
        true,
        ui::chat_voice::DeliveryState::Sending,
        1U,
        0U,
        false};
    uint64_t played_id = 0U;
    bool playback_result = true;
    uint32_t stop_request_count = 0U;
    bool stop_result = true;
    bool outbound_active = false;
    ui::chat_voice::StartResult result = ui::chat_voice::StartResult::Queued;
};

void test_unbound_runtime_is_safe()
{
    ui::chat_voice::setRuntime(nullptr);
    assert(!ui::chat_voice::isRuntimeBound());
    assert(!ui::chat_voice::isAvailable());
    assert(!ui::chat_voice::canRecordAndSend());
    assert(ui::chat_voice::requestRecordAndSend({1U, 1U, 0U}) ==
           ui::chat_voice::StartResult::Unsupported);
}

void test_runtime_forwards_without_transport_coupling()
{
    FakeVoiceRuntime runtime{};
    ui::chat_voice::setRuntime(&runtime);

    assert(ui::chat_voice::isRuntimeBound());
    assert(ui::chat_voice::isAvailable());
    assert(ui::chat_voice::canRecordAndSend());
    assert(ui::chat_voice::requestRecordAndSend({0x11223344U, 1U, 1U}) ==
           ui::chat_voice::StartResult::Queued);
    assert(runtime.request_count == 1U);
    assert(runtime.last_target == 0x11223344U);
    assert(runtime.last_protocol == 1U);
    assert(runtime.last_channel == 1U);
    assert(ui::chat_voice::requestStopRecording());
    assert(runtime.stop_request_count == 1U);
    runtime.outbound_active = true;
    assert(ui::chat_voice::isOutboundActive());

    runtime.available = false;
    runtime.send_available = false;
    runtime.result = ui::chat_voice::StartResult::PrivateContactUnverified;
    // Runtime binding is stable across transient storage/carrier readiness.
    // Compose uses this state to keep the compact Voice control visible.
    assert(ui::chat_voice::isRuntimeBound());
    assert(!ui::chat_voice::isAvailable());
    assert(!ui::chat_voice::canRecordAndSend());
    assert(ui::chat_voice::requestRecordAndSend({0x55667788U, 4U, 0U}) ==
           ui::chat_voice::StartResult::PrivateContactUnverified);
    assert(runtime.request_count == 2U);
    assert(runtime.last_target == 0x55667788U);
    assert(runtime.last_protocol == 4U);

    ui::chat_voice::MessageSummary summaries[1] = {};
    assert(ui::chat_voice::listMessages(summaries, 1U) == 1U);
    assert(summaries[0].local_id == runtime.summary.local_id);
    assert(summaries[0].source_unverified);
    assert(summaries[0].outgoing);
    assert(summaries[0].delivery == ui::chat_voice::DeliveryState::Sending);
    assert(!summaries[0].read);
    assert(ui::chat_voice::markConversationRead(1U, 0U, 9U, false));
    assert(runtime.read_request_count == 1U);
    assert(runtime.read_protocol == 1U);
    assert(runtime.read_channel == 0U);
    assert(runtime.read_peer == 9U);
    assert(!runtime.read_broadcast);
    // The legacy name is intentionally only a source-compatible alias.  It
    // must expose the exact same mixed-direction timeline rather than
    // restoring the old receive-only meaning.
    assert(ui::chat_voice::listReceivedMessages(summaries, 1U) == 1U);
    assert(summaries[0].outgoing);
    assert(ui::chat_voice::requestPlayback(summaries[0].local_id));
    assert(runtime.played_id == summaries[0].local_id);

    ui::chat_voice::setRuntime(nullptr);
    assert(!ui::chat_voice::isRuntimeBound());
}

void test_recording_requires_supported_target_and_capture()
{
    using namespace ui::chat_voice;
    FakeVoiceRuntime runtime;
    setRuntime(&runtime);
    const SendRequest broadcast{UINT32_MAX, 5U, 7U};
    assert(canRecordAndSend(broadcast));
    assert(requestRecordAndSend({0U, 5U, 0U}) == StartResult::Unsupported);
    assert(requestRecordAndSend({42U, 0U, 0U}) == StartResult::Unsupported);
    assert(requestRecordAndSend({42U, 5U, 8U}) == StartResult::Unsupported);
    assert(!markConversationRead(5U, 7U, 0U, false));
    assert(!markConversationRead(5U, 7U, 42U, true));
    assert(runtime.read_request_count == 0U);
    runtime.capture = false;
    assert(isAvailable() && !supportsRecording(broadcast) && !canRecordAndSend(broadcast));
    assert(requestRecordAndSend(broadcast) == StartResult::Unsupported);
    assert(runtime.request_count == 0U);
    runtime.capture = true;
    runtime.send_available = false;
    assert(supportsRecording(broadcast) && !canRecordAndSend(broadcast));
    runtime.send_available = true;
    assert(requestRecordAndSend(broadcast) == StartResult::Queued);
    assert(runtime.last_target == UINT32_MAX);
    setRuntime(nullptr);
}

void test_active_voice_projection_counts_and_preview()
{
    using namespace ui::chat_voice;
    FakeVoiceRuntime runtime;
    auto& received = runtime.summary;
    received.presentation_protocol = 5;
    received.private_message = true;
    received.outgoing = false;
    received.delivery = DeliveryState::Received;
    received.target_id = 11;
    runtime.retained = kMaxMessages;
    setRuntime(&runtime);
    assert(unreadCount(5) == static_cast<int>(kMaxMessages));
    assert(unreadCount(1) == 0);
    received.read = true;
    assert(unreadCount(5) == 0);
    received.read = false;
    assert(matchesConversation(received, 5, 0, 9, false));
    const SendRequest target{9, 5, 0};
    assert(matchesConversation(received, target));
    runtime.capture = runtime.send_available = false;
    assert(!supportsRecording(target) && !canRecordAndSend(target));
    assert(requestPlayback(received.local_id, &target));
    const SendRequest other_channel{9, 5, 1};
    assert(!requestPlayback(received.local_id, &other_channel));
    VisibleClips visible;
    const auto ref = ::communication::business::voice::reference(received);
    assert(ref.kind == ::communication::business::MessageKind::Voice && ref.local_id == received.local_id);
    visible.add(ref, target);
    visible.add(ref, target);
    assert(visible.count == 1 && markConversationRead(target, visible));
    assert(runtime.read_visible.contains(received.local_id) && !runtime.read_visible.contains(received.local_id + 1));
    assert(!matchesConversation(received, 5, 0, 0, true));
    assert(!matchesConversation(received, 5, 1, 9, false));
    assert(!matchesConversation(received, 1, 0, 9, false));
    auto outgoing = received;
    outgoing.outgoing = true;
    outgoing.sender_id = 11;
    outgoing.target_id = 9;
    outgoing.delivery = DeliveryState::Failed;
    assert(matchesConversation(outgoing, 5, 0, 9, false));
    auto other = received;
    other.presentation_protocol = 1;
    auto broadcast = received;
    broadcast.private_message = false;
    broadcast.target_id = UINT32_MAX;
    assert(matchesConversation(broadcast, 5, 0, 0, true));
    auto invalid = received;
    invalid.sender_id = 0;
    auto missing = outgoing;
    missing.target_id = UINT32_MAX;
    MessageSummary summaries[] = {outgoing, received, other, broadcast, invalid, missing};
    const auto before = ::communication::business::voice::projectionSignature(summaries, 2, target);
    assert(before != 0);
    assert(before == ::communication::business::voice::projectionSignature(summaries, 6, target));
    assert(!::communication::business::voice::projectionSignature(summaries, 6, other_channel));
    struct Row
    {
        uint32_t id = 0, last_timestamp = 0;
        int unread = 0;
        std::string preview;
    };
    std::vector<Row> rows{{9, 101, 2, "text"}};
    const auto key = [](uint8_t, uint32_t peer)
    { return peer; };
    assert(mergeConversations(5, summaries, 6, rows, key, previewKey) == 1);
    assert(rows.size() == 2 && rows[0].unread == 3 && rows[0].last_timestamp == 123);
    assert(rows[0].preview == "Voice message (Failed)");
    assert(rows[1].id == 0 && rows[1].unread == 1 && rows[1].preview == "Voice message");
    rows = {{9, 200, 0, "more recent text"}};
    assert(mergeConversations(5, summaries, 2, rows, key, previewKey) == 0);
    assert(rows[0].preview == "more recent text" && rows[0].unread == 1);
    assert(mergeConversations(5, summaries, kMaxMessages + 1, rows, key, previewKey) == 0);
    assert(rows[0].unread == 1);
    setRuntime(nullptr);
}

} // namespace

int main()
{
    test_unbound_runtime_is_safe();
    test_runtime_forwards_without_transport_coupling();
    test_recording_requires_supported_target_and_capture();
    test_active_voice_projection_counts_and_preview();
    return 0;
}
