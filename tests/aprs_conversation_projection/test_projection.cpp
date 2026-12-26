#include "aprs_runtime/conversation_projection.h"
#include "legacy_projection.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace probe
{
struct alignas(std::max_align_t) Header
{
    std::size_t size;
};
std::size_t live = 0, peak = 0, calls = 0;
bool fail_index = false;
} // namespace probe
void* operator new(std::size_t size)
{
    if (probe::fail_index && size == sizeof(aprs::runtime::ConversationIndex))
    {
        probe::fail_index = false;
        throw std::bad_alloc();
    }
    if (size > std::numeric_limits<std::size_t>::max() - sizeof(probe::Header)) throw std::bad_alloc();
    auto* block = static_cast<probe::Header*>(std::malloc(sizeof(probe::Header) + size));
    if (!block) throw std::bad_alloc();
    block->size = size;
    probe::live += size;
    probe::peak = std::max(probe::peak, probe::live);
    ++probe::calls;
    return block + 1;
}
void operator delete(void* pointer) noexcept
{
    if (!pointer) return;
    auto* block = static_cast<probe::Header*>(pointer) - 1;
    probe::live -= block->size;
    std::free(block);
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* pointer) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { ::operator delete(pointer); }

namespace
{
using namespace aprs;
using runtime::ConversationIndex;
using runtime::pageConversations;
using Error = radio_link::Error;
void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}
communication::Address station(unsigned number, unsigned ssid = 0)
{
    communication::AprsStationId id;
    id.callsign.size = 6;
    id.callsign.bytes = {'T', '0', '0', '0', '0', '0'};
    for (unsigned i = 0; i < 5; ++i)
    {
        id.callsign.bytes[5 - i] = static_cast<char>('0' + number % 10);
        number /= 10;
    }
    id.ssid = static_cast<std::uint8_t>(ssid);
    return {communication::Protocol::Aprs, id};
}
std::vector<MessageView> fixture(unsigned count, unsigned groups)
{
    std::vector<MessageView> messages(count);
    for (unsigned i = 0; i < count; ++i)
    {
        auto& m = messages[i];
        m.local_id = i + 1;
        m.conversation.local = station(1, (i / groups) % 2);
        m.conversation.peer = station(10 + i % groups, i % 16);
        if (groups != 256 && i % 7 == 0)
        {
            communication::AprsGroupAddress group;
            group.addressee.size = 5;
            group.addressee.bytes = {'G', 'R', 'O', 'U', static_cast<char>('A' + i % 3)};
            m.conversation.peer = {communication::Protocol::Aprs, group};
        }
        m.sender = station(10 + i % groups, i % 16);
        m.unread = i % 3 != 0;
        m.outgoing = i % 5 == 0;
        m.state = m.outgoing ? MessageState::WaitingAprsAck : MessageState::Incoming;
        m.text.size = 1;
        m.text.bytes[0] = static_cast<char>('A' + i % 26);
    }
    return messages;
}
void sameRow(const ConversationView& actual, const ConversationView& expected)
{
    require(runtime::sameAddress(actual.key.local, expected.key.local) && runtime::sameAddress(actual.key.peer, expected.key.peer), "conversation identity changed");
    require(actual.latest.local_id == expected.latest.local_id && actual.latest.state == expected.latest.state &&
                actual.latest.text.size == expected.latest.text.size && actual.latest.text.bytes == expected.latest.text.bytes &&
                actual.unread == expected.unread && actual.title.size == expected.title.size && actual.title.bytes == expected.title.bytes,
            "latest message, unread count or title changed");
}
void differential()
{
    std::unique_ptr<ConversationIndex> cache;
    std::vector<ConversationView> out(7);
    PageResult page;
    for (unsigned variant = 0; variant < 60; ++variant)
    {
        auto messages = fixture(variant ? 1 + variant * 37 % 256 : 0, 1 + variant % 23);
        if (variant % 2) std::reverse(messages.begin(), messages.end());
        const auto expected = baseline::projectConversations(messages);
        for (const auto offset : {0u, 1u, 7u, 19u, 255u, UINT32_MAX})
            for (const auto limit : {0u, 1u, 3u, 16u, 65535u})
                for (const auto capacity : {0u, 1u, 7u})
                {
                    require(pageConversations(messages, variant, {offset, static_cast<std::uint16_t>(limit)}, capacity ? out.data() : nullptr, capacity, page, cache) == Error::None, "valid conversation page failed");
                    const auto first = std::min<std::size_t>(offset, expected.size());
                    const auto written = std::min({std::size_t(limit), std::size_t(capacity), expected.size() - first});
                    require(page.total == expected.size() && page.written == written && page.revision == variant &&
                                page.has_more == (first + written < expected.size()),
                            "page metadata changed");
                    for (std::size_t i = 0; i < written; ++i) sameRow(out[i], expected[first + i]);
                }
    }
    auto messages = fixture(256, 256);
    require(pageConversations(messages, 100, {0, 1}, nullptr, 1, page, cache) == Error::InvalidInput && !page.written, "invalid output was accepted");
    cache.reset();
    probe::fail_index = true;
    require(pageConversations(messages, 101, {0, 1}, out.data(), 1, page, cache) == Error::NoCapacity && !cache && !probe::fail_index,
            "index allocation failure was not reported");
    require(pageConversations(messages, 101, {0, 1}, out.data(), 1, page, cache) == Error::None, "index allocation did not recover");
    auto expected = baseline::projectConversations(messages);
    require(expected.size() == 256 && page.total == 256, "full distinct-conversation capacity was not exercised");
    sameRow(out[0], expected[0]);
    auto relocated = messages;
    relocated[3].local_id = 1000;
    expected = baseline::projectConversations(relocated);
    require(pageConversations(relocated, 102, {0, 1}, out.data(), 1, page, cache) == Error::None, "replacement storage failed");
    sameRow(out[0], expected[0]);
    // Rebuild against changed state and ordering, even when storage is reused.
    messages.front().local_id = 999;
    messages.front().unread = false;
    expected = baseline::projectConversations(messages);
    require(pageConversations(messages, 102, {0, 1}, out.data(), 1, page, cache) == Error::None, "changed revision failed");
    sameRow(out[0], expected[0]);
    messages.push_back(messages[0]);
    require(pageConversations(messages, 103, {0, 1}, out.data(), 1, page, cache) == Error::NoCapacity && !cache, "oversized index was accepted");
    messages.clear();
    require(pageConversations(messages, 104, {0, 1}, out.data(), 1, page, cache) == Error::None && !cache && !page.total, "empty model retained an index");
}
void allocationCheck()
{
    auto messages = fixture(256, 256);
    std::unique_ptr<ConversationIndex> index;
    auto out = std::make_unique<ConversationView>();
    PageResult page;
    const auto baseline_live = probe::live;
    probe::peak = baseline_live;
    const auto baseline_calls = probe::calls;
    for (unsigned i = 0; i < 100; ++i)
    {
        const auto rows = baseline::projectConversations(messages);
        require(!rows.empty(), "baseline fixture was empty");
    }
    const auto old_peak = probe::peak - baseline_live, old_calls = probe::calls - baseline_calls;
    const auto cold_live = probe::live;
    require(pageConversations(messages, 1, {0, 1}, out.get(), 1, page, index) == Error::None, "cold page failed");
    const auto retained = probe::live - cold_live;
    const auto warm_calls = probe::calls;
    for (unsigned i = 0; i < 1000; ++i)
        require(pageConversations(messages, 1, {i % 256, 1}, out.get(), 1, page, index) == Error::None, "warm page failed");
    require(probe::calls == warm_calls && probe::live - cold_live == retained, "warm queries allocated or grew an index");
    messages.clear();
    require(pageConversations(messages, 2, {0, 1}, out.get(), 1, page, index) == Error::None && !index && probe::live == cold_live, "empty page did not release cache");
    std::cout << "Conversation queries: legacy_peak_payload=" << old_peak << " legacy_allocations_100_queries=" << old_calls
              << " index_retained_payload=" << retained << " index_size=" << sizeof(ConversationIndex)
              << " warm_allocations_1000_queries=0 empty_index_released=1\n";
}
} // namespace
int main()
{
    try
    {
        const auto before = probe::live;
        differential();
        allocationCheck();
        require(probe::live == before, "conversation test leaked ordinary C++ allocations");
        std::cout << "Conversation differential paging, local/peer SSIDs, groups, shuffled records, revisions, bounds and allocation failure passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
