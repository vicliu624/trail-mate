#pragma once

#include "ui_presentation/chat/chat_action_sink.h"
#include "ui_presentation/chat/chat_presentation_source.h"

namespace ui::chat
{
using ::communication::business::ConversationMode;
using ::communication::business::ConversationRequest;

// Capabilities are for a specific conversation and local identity. The
// provider rechecks them at dispatch. An editable draft need not be sendable.
struct ConversationActions
{
    bool compose = false;
    bool retry = false;
    bool voice = false;
    ::communication::business::VoiceTarget voice_target{};
    bool share_location = false;
    uint16_t max_text_bytes = 0; // 0 uses the device editor's existing limit
    UiActionFailure send_failure = UiActionFailure::Unsupported;
    FixedText<64> compose_title;
};

// Worker results are local evidence about one submission. A later delivery
// acknowledgement updates the timeline; it must not close another editor.
struct SubmissionResult
{
    uint64_t request = 0;
    bool committed = false;
};

// Optional for asynchronous providers. A revision is acknowledged only
// after a consistent read. Implementations own any event cursor and storage.
class IConversationUpdates
{
  public:
    virtual ~IConversationUpdates() = default;
    virtual bool poll(uint64_t pending, SubmissionResult& result, uint64_t& revision) = 0;
    virtual bool takeReadResult(uint64_t, bool&) { return false; }
};

enum class ConversationCommand : uint8_t
{
    Details,
    Ping,
    DeleteHistory,
};

// A menu is a projection of the operations bound to one address. The view
// receives only availability. The model resolves the handler again on use.
struct ConversationMenu
{
    using Handler = bool (*)(const ConversationId&);
    Handler details = nullptr;
    Handler ping = nullptr;
    Handler delete_history = nullptr;
};

// All pointers are borrowed from the target composition. No singleton
// registry, additional queue or provider-specific workspace allocation.
struct ConversationProvider
{
    ChatProtocolKind protocol = ChatProtocolKind::None;
    IChatPresentationSource* source = nullptr;
    IChatActionSink* sink = nullptr;
    IConversationUpdates* updates = nullptr;
    ConversationActions (*actions)(const ConversationId&) = nullptr;
    ConversationMenu (*menu)(const ConversationId&) = nullptr;
    const char* accepted_message = nullptr;
    const char* (*failure_message)(UiActionResult) = nullptr;
    // Synchronous commands return a localized key on failure. Their
    // recipients are always the current, fully qualified conversation.
    const char* (*share_marker)(const ConversationId&, uint8_t icon) = nullptr;
    const char* (*retry)(const ConversationId&, const MessageRef&) = nullptr;
    // For providers with no change cursor, revalidate only the visible scope.
    uint16_t refresh_ms = 0;
    bool (*current)(const ConversationId&) = nullptr;
    void (*read_committed)() = nullptr;
};

struct ConversationBindings
{
    const ConversationProvider* entries = nullptr;
    size_t count = 0;

    const ConversationProvider* find(ChatProtocolKind protocol) const
    {
        if (!entries || protocol == ChatProtocolKind::None) return nullptr;
        for (size_t i = 0; i < count; ++i)
            if (entries[i].protocol == protocol) return entries + i;
        return nullptr;
    }

    bool valid() const
    {
        if (count && !entries) return false;
        for (size_t i = 0; i < count; ++i)
        {
            const auto& entry = entries[i];
            if (!entry.source || !entry.sink || !entry.actions || find(entry.protocol) != &entry) return false;
        }
        return true;
    }
};

} // namespace ui::chat
