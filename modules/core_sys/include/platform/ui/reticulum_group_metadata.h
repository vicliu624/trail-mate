#pragma once

#include "chat/domain/reticulum_group_name.h"
#include "platform/ui/settings_store.h"

#include <array>
#include <cstring>
#include <memory>
#include <new>

namespace platform::ui::reticulum_group_metadata
{
// A bounded fallback projection, not a replacement for the authoritative SD
// TMS document. Secrets remain in their separate full-destination key records.
inline constexpr const char* kNamespace = "rt_group";
inline constexpr const char* kKey = "group_meta";
using Group = chat::ReticulumGroupDestinationConfig;
using Read = settings_store::BlobReadResult;

namespace detail
{
struct Snapshot
{
    static constexpr std::size_t kSlots = chat::kReticulumGroupDestinationMaxCount;
    static constexpr std::size_t kRecord = 50;
    static constexpr std::size_t kSize = 8 + kSlots * kRecord + 4;
    static_assert(chat::kReticulumGroupNameMaxLen == 32, "Fixed metadata wire format");
    std::array<uint8_t, kSize> bytes{};

    uint32_t checksum() const
    {
        uint32_t crc = 0xffffffffU;
        for (std::size_t at = 0; at < kSize - 4; ++at)
        {
            crc ^= bytes[at];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
        }
        return ~crc;
    }

    bool encode(const Group* groups)
    {
        bytes.fill(0);
        std::memcpy(bytes.data(), "RGM1", 4);
        bytes[4] = kSlots;
        for (std::size_t slot = 0; slot < kSlots; ++slot)
        {
            const auto& group = groups[slot];
            if (!chat::hasReticulumDestinationIdentity(group.identity))
            {
                if (group.enabled) return false;
                continue;
            }
            if (!chat::validReticulumGroupName(group.name)) return false;
            uint8_t destination = 0;
            for (uint8_t byte : group.identity.destination_hash) destination |= byte;
            if (!destination) return false;
            for (std::size_t earlier = 0; earlier < slot; ++earlier)
                if (chat::hasReticulumDestinationIdentity(groups[earlier].identity) &&
                    !std::memcmp(groups[earlier].identity.destination_hash,
                                 group.identity.destination_hash, 16)) return false;
            const std::size_t at = 8 + slot * kRecord;
            bytes[at] = group.enabled ? 1 : 0;
            std::memcpy(bytes.data() + at + 2, group.identity.destination_hash, 16);
            std::memcpy(bytes.data() + at + 18, group.name, std::strlen(group.name));
        }
        const uint32_t crc = checksum();
        for (unsigned index = 0; index < 4; ++index)
            bytes[kSize - 4 + index] = uint8_t(crc >> (index * 8));
        return true;
    }

    Read read()
    {
        std::size_t length = 0;
        const Read result = settings_store::read_blob_into(
            kNamespace, kKey, bytes.data(), bytes.size(), &length);
        if (result != Read::Ok) return result;
        if (length != kSize || std::memcmp(bytes.data(), "RGM1", 4) ||
            bytes[4] != kSlots || bytes[5] || bytes[6] || bytes[7]) return Read::Invalid;
        const uint32_t crc = checksum();
        for (unsigned index = 0; index < 4; ++index)
            if (bytes[kSize - 4 + index] != uint8_t(crc >> (index * 8))) return Read::Invalid;
        for (std::size_t slot = 0; slot < kSlots; ++slot)
        {
            const std::size_t at = 8 + slot * kRecord;
            if (bytes[at] > 1 || bytes[at + 1]) return Read::Invalid;
            const auto* name = reinterpret_cast<const char*>(bytes.data() + at + 18);
            if (!std::memchr(name, 0, 32)) return Read::Invalid;
            uint8_t destination = 0;
            for (std::size_t index = 0; index < 16; ++index) destination |= bytes[at + 2 + index];
            if (!destination)
            {
                for (std::size_t index = 0; index < kRecord; ++index)
                    if (bytes[at + index]) return Read::Invalid;
            }
            else
            {
                if (!chat::validReticulumGroupName(name)) return Read::Invalid;
                for (std::size_t earlier = 0; earlier < slot; ++earlier)
                    if (!std::memcmp(bytes.data() + 8 + earlier * kRecord + 2,
                                     bytes.data() + at + 2, 16)) return Read::Invalid;
            }
        }
        return Read::Ok;
    }
};
} // namespace detail

inline bool save(const Group* groups)
{
    std::unique_ptr<detail::Snapshot> snapshot(new (std::nothrow) detail::Snapshot);
    return snapshot && snapshot->encode(groups) &&
           settings_store::put_blob(kNamespace, kKey, snapshot->bytes.data(), snapshot->bytes.size());
}

inline Read load(Group* groups)
{
    std::unique_ptr<detail::Snapshot> snapshot(new (std::nothrow) detail::Snapshot);
    if (!snapshot) return Read::Unavailable;
    const Read result = snapshot->read();
    if (result != Read::Ok && result != Read::Missing) return result;
    for (std::size_t slot = 0; slot < detail::Snapshot::kSlots; ++slot)
    {
        groups[slot] = {};
        if (result == Read::Missing) continue; // Never infer metadata from unknown old keys.
        const std::size_t at = 8 + slot * detail::Snapshot::kRecord;
        uint8_t destination = 0;
        for (std::size_t index = 0; index < 16; ++index) destination |= snapshot->bytes[at + 2 + index];
        if (!destination) continue;
        groups[slot].enabled = snapshot->bytes[at] != 0;
        groups[slot].identity = chat::makeReticulumDestinationIdentity(snapshot->bytes.data() + at + 2);
        std::memcpy(groups[slot].name, snapshot->bytes.data() + at + 18, 32);
    }
    return result;
}

inline bool matches(const Group* groups)
{
    std::unique_ptr<detail::Snapshot> expected(new (std::nothrow) detail::Snapshot);
    std::unique_ptr<detail::Snapshot> stored(new (std::nothrow) detail::Snapshot);
    return expected && stored && expected->encode(groups) && stored->read() == Read::Ok &&
           expected->bytes == stored->bytes;
}
} // namespace platform::ui::reticulum_group_metadata
