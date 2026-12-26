#pragma once
#include "radio_aprs/aprs_service.h"
#include <algorithm>
#include <array>
#include <memory>
#include <new>
#include <vector>

namespace aprs::runtime
{
inline bool sameAddress(const communication::Address& a, const communication::Address& b)
{
    if (a.protocol != b.protocol || a.value.index() != b.value.index()) return false;
    if (const auto* x = std::get_if<communication::AprsStationId>(&a.value))
    {
        const auto& y = std::get<communication::AprsStationId>(b.value);
        return x->ssid == y.ssid && x->callsign.size == y.callsign.size && x->callsign.size <= 6 && std::equal(x->callsign.bytes.begin(), x->callsign.bytes.begin() + x->callsign.size, y.callsign.bytes.begin());
    }
    if (const auto* x = std::get_if<communication::AprsGroupAddress>(&a.value))
    {
        const auto& y = std::get<communication::AprsGroupAddress>(b.value);
        return x->addressee.size == y.addressee.size && x->addressee.size <= 9 && std::equal(x->addressee.bytes.begin(), x->addressee.bytes.begin() + x->addressee.size, y.addressee.bytes.begin());
    }
    return false;
}
// A revision-qualified index borrows record positions, never entire message or
// conversation copies. Owners serialize it with the corresponding read model.
class ConversationIndex
{
  public:
    static constexpr std::size_t kCapacity = 256;

  private:
    struct Entry
    {
        std::uint16_t latest = 0, unread = 0;
    };
    std::array<Entry, kCapacity> entries_{};
    const MessageView* source_ = nullptr;
    std::size_t source_size_ = 0, count_ = 0;
    std::uint64_t revision_ = 0;
    bool valid_ = false;

    static bool sameKey(const communication::ConversationKey& a, const communication::ConversationKey& b)
    {
        return sameAddress(a.local, b.local) && sameAddress(a.peer, b.peer);
    }
    void rebuild(const std::vector<MessageView>& messages, std::uint64_t revision)
    {
        count_ = 0;
        for (std::size_t i = 0; i < messages.size(); ++i)
        {
            const auto& message = messages[i];
            std::size_t slot = 0;
            while (slot < count_ && !sameKey(messages[entries_[slot].latest].conversation, message.conversation)) ++slot;
            if (slot == count_)
            {
                entries_[count_++] = {static_cast<std::uint16_t>(i), 0};
            }
            auto& entry = entries_[slot];
            const auto id = messages[entry.latest].local_id;
            if (!id || message.local_id > id) entry.latest = static_cast<std::uint16_t>(i);
            if (message.unread && entry.unread < UINT16_MAX) ++entry.unread;
        }
        std::sort(entries_.begin(), entries_.begin() + count_, [&](const auto& a, const auto& b)
                  { return messages[a.latest].local_id > messages[b.latest].local_id; });
        revision_ = revision;
        source_ = messages.data();
        source_size_ = messages.size();
        valid_ = true;
    }
    static void fill(ConversationView& row, const MessageView& message, std::uint16_t unread)
    {
        row = {};
        row.key = message.conversation;
        row.latest = message;
        row.unread = unread;
        if (const auto* peer = std::get_if<communication::AprsStationId>(&row.key.peer.value))
        {
            row.title.size = static_cast<std::uint16_t>(std::min<std::size_t>(peer->callsign.size, peer->callsign.bytes.size()));
            std::copy_n(peer->callsign.bytes.data(), row.title.size, row.title.bytes.data());
            if (peer->ssid)
            {
                row.title.bytes[row.title.size++] = '-';
                if (peer->ssid >= 10) row.title.bytes[row.title.size++] = '1';
                row.title.bytes[row.title.size++] = static_cast<char>('0' + peer->ssid % 10);
            }
        }
        else if (const auto* group = std::get_if<communication::AprsGroupAddress>(&row.key.peer.value))
        {
            row.title.size = static_cast<std::uint16_t>(std::min<std::size_t>(group->addressee.size, group->addressee.bytes.size()));
            std::copy_n(group->addressee.bytes.data(), row.title.size, row.title.bytes.data());
        }
    }

  public:
    radio_link::Error page(const std::vector<MessageView>& messages, std::uint64_t revision, PageRequest request,
                           ConversationView* out, std::size_t capacity, PageResult& result)
    {
        result = {};
        if (capacity && !out) return radio_link::Error::InvalidInput;
        if (messages.size() > kCapacity)
        {
            valid_ = false;
            return radio_link::Error::NoCapacity;
        }
        if (!valid_ || revision_ != revision || source_ != messages.data() || source_size_ != messages.size()) rebuild(messages, revision);
        result.total = static_cast<std::uint32_t>(count_);
        result.revision = revision;
        const auto first = std::min<std::size_t>(request.offset, count_);
        result.written = std::min({std::size_t(request.limit), capacity, count_ - first});
        for (std::size_t i = 0; i < result.written; ++i)
        {
            const auto& entry = entries_[first + i];
            fill(out[i], messages[entry.latest], entry.unread);
        }
        result.has_more = first + result.written < count_;
        return radio_link::Error::None;
    }
};
static_assert(sizeof(ConversationIndex) <= 1152, "Conversation index must contain only compact record metadata");

inline radio_link::Error pageConversations(const std::vector<MessageView>& messages, std::uint64_t revision, PageRequest request,
                                           ConversationView* out, std::size_t capacity, PageResult& result,
                                           std::unique_ptr<ConversationIndex>& index)
{
    result = {};
    if (capacity && !out) return radio_link::Error::InvalidInput;
    if (messages.empty())
    {
        index.reset();
        result.revision = revision;
        return radio_link::Error::None;
    }
    if (messages.size() > ConversationIndex::kCapacity)
    {
        index.reset();
        return radio_link::Error::NoCapacity;
    }
    if (!index) index.reset(new (std::nothrow) ConversationIndex);
    if (!index) return radio_link::Error::NoCapacity;
    return index->page(messages, revision, request, out, capacity, result);
}
} // namespace aprs::runtime
