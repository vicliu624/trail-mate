#pragma once

#include "app/app_config.h"
#include "app/app_facade_access.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/chat_service.h"
#include "chat/usecase/peer_commands.h"
#include "ui/localization.h"
#include "ui/runtime/ui_feedback.h"
#include "ui/widgets/reticulum_ping_overlay.h"

namespace ui::presentation_sources::peer_commands
{
using ::chat::peer_commands::Command;
using ::chat::peer_commands::historyTarget;
using ::chat::peer_commands::Target;

inline ::chat::peer_commands::Actions available(const Target& target)
{
    if (!target.selected.key().isValid() || !::app::hasAppFacade()) return {};
    auto& app = ::app::messagingFacade();
    return ::chat::peer_commands::available(target, app.getContactService(), app.getChatService().getActiveProtocol(),
                                            ::app::configFacade().readConfig(), app.getMeshAdapter());
}

inline const char* failureMessage(Command command, const ::chat::MeshActionResult& result)
{
    using Failure = ::chat::MeshOperationFailure;
    const bool call = command == Command::Call;
    switch (result.failure)
    {
    case Failure::InvalidInput:
        return call ? "Invalid peer" : "Ping unavailable";
    case Failure::Unsupported:
        return call ? "Call unsupported" : "Ping unsupported";
    case Failure::NotReady:
        if (result.detail == 1) return "Path requested";
        if (!call && result.detail == 2) return "Path pending";
        return call ? "Wi-Fi gateway unavailable" : "Radio not ready";
    case Failure::PeerKeyMissing:
        return "Peer identity missing";
    case Failure::CryptoFailed:
        return call ? "Call setup failed" : "Ping setup failed";
    case Failure::RadioTxFailed:
        return call ? "Gateway send failed" : "Ping send failed";
    case Failure::TxDisabled:
        return "TX disabled";
    case Failure::RadioOffline:
        return "Radio offline";
    case Failure::DutyCycleLimited:
        return "TX rate limited";
    case Failure::Busy:
        return call ? "Call already active" : "Radio busy";
    case Failure::ChannelKeyMissing:
        return "Key missing";
    case Failure::LocalIdentityMissing:
        return call ? "Identity missing" : "Ping failed";
    case Failure::EncodeFailed:
        return call ? "Call setup failed" : "Ping failed";
    default:
        return call ? "Call failed" : "Ping failed";
    }
}

// A false result leaves the caller responsible for its normal stale-menu
// notice. Once dispatched, exactly one presenter owns the result.
inline bool execute(const Target& target, Command command, const char* name)
{
    if (!::app::hasAppFacade()) return false;
    auto& app = ::app::messagingFacade();
    bool dispatched = false;
    const auto result = ::chat::peer_commands::submit(
        target, command, app.getContactService(), app.getChatService(), ::app::configFacade().readConfig(), app.getMeshAdapter(),
        [&](const auto& address)
        {
            dispatched = true;
            if (command == Command::Ping)
                ::ui::widgets::reticulum_ping::show_loading(address.destination_hash, name);
        });
    if (!dispatched) return false;
    if (command == Command::Ping)
    {
        if (!result.ok) ::ui::widgets::reticulum_ping::show_send_failure(failureMessage(command, result));
    }
    else if (!result.ok)
        ::ui::feedback::show_notice(failureMessage(command, result), 2200);
    else if (name && name[0])
        ::ui::feedback::show_notice(::ui::i18n::format("Calling %s", name).c_str(), 1600);
    else
        ::ui::feedback::show_notice("Calling", 1600);
    return true;
}

struct AddressLabels
{
    char destination[2 * ::chat::kReticulumPeerHashSize + 1] = "--";
    char identity[2 * ::chat::kReticulumPeerHashSize + 1] = "--";

    explicit AddressLabels(const ::chat::ReticulumPeerIdentity& peer)
    {
        if (!peer.valid) return;
        const auto format = [](const uint8_t* hash, char* out)
        {
            if (!::chat::meshPeerHasNonZeroBytes(hash, ::chat::kReticulumPeerHashSize)) return;
            for (size_t i = 0; i < ::chat::kReticulumPeerHashSize; ++i)
            {
                out[2 * i] = ::chat::reticulumHexDigit(hash[i] >> 4);
                out[2 * i + 1] = ::chat::reticulumHexDigit(hash[i]);
            }
        };
        format(peer.destination_hash, destination);
        format(peer.identity_hash, identity);
    }
};
} // namespace ui::presentation_sources::peer_commands
