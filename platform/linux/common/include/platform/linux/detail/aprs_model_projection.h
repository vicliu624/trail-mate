#pragma once

#include "aprs_runtime/service.h"
#include <algorithm>
#include <new>
#include <vector>

namespace platform::linux_runtime::detail
{
// Same retained-record ceiling as the core and the previous fixed workspaces.
inline constexpr std::size_t kProjectionRecords = 256;

template <class T>
void sizeProjectionBuffer(std::vector<T>& buffer, std::size_t count)
{
    count = std::min(count, kProjectionRecords);
    if (!count)
    {
        std::vector<T>{}.swap(buffer);
        return;
    }
    if (buffer.capacity() < count || buffer.capacity() > kProjectionRecords)
    {
        const auto previous = std::min(buffer.capacity(), kProjectionRecords);
        const auto capacity = std::max(count, std::min(kProjectionRecords, previous * 2));
        // Previous staging values are disposable. Do not copy them on growth.
        // Release the discarded buffer before allocating the replacement. A
        // failed growth may clear staging, but never the published snapshot.
        std::vector<T>{}.swap(buffer);
        buffer.reserve(capacity);
        buffer.resize(count);
    }
    else buffer.resize(count);
}

inline radio_link::Error readProjectionContacts(const aprs::IAprsReadModel& model,
                                                std::vector<communication::ContactView>& buffer,
                                                aprs::PageResult& result)
{
    using radio_link::Error;
    aprs::PageResult expected;
    auto error = model.contacts({0, 0}, nullptr, 0, expected);
    if (error != Error::None) return error;
    const auto count = std::min<std::size_t>(expected.total, kProjectionRecords);
    try
    {
        sizeProjectionBuffer(buffer, count);
    }
    catch (const std::bad_alloc&)
    {
        return Error::NoCapacity;
    }
    error = model.contacts({0, static_cast<std::uint16_t>(count)}, buffer.data(), buffer.size(), result);
    if (error != Error::None) return error;
    if (result.revision != expected.revision || result.total != expected.total || result.written != count) return Error::Busy;
    return Error::None;
}

// Worker-owned staging. Swap all three vectors into the public snapshot only
// after read() succeeds. Old public buffers become reusable staging, so steady
// updates allocate no new record buffers and readers never see partial results.
struct ModelProjection
{
    std::vector<aprs::MessageView> messages;
    std::vector<communication::ContactView> contacts;
    std::vector<communication::PositionView> positions;
    std::uint64_t revision = 0;

    void publishTo(std::vector<aprs::MessageView>& public_messages, std::vector<communication::ContactView>& public_contacts,
                   std::vector<communication::PositionView>& public_positions)
    {
        messages.swap(public_messages);
        contacts.swap(public_contacts);
        positions.swap(public_positions);
        // An empty model may never change again. Retire its old buffers now,
        // instead of waiting for another revision-gated read to release them.
        if (public_messages.empty()) sizeProjectionBuffer(messages, 0);
        if (public_contacts.empty()) sizeProjectionBuffer(contacts, 0);
        if (public_positions.empty()) sizeProjectionBuffer(positions, 0);
    }

    std::size_t capacityBytes() const
    {
        return messages.capacity() * sizeof(aprs::MessageView) + contacts.capacity() * sizeof(communication::ContactView) +
               positions.capacity() * sizeof(communication::PositionView);
    }
    radio_link::Error read(const aprs::IAprsReadModel& model, const aprs::runtime::IJournal& journal)
    {
        using radio_link::Error;
        aprs::PageResult c, p, actual;
        auto error = readProjectionContacts(model, contacts, c);
        if (error != Error::None) return error;
        error = model.stations({0, 0}, nullptr, 0, p);
        if (error != Error::None) return error;
        if (p.revision != c.revision) return Error::Busy;
        std::size_t message_count = 0, stored_contacts = 0;
        error = journal.sizes(message_count, stored_contacts);
        if (error != Error::None) return error;
        message_count = std::min(message_count, kProjectionRecords);
        const auto position_count = std::min<std::size_t>(p.total, kProjectionRecords);
        try
        {
            sizeProjectionBuffer(messages, message_count);
            sizeProjectionBuffer(positions, position_count);
        }
        catch (const std::bad_alloc&)
        {
            return Error::NoCapacity;
        }
        error = model.stations({0, static_cast<std::uint16_t>(position_count)}, positions.data(), positions.size(), actual);
        if (error != Error::None) return error;
        if (actual.revision != c.revision || actual.total != p.total || actual.written != position_count) return Error::Busy;
        std::size_t written = 0;
        error = journal.recent(messages.data(), messages.size(), written);
        if (error != Error::None) return error;
        if (written != message_count) return Error::Busy;
        revision = c.revision;
        return Error::None;
    }
};
static_assert(sizeof(ModelProjection) <= 128, "Projection metadata must not contain inline protocol records");
} // namespace platform::linux_runtime::detail
