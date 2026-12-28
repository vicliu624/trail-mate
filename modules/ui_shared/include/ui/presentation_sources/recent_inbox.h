#pragma once

#include "chat/infra/mesh_protocol_utils.h"
#include "chat_presentation_adapters/chat_conversation_mapper.h"
#include "ui/presentation_sources/inbox_summary.h"
#include "ui/screens/chat/chat_page_runtime.h"

#include <algorithm>
#include <array>
#include <vector>

namespace ui::presentation_sources
{
using RecentId = ::ui::chat::ConversationId;

inline bool openRecent(const RecentId& id, const ::communication::business::PeerKey& peer = {})
{
    const chat::ConversationRequest request{id, chat::ConversationMode::History, peer};
    if (!request.isValid() || !app::hasAppFacade()) return false;
    ::chat::ConversationId native;
    const bool mesh = chat_presentation_adapters::toCoreConversationId(id, native);
    bool allowed = false;
    if (mesh)
    {
#if !defined(TRAIL_MATE_FINAL_IDF_NO_APP_FACADE)
        const auto& service = app::messagingFacade().getChatService();
        allowed = service.isDataReady() && native.channel != ::chat::ChannelId::TEAM &&
                  native.protocol == service.getActiveProtocol() &&
                  chat_presentation_adapters::toUiConversationId(native) == id;
        if (id.kind == chat::ConversationKind::DirectPeer)
        {
            if (::chat::infra::isReticulumMeshProtocol(native.protocol) && !id.hasReticulumDestinationHash()) return false;
            if (request.hasPeer())
            {
                auto& contacts = app::messagingFacade().getContactService();
                ::chat::contacts::PeerBrowseEntry current;
                if (!allowed || !contacts.findEntry(native.peer, current) || current.key() != peer ||
                    !contacts.hasUniqueAddress(current)) return false;
            }
        }
#endif
    }
    else
    {
        ProductCommunication::forEachInbox([&](auto source)
                                           { if (id.protocol == source.protocol) allowed = source.canOpen(id); });
    }
    return allowed && ::chat::ui::runtime::openChat(request);
}

// The widget owns the fixed scratch. Preview pointers are borrowed only while
// the visitor runs. Neither the complete text list nor audio is retained.
template <std::size_t Capacity>
class RecentInbox
{
  public:
    template <class Visit>
    std::size_t refresh(Visit visit)
    {
        std::size_t total = 0;
        std::vector<::chat::ConversationMeta> rows;
#if !defined(TRAIL_MATE_FINAL_IDF_NO_APP_FACADE)
        if (app::hasAppFacade() && app::messagingFacade().getChatService().isDataReady())
        {
            const auto& service = app::messagingFacade().getChatService();
            const auto protocol = service.getActiveProtocol();
            const auto count = ::ui::chat_voice::isAvailable()
                                   ? ::ui::chat_voice::listMessages(voice_, ::ui::chat_voice::kMaxMessages)
                                   : 0U;
            // A recent voice clip can belong to a text thread far outside
            // the visible prefix. Merge against all identities before paging.
            rows = service.getConversations(0, count ? 0 : Capacity, &total);
            for (auto& row : rows)
                if (!::chat::hasReticulumDestinationIdentity(row.id.reticulum_identity) &&
                    ::chat::hasReticulumDestinationIdentity(row.reticulum_identity))
                    row.id.reticulum_identity = row.reticulum_identity;
            if (count)
            {
                total += ::ui::chat_voice::mergeConversations(
                    static_cast<uint8_t>(protocol), voice_, count, rows,
                    [protocol](uint8_t channel, uint32_t peer)
                    { return ::chat::ConversationId(static_cast<::chat::ChannelId>(channel), peer, protocol); },
                    [](const auto& summary)
                    { return ::ui::i18n::tr(::ui::chat_voice::previewKey(summary)); });
                // Stable selection of just the visible prefix. Avoid a second
                // full sort and its allocation on the dashboard refresh path.
                for (std::size_t i = 0; i < Capacity && i < rows.size(); ++i)
                {
                    const auto first = rows.begin() + i;
                    const auto best = std::max_element(first, rows.end(), [](const auto& a, const auto& b)
                                                       { return a.last_timestamp < b.last_timestamp; });
                    if (first != best) std::rotate(first, best, best + 1);
                }
            }
        }
#endif
        std::size_t count = 0;
#if !defined(ARDUINO_T_WATCH_S3)
        ProductCommunication::forEachInbox(
            [&](auto source)
            {
                const auto capacity = source.limit(Capacity);
                std::size_t available = 0;
                const auto written = source.recent(additional_.data() + count, capacity, available);
                if (written > capacity || written > available) return;
                for (std::size_t i = 0; i < written; ++i)
                {
                    const auto& id = additional_[count + i].id;
                    if (!id.isValid() || id.protocol != source.protocol) return;
                }
                count += written;
                total += available;
            });
#endif
        // The auxiliary prefix is tiny. Preserve registration and receive
        // order on equal timestamps without allocating a sorting buffer.
        for (std::size_t i = 1; i < count; ++i)
            for (std::size_t j = i; j && additional_[j - 1].last_timestamp < additional_[j].last_timestamp; --j)
                std::swap(additional_[j - 1], additional_[j]);

        std::size_t core = 0, next = 0;
        for (std::size_t i = 0; i < Capacity; ++i)
        {
            if (next < count && (core == rows.size() || additional_[next].last_timestamp > rows[core].last_timestamp))
            {
                const auto& row = additional_[next++];
                visit(row.id, row.title.c_str(), row.subtitle.c_str(), row.unread_count);
                continue;
            }
            if (core == rows.size()) break;
            auto& row = rows[core++];
            if (row.name.empty()) row.name = defaultPeerTitle(row.id.peer);
            visit(chat_presentation_adapters::toUiConversationId(row.id), row.name.c_str(), row.preview.c_str(), row.unread);
        }
        return total;
    }

  private:
    static constexpr std::size_t auxiliaryCapacity()
    {
        std::size_t count = 0;
#if !defined(ARDUINO_T_WATCH_S3)
        ProductCommunication::forEachInbox([&](auto source)
                                           { count += source.limit(Capacity); });
#endif
        return count;
    }

    ::ui::chat_voice::MessageSummary voice_[::ui::chat_voice::kMaxMessages]{};
    std::array<chat::ConversationRow, auxiliaryCapacity()> additional_{};
};
} // namespace ui::presentation_sources
