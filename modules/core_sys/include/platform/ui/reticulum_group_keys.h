#pragma once

#include "platform/ui/settings_store.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace platform::ui::reticulum_group_keys
{
// Kept outside AppConfig: existing Linux snapshots contain its raw layout.
// Records belong only to RNS GROUP destinations, never Team/channel keys.
constexpr std::size_t kSlots = 4;
enum class Result : uint8_t
{
    Ok,
    Missing,
    Invalid,
    Unavailable,
    Full,
    WriteFailed,
};

inline void wipe(void* memory, std::size_t size)
{
    auto* bytes = static_cast<volatile uint8_t*>(memory);
    while (size--) *bytes++ = 0;
}

struct Secret
{
    uint8_t bytes[64]{};
    uint8_t size = 0;
    bool valid() const { return size == 32 || size == 64; }
    void clear()
    {
        wipe(bytes, sizeof(bytes));
        size = 0;
    }
    ~Secret() { clear(); }
};

inline bool validDestination(const uint8_t* destination)
{
    if (!destination) return false;
    uint8_t combined = 0;
    for (std::size_t index = 0; index < 16; ++index) combined |= destination[index];
    return combined != 0;
}

inline bool parseHex(const char* text, Secret& out)
{
    if (!text) return false;
    std::size_t length = 0;
    while (length <= 128 && text[length]) ++length;
    if (length != 64 && length != 128) return false;
    Secret parsed;
    parsed.size = static_cast<uint8_t>(length / 2);
    const auto nibble = [](char value) -> int
    {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'a' && value <= 'f') return value - 'a' + 10;
        if (value >= 'A' && value <= 'F') return value - 'A' + 10;
        return -1;
    };
    for (std::size_t index = 0; index < parsed.size; ++index)
    {
        const int high = nibble(text[index * 2]), low = nibble(text[index * 2 + 1]);
        if (high < 0 || low < 0) return false;
        parsed.bytes[index] = static_cast<uint8_t>((high << 4) | low);
    }
    out = parsed;
    return true;
}

namespace detail
{
constexpr const char* kNamespace = "rt_group";
constexpr const char* kJournalKey = "group_edit";
constexpr const char* kKeys[kSlots] = {"group_key0", "group_key1", "group_key2", "group_key3"};

inline bool journalIdle()
{
    uint8_t marker = 0;
    std::size_t size = 0;
    // Missing is the only idle state; an oversized, corrupt or unreadable
    // journal must not expose a key while its metadata owner is unresolved.
    return settings_store::read_blob_into(kNamespace, kJournalKey, &marker, 1, &size) ==
           settings_store::BlobReadResult::Missing;
}
struct Record
{
    std::array<uint8_t, 85> bytes{};
    std::size_t size = 0;
    ~Record() { wipe(bytes.data(), bytes.size()); }
};

inline Result readSlot(std::size_t slot, Record& record)
{
    using Read = settings_store::BlobReadResult;
    const auto result = settings_store::read_blob_into(kNamespace, kKeys[slot],
                                                       record.bytes.data(), record.bytes.size(), &record.size);
    if (result == Read::Missing) return Result::Missing;
    if (result == Read::Unavailable) return Result::Unavailable;
    if (result != Read::Ok || record.size < 21 ||
        std::memcmp(record.bytes.data(), "RGK1", 4) ||
        (record.bytes[4] != 32 && record.bytes[4] != 64) ||
        record.size != 21U + record.bytes[4] || !validDestination(record.bytes.data() + 5))
        return Result::Invalid;
    return Result::Ok;
}
inline Result loadStored(const uint8_t destination[16], Secret& out)
{
    out.clear();
    if (!validDestination(destination)) return Result::Invalid;
    Secret found;
    for (std::size_t slot = 0; slot < kSlots; ++slot)
    {
        detail::Record record;
        const auto result = detail::readSlot(slot, record);
        if (result == Result::Missing) continue;
        if (result != Result::Ok) return result;
        if (std::memcmp(record.bytes.data() + 5, destination, 16)) continue;
        if (found.valid()) return Result::Invalid; // Ambiguous/corrupt ownership.
        found.size = record.bytes[4];
        std::memcpy(found.bytes, record.bytes.data() + 21, found.size);
    }
    if (!found.valid()) return Result::Missing;
    out = found;
    return Result::Ok;
}
} // namespace detail

inline Result load(const uint8_t destination[16], Secret& out)
{
    out.clear();
    if (!detail::journalIdle()) return Result::Unavailable;
    return detail::loadStored(destination, out);
}

inline Result save(const uint8_t destination[16], const Secret& secret)
{
    if (!validDestination(destination) || !secret.valid()) return Result::Invalid;
    std::size_t selected = kSlots, empty = kSlots;
    for (std::size_t slot = 0; slot < kSlots; ++slot)
    {
        detail::Record record;
        const auto result = detail::readSlot(slot, record);
        if (result == Result::Missing)
        {
            if (empty == kSlots) empty = slot;
            continue;
        }
        if (result != Result::Ok) return result;
        if (!std::memcmp(record.bytes.data() + 5, destination, 16))
        {
            if (selected != kSlots) return Result::Invalid;
            selected = slot;
        }
    }
    if (selected == kSlots) selected = empty;
    if (selected == kSlots) return Result::Full;
    detail::Record record;
    std::memcpy(record.bytes.data(), "RGK1", 4);
    record.bytes[4] = secret.size;
    std::memcpy(record.bytes.data() + 5, destination, 16);
    std::memcpy(record.bytes.data() + 21, secret.bytes, secret.size);
    return settings_store::put_blob(detail::kNamespace, detail::kKeys[selected],
                                    record.bytes.data(), 21U + secret.size)
               ? Result::Ok
               : Result::WriteFailed;
}

inline Result erase(const uint8_t destination[16])
{
    if (!validDestination(destination)) return Result::Invalid;
    std::size_t selected = kSlots;
    for (std::size_t slot = 0; slot < kSlots; ++slot)
    {
        detail::Record record;
        const auto result = detail::readSlot(slot, record);
        if (result == Result::Missing) continue;
        if (result != Result::Ok) return result;
        if (!std::memcmp(record.bytes.data() + 5, destination, 16))
        {
            if (selected != kSlots) return Result::Invalid;
            selected = slot;
        }
    }
    if (selected == kSlots) return Result::Missing;
    return settings_store::put_blob(detail::kNamespace, detail::kKeys[selected], nullptr, 0)
               ? Result::Ok
               : Result::WriteFailed;
}
} // namespace platform::ui::reticulum_group_keys
