#pragma once

#include <cstddef>
#include <cstdint>

namespace chat
{
struct PropagationCustodyKey
{
    uint8_t transient[32]{};
    uint8_t destination[16]{};
};

struct PropagationCustodyRecord
{
    PropagationCustodyKey key;
    // Hash of the exact retained bytes, independent of stamp/transient rules.
    uint8_t payload_hash[32]{};
    uint32_t payload_size = 0;
    uint32_t received_s = 0;
};

struct PropagationCustodyLimits
{
    static constexpr uint32_t kMaxEntries = 32;
    static constexpr uint32_t kMaxPayload = 65536U;
    uint32_t entries = 16;
    uint32_t payload_bytes = kMaxPayload;
    uint64_t total_bytes = 1024U * 1024U;
    bool valid() const
    {
        return entries && entries <= kMaxEntries && payload_bytes && payload_bytes <= kMaxPayload &&
               total_bytes && total_bytes <= uint64_t(entries) * payload_bytes;
    }
};

enum class PropagationCustodyResult : uint8_t
{
    Ok,
    Stored,
    Duplicate,
    NotFound,
    Full,
    Invalid,
    Unavailable,
    IoError,
    Corrupt,
    // A commit was attempted but its confirmation failed. Never acknowledge
    // custody or delete/compensate data. Recover and revalidate before retry.
    Indeterminate
};

// Serialized, exclusive owner. Payloads are borrowed only for the call; no
// vectors, protocol receipts, implicit expiry/eviction or radio work. The
// caller prepares storage paths and does not mutate the backend externally.
class IPropagationCustodyStore
{
  public:
    virtual ~IPropagationCustodyStore() = default;
    // Revalidate persisted data before use. Failure leaves the provider closed.
    virtual PropagationCustodyResult recover() = 0;
    // Stored/Duplicate are durable custody outcomes, never volatile acceptance.
    // An I/O error may be ambiguous; recover before retrying. It cannot authorize
    // a Stored/proof outcome. Previously committed records must not be evicted.
    virtual PropagationCustodyResult putCommitted(const PropagationCustodyRecord&, const uint8_t* payload) = 0;
    // Caller starts cursor=0. Cursor advances through bounded physical slots;
    // restart traversal after mutation. Only this recipient's records are shown.
    virtual PropagationCustodyResult list(const uint8_t destination[16], uint32_t& cursor,
                                          PropagationCustodyRecord* output, size_t capacity, size_t& count) = 0;
    // Caller-owned chunk output; metadata is returned even for a zero-size read.
    virtual PropagationCustodyResult read(const PropagationCustodyKey&, uint32_t offset,
                                          uint8_t* output, size_t capacity, size_t& count,
                                          PropagationCustodyRecord& record) = 0;
    // The upper layer MUST authenticate the recipient and its explicit haves
    // before calling. Merely serving, listing or putting a record never deletes.
    virtual PropagationCustodyResult eraseAuthorized(const PropagationCustodyKey&) = 0;
};
} // namespace chat
