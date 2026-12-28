#include "aprs_runtime/service.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
#include <vector>

namespace probe
{
struct alignas(std::max_align_t) Header
{
    std::size_t size;
};
std::size_t live = 0, record_requests = 0, calls = 0;
bool recording = false;
} // namespace probe
void* operator new(std::size_t size)
{
    if (size > std::numeric_limits<std::size_t>::max() - sizeof(probe::Header)) throw std::bad_alloc();
    auto* block = static_cast<probe::Header*>(std::malloc(sizeof(probe::Header) + size));
    if (!block) throw std::bad_alloc();
    block->size = size;
    ++probe::calls;
    probe::live += size;
    if (probe::recording && (size == 256 * sizeof(aprs::MessageView) || size == 256 * sizeof(communication::ContactView) ||
                             size == 256 * sizeof(communication::PositionView))) ++probe::record_requests;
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
using namespace radio_link;
struct Clock final : IRadioClock
{
    std::uint32_t monotonicMs() const override { return 1000; }
    AcceptedTime acceptedUtc() const override { return {}; }
};
struct Store final : aprs::IAprsSettingsStore
{
    Error load(aprs::Settings& out, std::uint64_t& revision) const override
    {
        out = {};
        revision = 0;
        return Error::None;
    }
    Error compareExchange(std::uint64_t, const aprs::Settings&, std::uint64_t&) override { return Error::Unsupported; }
};
struct Journal final : aprs::runtime::IJournal
{
    Error append(aprs::MessageView&, bool) override { return Error::Unsupported; }
    Error replace(const aprs::MessageView&) override { return Error::Unsupported; }
    Error sizes(std::size_t& messages, std::size_t& contacts) const override
    {
        messages = contacts = 0;
        return Error::None;
    }
    Error recent(aprs::MessageView*, std::size_t capacity, std::size_t& written) const override
    {
        written = 0;
        return capacity ? Error::InvalidInput : Error::None;
    }
};
struct Radio final : IRadioPacketPort
{
    void snapshot(Snapshot& out) const override { out = {}; }
    SubmitResult requestConnect(const PeerBinding&, SessionToken) override { return {}; }
    void requestDisconnect(SessionToken, StopReason) override {}
    SubmitResult submitAx25(const TxRequest&, ByteView) override { return {}; }
    CancelResult cancelTx(SessionToken, RequestId) override { return CancelResult::NotFound; }
    bool pollEvent(Event&) override { return false; }
    bool borrowRxFrame(FrameHandle, ByteView&) const override { return false; }
    void releaseRxFrame(FrameHandle) override {}
};
struct LoadedJournal final : aprs::runtime::IJournal
{
    std::vector<aprs::MessageView> records;
    communication::ConversationKey key;
    LoadedJournal()
    {
        communication::AprsStationId local;
        local.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
        local.callsign.size = 6;
        auto peer = local;
        peer.ssid = 15;
        key = {{communication::Protocol::Aprs, local}, {communication::Protocol::Aprs, peer}};
        records.resize(256);
        for (unsigned i = 0; i < records.size(); ++i)
        {
            auto& row = records[i];
            row.local_id = i + 1;
            row.conversation = key;
            if (i % 2) std::get<communication::AprsStationId>(row.conversation.peer.value).ssid = 10;
            row.state = aprs::MessageState::Incoming;
            row.unread = true;
        }
    }
    Error append(aprs::MessageView&, bool) override { return Error::Unsupported; }
    Error replace(const aprs::MessageView&) override { return Error::Unsupported; }
    Error sizes(std::size_t& messages, std::size_t& contacts) const override
    {
        messages = records.size();
        contacts = 0;
        return Error::None;
    }
    Error recent(aprs::MessageView* out, std::size_t capacity, std::size_t& written) const override
    {
        written = std::min(capacity, records.size());
        if (written) std::copy_n(records.data() + records.size() - written, written, out);
        return Error::None;
    }
};
} // namespace

int main(int argc, char** argv)
{
    const bool baseline = argc == 2 && std::string_view(argv[1]) == "--baseline";
    const bool queries = argc == 2 && std::string_view(argv[1]) == "--queries";
    Clock clock;
    Store store;
    Journal journal;
    Radio radio;
    std::unique_ptr<LoadedJournal> loaded;
    if (queries) loaded = std::make_unique<LoadedJournal>();
    aprs::runtime::IJournal& selected = queries ? static_cast<aprs::runtime::IJournal&>(*loaded) : journal;
    const auto before = probe::live;
    std::size_t constructed = 0, initialized = 0;
    probe::recording = true;
    {
        aprs::runtime::Service service(radio, clock, store, selected);
        constructed = probe::live - before;
        if (service.initialize() != Error::None) return 1;
        initialized = probe::live - before;
        if (queries)
        {
            aprs::MessageView message;
            aprs::ConversationView conversation;
            aprs::PageResult page;
            const auto cold_before = probe::live;
            if (service.conversations({0, 1}, &conversation, 1, page) != Error::None || page.total != 2) return 1;
            const auto cold_payload = probe::live - cold_before;
            const auto warm_calls = probe::calls;
            for (unsigned i = 0; i < 1000; ++i)
            {
                if (service.messages(loaded->key, {i % 128, 1}, &message, 1, page) != Error::None ||
                    page.total != 128 || page.written != 1 || message.local_id != 2 * (i % 128) + 1) return 1;
                if (service.conversations({i % 2, 1}, &conversation, 1, page) != Error::None ||
                    page.total != 2 || page.written != 1 || conversation.latest.local_id != (i % 2 ? 255 : 256)) return 1;
            }
            const auto warm_allocations = probe::calls - warm_calls;
            if (warm_allocations) return 1;
            std::cout << "Loaded core queries: iterations=1000 cold_index_payload=" << cold_payload << " warm_cpp_allocations=" << warm_allocations << '\n';
        }
    }
    probe::recording = false;
    std::cout << (queries ? "Loaded" : "Empty") << " core C++ allocation payload: constructed=" << constructed << " initialized=" << initialized
              << " full_record_requests=" << probe::record_requests << " retained_after_destruction=" << probe::live - before << '\n';
    if (probe::live != before || (!baseline && !queries && probe::record_requests != 0)) return 1;
    return 0;
}
