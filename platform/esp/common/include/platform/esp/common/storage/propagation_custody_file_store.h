#pragma once

#include "chat/ports/i_propagation_custody_store.h"
#include "chat/ports/propagation_custody_admission.h"
#include "platform/esp/common/storage/record_file_io.h"
#include "platform/esp/common/storage/track_snapshot_file_storage.h"

namespace platform::esp::storage
{
// ESP SD composition supplies SdRecordFileIo (bound to its validated session)
// or SdBorrowedRecordFileIo, plus a caller-owned SnapshotStreamSha256. No mount,
// internal-flash fallback, retained file handle or payload allocation is used.
class PropagationCustodyFileStore final : public chat::IPropagationCustodyStore
{
  public:
    PropagationCustodyFileStore(const char* path, const char* staging, RecordFileIo& io,
                                SnapshotStreamHash& hash, chat::PropagationCustodyLimits limits)
        : path_(path), staging_(staging), io_(io), hash_(hash), limits_(limits) {}
    chat::PropagationCustodyResult recover() override;
    chat::PropagationCustodyResult putCommitted(const chat::PropagationCustodyRecord&, const uint8_t*) override;
    chat::PropagationCustodyResult list(const uint8_t destination[16], uint32_t& cursor,
                                        chat::PropagationCustodyRecord*, size_t capacity, size_t& count) override;
    chat::PropagationCustodyResult read(const chat::PropagationCustodyKey&, uint32_t offset,
                                        uint8_t*, size_t capacity, size_t& count, chat::PropagationCustodyRecord&) override;
    chat::PropagationCustodyResult eraseAuthorized(const chat::PropagationCustodyKey&) override;
    // Full 32-byte IDs are contiguous, count <= 32. Presence is specific to
    // canonical PN identities: transient == exact payload hash, and the
    // retained destination prefix matches its record key. This adds no such
    // assumption to the general custody port. Failure clears every output.
    chat::PropagationCustodyResult admissionSnapshot(const uint8_t* ids, size_t count,
                                                     chat::PropagationCustodyAdmission&);
    // Actual reserved file bytes, distinct from the logical retained-byte quota.
    // Initialization writes this bounded reservation once in 256-byte slices.
    uint64_t reservedFileBytes() const { return fileBytes(); }

  private:
    struct Selected
    {
        chat::PropagationCustodyRecord record;
        uint64_t generation = 0;
        uint8_t bank = 1;
        bool active = false;
    };
    uint64_t bankOffset(uint32_t slot, uint8_t bank) const;
    uint64_t fileBytes() const;
    chat::PropagationCustodyResult initialize();
    chat::PropagationCustodyResult select(RecordFileIo::Handle, uint32_t slot, Selected&, bool verify_payload);
    chat::PropagationCustodyResult locate(RecordFileIo::Handle, const chat::PropagationCustodyKey&, uint32_t& slot, Selected&);
    chat::PropagationCustodyResult mutate(RecordFileIo::Handle, uint32_t slot, const Selected&,
                                          const chat::PropagationCustodyRecord&, const uint8_t*, bool deleting);
    chat::PropagationCustodyResult finish(RecordFileIo::Handle, chat::PropagationCustodyResult);
    bool verify(RecordFileIo::Handle, uint64_t offset, const chat::PropagationCustodyRecord&);
    bool digest(const uint8_t*, size_t, const uint8_t expected[32]);
    const char* path_;
    const char* staging_;
    RecordFileIo& io_;
    SnapshotStreamHash& hash_;
    chat::PropagationCustodyLimits limits_;
    uint64_t used_bytes_ = 0;
    uint32_t used_entries_ = 0;
    bool ready_ = false;
    // Protocol/file buffers belong to the provider, never an ESP task stack.
    uint8_t metadata_[128]{}, footer_[16]{}, scratch_[256]{}, digest_[32]{};
};
static_assert(sizeof(PropagationCustodyFileStore) <= 576, "Custody store must not retain payloads or a RAM index");
} // namespace platform::esp::storage
