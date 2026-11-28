#pragma once

#include <cstdint>

namespace chat
{
// Ephemeral, caller-owned metadata, valid only under the store's exclusive
// owner and its current recovered media epoch. No payload or recipient data.
struct PropagationCustodyAdmission
{
    uint64_t used_bytes = 0;
    uint64_t byte_limit = 0;
    uint32_t used_entries = 0;
    uint32_t entry_limit = 0;
    uint32_t payload_limit = 0;
    uint32_t present_mask = 0;
};
static_assert(sizeof(PropagationCustodyAdmission) <= 32, "PN admission is bounded metadata");
} // namespace chat
