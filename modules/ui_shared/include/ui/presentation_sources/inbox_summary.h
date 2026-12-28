#pragma once

#include "app/app_facade_access.h"
#include "ui/chat_voice_runtime.h"
#include "ui/localization.h"
#include "ui/presentation_sources/communication_product.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"
#if !defined(TRAIL_MATE_FINAL_IDF_NO_APP_FACADE)
#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#endif
#if !defined(GAT562_NO_TEAM) || !GAT562_NO_TEAM
#include "platform/ui/team_ui_chat_log_store.h"
#include "ui/presentation_sources/team_chat_presentation_source.h"
#include "ui/presentation_sources/team_identity.h"
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/ui/aprs_runtime.h"
#include "ui_aprs_runtime/chat_adapter.h"
#endif

#include <cstdio>
#include <string>

namespace ui::presentation_sources
{
inline std::string defaultPeerTitle(uint32_t peer)
{
    if (!peer) return ::ui::i18n::tr("Broadcast");
#if !defined(TRAIL_MATE_FINAL_IDF_NO_APP_FACADE)
    if (app::hasAppFacade())
    {
        auto name = app::messagingFacade().getContactService().getContactName(peer);
        if (!name.empty()) return name;
    }
#endif
    char buf[16] = {};
    std::snprintf(buf, sizeof(buf), "%08lX", static_cast<unsigned long>(peer));
    return buf;
}

// Each auxiliary source owns its identity and history permission. Read access
// is independent of whether the current account may transmit a reply.
#if !defined(GAT562_NO_TEAM) || !GAT562_NO_TEAM
struct TeamInboxSource
{
    static constexpr auto protocol = chat::ChatProtocolKind::TrailMate;
    static constexpr size_t limit(size_t) { return 1; }
    static int unread(int cached_team_unread) { return cached_team_unread; }
    static bool canOpen(const chat::ConversationId& id) { return isCurrentTeam(id); }
    static size_t recent(chat::ConversationRow* rows, size_t capacity, size_t& total)
    {
        TeamChatPresentationSource source(::team::ui::team_ui_snapshot_store(), ::team::ui::team_ui_chat_log_store());
        total = rows && capacity && source.recentConversation(rows[0]) ? 1U : 0U;
        return total;
    }
};
#endif

#if defined(TRAIL_MATE_LINUX_APRS)
struct RadioInboxSource
{
    static constexpr auto protocol = chat::ChatProtocolKind::Aprs;
    static constexpr size_t limit(size_t requested) { return requested; }
    static int unread(int)
    {
        auto* service = ::platform::ui::aprs::service();
        if (!service) return 0;
        ::aprs::Snapshot status{};
        service->snapshot(status);
        return status.unread_messages;
    }
    static bool canOpen(const chat::ConversationId& id)
    {
        // Validate the complete stored key, including the original local SSID.
        return ::platform::ui::aprs::service() &&
               ::ui::aprs_runtime::conversationKey(id).peer.protocol == ::communication::Protocol::Aprs;
    }
    static size_t recent(chat::ConversationRow* rows, size_t capacity, size_t& total)
    {
        return ::ui::aprs_runtime::chatAdapter().recentConversations(rows, capacity, total);
    }
};
#endif

inline int inboxUnread(int cached_team_unread)
{
    int unread = 0;
#if !defined(TRAIL_MATE_FINAL_IDF_NO_APP_FACADE)
    if (app::hasAppFacade())
    {
        const auto& service = app::messagingFacade().getChatService();
        if (service.isDataReady())
        {
            unread = service.getTotalUnread();
            if (::ui::chat_voice::isAvailable())
                unread += ::ui::chat_voice::unreadCount(static_cast<uint8_t>(service.getActiveProtocol()));
        }
    }
#endif
    ProductCommunication::forEachInbox([&](auto source)
                                       { unread += source.unread(cached_team_unread); });
    return unread;
}

inline void applyRadioStatus(bool& connected)
{
#if defined(TRAIL_MATE_LINUX_APRS)
    if (auto* control = ::platform::ui::aprs::radio())
    {
        radio_link::Snapshot link{};
        control->snapshot(link);
        connected = link.phase == radio_link::Phase::ForwardingRequested ||
                    link.phase == radio_link::Phase::Receiving;
    }
#else
    (void)connected;
#endif
}
} // namespace ui::presentation_sources
