#pragma once

#include "app/app_facade_access.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/native_conversation.h"
#include "ui_presentation/common/ui_action_result.h"

namespace ui::presentation_sources
{
// Re-read the owner and channel on each attempt. A menu snapshot or a
// previously enabled editor cannot authorize a later text submission.
inline UiActionFailure meshTextAdmission(const ::chat::ConversationId& target)
{
    using Status = ::chat::channels::Status;
    if (!app::hasAppFacade()) return UiActionFailure::NotReady;
    const auto& config = app::configFacade().readConfig();
    switch (::chat::channels::checkTextTarget(target, config))
    {
    case Status::Disabled:
        return UiActionFailure::TxDisabled;
    case Status::MissingKey:
        return UiActionFailure::ChannelKeyMissing;
    case Status::Unsupported:
        return UiActionFailure::Unsupported;
    case Status::Ready:
        break;
    }

    const auto* adapter = app::messagingFacade().getMeshAdapter();
    if (!adapter || ::chat::infra::canonicalMeshProtocol(adapter->backendProtocol()) !=
                        ::chat::infra::canonicalMeshProtocol(target.protocol)) return UiActionFailure::NotReady;
    return ::chat::native::supportsTextTarget(adapter->getCapabilities(), target)
               ? UiActionFailure::None
               : UiActionFailure::Unsupported;
}

// Offline users can still open valid drafts. Only dispatch requires the
// current network to be ready, including when replaying a failed send.
inline UiActionFailure meshTextDispatch(const ::chat::ConversationId& target)
{
    const auto admission = meshTextAdmission(target);
    if (admission != UiActionFailure::None) return admission;
    const auto* adapter = app::messagingFacade().getMeshAdapter();
    if (!adapter || !adapter->isReady() ||
        ::chat::infra::canonicalMeshProtocol(adapter->backendProtocol()) !=
            ::chat::infra::canonicalMeshProtocol(target.protocol)) return UiActionFailure::NotReady;
    return UiActionFailure::None;
}
} // namespace ui::presentation_sources
