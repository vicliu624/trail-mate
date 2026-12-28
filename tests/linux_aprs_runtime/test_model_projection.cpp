#include "platform/linux/detail/aprs_model_projection.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#if defined(_MSC_VER)
#include <crtdbg.h>
#endif

namespace allocations
{
struct alignas(std::max_align_t) Header
{
    std::size_t bytes;
};
std::size_t calls = 0, live = 0;
bool fail_next = false;
std::size_t fail_minimum_bytes = 0;
} // namespace allocations
void* operator new(std::size_t bytes)
{
    using namespace allocations;
    if (fail_next && bytes >= fail_minimum_bytes)
    {
        fail_next = false;
        throw std::bad_alloc();
    }
    if (bytes > std::numeric_limits<std::size_t>::max() - sizeof(Header)) throw std::bad_alloc();
    auto* block = static_cast<Header*>(std::malloc(sizeof(Header) + bytes));
    if (!block) throw std::bad_alloc();
    block->bytes = bytes;
    ++calls;
    live += bytes;
    return block + 1;
}
void operator delete(void* pointer) noexcept
{
    if (!pointer) return;
    auto* block = static_cast<allocations::Header*>(pointer) - 1;
    allocations::live -= block->bytes;
    std::free(block);
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete[](void* pointer) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { ::operator delete(pointer); }

namespace
{
using Error = radio_link::Error;
using platform::linux_runtime::detail::ModelProjection;
enum class Fault
{
    None,
    ContactQuery,
    ContactRead,
    PositionQuery,
    PositionRead,
    ContactRevision,
    PositionRevision,
    PositionCount,
    Sizes,
    Recent,
    MessageCount
};
void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}
template <class T>
Error page(const std::vector<T>& rows, aprs::PageRequest page, T* out, std::size_t capacity, aprs::PageResult& result, std::uint64_t revision)
{
    result = {};
    result.total = static_cast<std::uint32_t>(rows.size());
    result.revision = revision;
    const auto offset = std::min<std::size_t>(page.offset, rows.size());
    result.written = std::min({capacity, std::size_t(page.limit), rows.size() - offset});
    result.has_more = offset + result.written < rows.size();
    if (result.written) std::copy_n(rows.data() + offset, result.written, out);
    return Error::None;
}
struct Model final : aprs::IAprsReadModel
{
    std::vector<communication::ContactView> people;
    std::vector<communication::PositionView> positions;
    Fault fault = Fault::None;
    std::uint64_t revision = 42;
    mutable std::size_t maximum_capacity = 0;
    void snapshot(aprs::Snapshot&) const override {}
    Error settings(aprs::Settings&, std::uint64_t&) const override { return Error::Unsupported; }
    Error messages(const communication::ConversationKey&, aprs::PageRequest, aprs::MessageView*, std::size_t, aprs::PageResult&) const override { return Error::Unsupported; }
    Error conversations(aprs::PageRequest, aprs::ConversationView*, std::size_t, aprs::PageResult&) const override { return Error::Unsupported; }
    Error contacts(aprs::PageRequest request, communication::ContactView* out, std::size_t capacity, aprs::PageResult& result) const override
    {
        maximum_capacity = std::max(maximum_capacity, capacity);
        if (fault == (capacity ? Fault::ContactRead : Fault::ContactQuery)) return Error::StorageUnavailable;
        page(people, request, out, capacity, result, revision);
        if (capacity && fault == Fault::ContactRevision) ++result.revision;
        return Error::None;
    }
    Error stations(aprs::PageRequest request, communication::PositionView* out, std::size_t capacity, aprs::PageResult& result) const override
    {
        maximum_capacity = std::max(maximum_capacity, capacity);
        if (fault == (capacity ? Fault::PositionRead : Fault::PositionQuery)) return Error::StorageUnavailable;
        page(positions, request, out, capacity, result, revision);
        if (capacity && fault == Fault::PositionRevision) ++result.revision;
        if (capacity && fault == Fault::PositionCount) ++result.total;
        return Error::None;
    }
};
struct Journal final : aprs::runtime::IJournal
{
    std::vector<aprs::MessageView> rows;
    Fault fault = Fault::None;
    mutable std::size_t maximum_capacity = 0;
    Error append(aprs::MessageView&, bool) override { return Error::Unsupported; }
    Error replace(const aprs::MessageView&) override { return Error::Unsupported; }
    Error sizes(std::size_t& messages, std::size_t& contacts) const override
    {
        if (fault == Fault::Sizes) return Error::StorageUnavailable;
        messages = rows.size();
        contacts = 0;
        return Error::None;
    }
    Error recent(aprs::MessageView* out, std::size_t capacity, std::size_t& written) const override
    {
        maximum_capacity = std::max(maximum_capacity, capacity);
        if (fault == Fault::Recent) return Error::StorageUnavailable;
        written = std::min(capacity, rows.size());
        if (written) std::copy_n(rows.data() + rows.size() - written, written, out);
        if (fault == Fault::MessageCount) ++written;
        return Error::None;
    }
};
void seed(Model& model, Journal& journal, unsigned count)
{
    model.people.resize(count);
    model.positions.resize(count);
    journal.rows.resize(count);
    for (unsigned i = 0; i < count; ++i)
    {
        model.people[i].display_name.size = 1;
        model.people[i].display_name.bytes[0] = static_cast<char>('A' + i % 26);
        model.positions[i].latitude = i + .5;
        journal.rows[i].local_id = i + 1;
    }
}
void publish(ModelProjection& candidate, ModelProjection& current)
{
    candidate.publishTo(current.messages, current.contacts, current.positions);
    current.revision = candidate.revision;
}
void tests()
{
    Model model;
    Journal journal;
    ModelProjection staging, current;
    require(staging.read(model, journal) == Error::None && staging.capacityBytes() == 0, "empty projection allocated record buffers");
    seed(model, journal, 3);
    require(staging.read(model, journal) == Error::None, "small projection failed");
    publish(staging, current);
    require(current.contacts.size() == 3 && current.positions[2].latitude == 2.5 && current.messages[0].local_id == 1, "projection contents changed");
    require(staging.read(model, journal) == Error::None, "second buffer warmup failed");
    publish(staging, current);
    const auto small_bytes = current.capacityBytes() + staging.capacityBytes();
    const auto warmed_calls = allocations::calls;
    for (unsigned i = 0; i < 100; ++i)
    {
        require(staging.read(model, journal) == Error::None, "stable refresh failed");
        publish(staging, current);
    }
    require(allocations::calls == warmed_calls, "stable refresh allocated new buffers");
    require(current.capacityBytes() + staging.capacityBytes() == small_bytes, "stable projection grew");
    const auto revision = current.revision;
    ++model.revision;
    model.people[0].display_name.bytes[0] = 'Z';
    model.positions[0].latitude = 99;
    journal.rows[0].local_id = 999;
    for (const auto fault : {Fault::ContactQuery, Fault::ContactRead, Fault::PositionQuery, Fault::PositionRead,
                             Fault::ContactRevision, Fault::PositionRevision, Fault::PositionCount,
                             Fault::Sizes, Fault::Recent, Fault::MessageCount})
    {
        model.fault = journal.fault = fault;
        require(staging.read(model, journal) != Error::None, "injected failure was published as success");
        require(current.revision == revision && current.contacts[0].display_name.bytes[0] == 'A' &&
                    current.positions[0].latitude == .5 && current.messages[0].local_id == 1,
                "failed candidate modified published storage");
    }
    model.fault = journal.fault = Fault::None;
    require(staging.read(model, journal) == Error::None, "failed projection did not recover");
    publish(staging, current);
    require(current.revision == model.revision && current.contacts[0].display_name.bytes[0] == 'Z' && current.messages[0].local_id == 999,
            "recovered candidate retained stale data");
    seed(model, journal, 300);
    // MSVC Debug allocates an iterator proxy inside vector's noexcept default
    // constructor. Fault the record allocation, not that toolchain-only proxy.
    allocations::fail_minimum_bytes = 256 * sizeof(communication::ContactView);
    allocations::fail_next = true;
    require(staging.read(model, journal) == Error::NoCapacity && !allocations::fail_next, "allocation failure did not return NoCapacity");
    require(current.contacts.size() == 3 && current.messages[0].local_id == 999, "allocation failure modified published snapshot");
    require(staging.read(model, journal) == Error::None, "growth after allocation failure did not recover");
    publish(staging, current);
    require(current.messages.size() == 256 && current.contacts.size() == 256 && current.positions.size() == 256 &&
                current.messages.front().local_id == 45 && current.messages.back().local_id == 300,
            "256-record limit or recent journal ordering changed");
    require(model.maximum_capacity <= 256 && journal.maximum_capacity <= 256, "projection requested an oversized read");
    require(current.messages.capacity() <= 256 && current.contacts.capacity() <= 256 && current.positions.capacity() <= 256,
            "projection capacity exceeded the record ceiling");
    seed(model, journal, 0);
    require(staging.read(model, journal) == Error::None, "empty recovery failed");
    publish(staging, current);
    require(current.capacityBytes() == 0 && staging.capacityBytes() == 0, "empty model retained previous record buffers");
    std::cout << "Projection metadata=" << sizeof(ModelProjection) << " B; empty record allocation=0; three-record double buffer=" << small_bytes
              << " B; 100 warm refreshes added no C++ allocations\n";
}
} // namespace

int main()
{
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    try
    {
        const auto before = allocations::live;
        tests();
        require(allocations::live == before, "projection test left live ordinary C++ allocations");
        std::cout << "Projection failures, revision/count changes, allocation failure, bounded growth, newest records and buffer release passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
