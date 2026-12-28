#pragma once

#include "ui/runtime/ui_feedback.h"
#include "ui_presentation/chat/chat_workspace_model.h"

namespace ui::presentation_sources
{
inline const char* local_text_send_failure_message(::ui::UiActionResult result)
{
    switch (result.failure)
    {
    case ::ui::UiActionFailure::ChannelKeyMissing:
        return "Channel key missing";
    case ::ui::UiActionFailure::PeerKeyMissing:
        return "Peer key missing";
    case ::ui::UiActionFailure::PeerUnresolved:
        return "Peer unresolved; retry Send";
    case ::ui::UiActionFailure::TxDisabled:
        return "TX disabled";
    case ::ui::UiActionFailure::RadioOffline:
        return "Radio offline";
    case ::ui::UiActionFailure::DutyCycleLimited:
        return "TX rate limited";
    case ::ui::UiActionFailure::RadioTxFailed:
        return "Radio TX failed";
    case ::ui::UiActionFailure::LocalIdentityMissing:
        return "Identity missing";
    case ::ui::UiActionFailure::Busy:
        return "Radio busy";
    case ::ui::UiActionFailure::Unsupported:
        return "Conversation unsupported";
    case ::ui::UiActionFailure::InvalidInput:
        return "Message unavailable";
    case ::ui::UiActionFailure::NotReady:
        return "Radio not ready";
    case ::ui::UiActionFailure::Rejected:
    case ::ui::UiActionFailure::StorageError:
    case ::ui::UiActionFailure::None:
    default:
        return "Send failed";
    }
}

enum class DraftOutcome : uint8_t
{
    Retain,
    Waiting,
    Accepted
};

// Use the same synchronous and asynchronous editor policy from every entry
// point. A post-send storage warning is already owned by the store/sink.
inline DraftOutcome submitDraft(chat::ChatWorkspaceModel& model, const char* text)
{
    if (model.pendingSubmission()) return DraftOutcome::Waiting;
    if (!text || !*text) return DraftOutcome::Retain;
    const auto* route = model.provider(model.selectedConversation());
    const auto result = model.sendMessage(text);
    if (model.pendingSubmission()) return DraftOutcome::Waiting;
    if (!result.ok)
    {
        const auto explain = route && route->failure_message ? route->failure_message : local_text_send_failure_message;
        ::ui::feedback::show_notice(explain(result), 2000);
        return DraftOutcome::Retain;
    }
    if (route && route->accepted_message && result.failure != UiActionFailure::StorageError)
        ::ui::feedback::show_notice(route->accepted_message, 1400);
    return DraftOutcome::Accepted;
}
} // namespace ui::presentation_sources
