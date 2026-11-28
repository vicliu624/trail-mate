#pragma once

#include "chat/domain/chat_types.h"
#include "platform/ui/reticulum_group_keys.h"

namespace platform::ui::reticulum_group_import
{
enum class Result : uint8_t
{
    Ready,
    WouldOrphan,
    StorageError,
};

// The caller holds the GROUP mutation lease. Linux supplies the transaction's
// borrowed read view; ESP supplies its serialized settings reader. A startup
// recovery destination is allowed only after the complete journal and its
// before/after metadata have been validated by GroupEditJournal.
template <typename Read>
Result check(const chat::ReticulumGroupDestinationConfig* groups, std::size_t count,
             Read read, const uint8_t* recovery_destination = nullptr)
{
    namespace keys = reticulum_group_keys;
    using Blob = settings_store::BlobReadResult;
    if (!groups || count != keys::kSlots) return Result::StorageError;
    uint8_t marker = 0;
    std::size_t marker_size = 0;
    // A recovery caller has just read/validated the complete journal under its
    // mutation lease. Do not reinterpret an undersized probe as valid storage.
    if (!recovery_destination &&
        read(keys::detail::kNamespace, keys::detail::kJournalKey,
             &marker, sizeof(marker), &marker_size) != Blob::Missing) return Result::StorageError;
    std::array<std::array<uint8_t, 16>, keys::kSlots> seen{};
    std::size_t seen_count = 0;
    bool orphan = false;
    for (std::size_t slot = 0; slot < keys::kSlots; ++slot)
    {
        keys::detail::Record record;
        const auto status = read(keys::detail::kNamespace, keys::detail::kKeys[slot],
                                 record.bytes.data(), record.bytes.size(), &record.size);
        if (status == Blob::Missing) continue;
        if (status != Blob::Ok || record.size < 21 ||
            std::memcmp(record.bytes.data(), "RGK1", 4) ||
            (record.bytes[4] != 32 && record.bytes[4] != 64) ||
            record.size != 21U + record.bytes[4] ||
            !keys::validDestination(record.bytes.data() + 5)) return Result::StorageError;
        const auto* destination = record.bytes.data() + 5;
        for (std::size_t index = 0; index < seen_count; ++index)
            if (!std::memcmp(seen[index].data(), destination, 16)) return Result::StorageError;
        std::memcpy(seen[seen_count++].data(), destination, 16);
        std::size_t owners = 0;
        for (std::size_t index = 0; index < count; ++index)
            if (chat::hasReticulumDestinationIdentity(groups[index].identity) &&
                !std::memcmp(groups[index].identity.destination_hash, destination, 16)) ++owners;
        if (owners > 1) return Result::StorageError;
        if (owners == 0 && (!recovery_destination ||
                            std::memcmp(destination, recovery_destination, 16))) orphan = true;
    }
    return orphan ? Result::WouldOrphan : Result::Ready;
}
} // namespace platform::ui::reticulum_group_import
