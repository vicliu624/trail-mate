#include "ui/voice_runtime_binding.h"
#include "chat/usecase/voice_attachments.h"
#include <algorithm>
#include <array>

namespace trailmate::linux_ui
{
namespace vmp = ::chat::voice::vmp;
static_assert(vmp::kVoiceInboxCapacity <= ::ui::chat_voice::kMaxMessages);
VoiceRuntimeBinding::VoiceRuntimeBinding(::platform::linux_runtime::IVoiceSource* source, const ::chat::contacts::ContactService* contacts)
    : source_(source), contacts_(contacts)
{
    if (source_) ::ui::chat_voice::setRuntime(this);
}
VoiceRuntimeBinding::~VoiceRuntimeBinding() { release(); }
void VoiceRuntimeBinding::release()
{
    if (source_) ::ui::chat_voice::setRuntime(nullptr);
    source_ = nullptr;
    contacts_ = nullptr;
}
bool VoiceRuntimeBinding::isAvailable() const { return source_ && source_->snapshot().available; }
bool VoiceRuntimeBinding::canRecordAndSend() const { return source_ && source_->snapshot().can_record; }
bool VoiceRuntimeBinding::supportsRecording(const ::ui::chat_voice::SendRequest& request) const
{
    return source_ && source_->supportsRecording(request.target_id, request.presentation_protocol, request.presentation_channel);
}
::ui::chat_voice::StartResult VoiceRuntimeBinding::requestRecordAndSend(const ::ui::chat_voice::SendRequest& request)
{
    using Admission = ::platform::linux_runtime::IVoiceSource::Admission;
    using Start = ::ui::chat_voice::StartResult;
    if (!source_) return Start::Unsupported;
    switch (source_->record(request.target_id, request.presentation_protocol, request.presentation_channel))
    {
    case Admission::Queued:
        return Start::Queued;
    case Admission::Unsupported:
        return Start::Unsupported;
    case Admission::Busy:
        return Start::Busy;
    case Admission::Unverified:
        return Start::PrivateContactUnverified;
    default:
        return Start::ResourceUnavailable;
    }
}
bool VoiceRuntimeBinding::requestStopRecording() { return source_ && source_->stopRecording(); }
bool VoiceRuntimeBinding::isOutboundActive() const { return source_ && source_->snapshot().outbound; }
size_t VoiceRuntimeBinding::listMessages(::ui::chat_voice::MessageSummary* out, size_t capacity) const
{
    if (!source_ || !out) return 0;
    std::array<vmp::VoiceMessageMetadata, vmp::kVoiceInboxCapacity> rows{};
    const auto count = source_->list(rows.data(), rows.size());
    if (count > rows.size()) return 0;
    size_t written = 0;
    for (size_t i = 0; i < count && written < capacity; ++i)
        if (::chat::voice::projectAttachment(rows[i], contacts_, out[written])) ++written;
    return written;
}
bool VoiceRuntimeBinding::markConversationRead(uint8_t protocol, uint8_t channel, uint32_t peer, bool broadcast,
                                               const ::ui::chat_voice::VisibleClips* visible)
{
    return source_ && source_->markRead(protocol, channel, peer, broadcast, visible);
}
bool VoiceRuntimeBinding::requestPlayback(uint64_t id, const ::ui::chat_voice::SendRequest* expected)
{
    return source_ && (!expected || ::chat::voice::canPresent(*expected, contacts_)) && source_->play(id, expected);
}
} // namespace trailmate::linux_ui
