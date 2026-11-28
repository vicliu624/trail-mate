#include "platform/esp/common/storage/propagation_custody_file_store.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace platform::esp::storage
{
namespace
{
using Result = chat::PropagationCustodyResult;
using Record = chat::PropagationCustodyRecord;
using Key = chat::PropagationCustodyKey;
using Mode = RecordFileIo::Mode;
uint64_t get(const uint8_t* bytes, unsigned count)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i) value |= uint64_t(bytes[i]) << (i * 8);
    return value;
}
void put(uint8_t* bytes, uint64_t value, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) bytes[i] = uint8_t(value >> (i * 8));
}
uint32_t crc(const uint8_t* bytes, size_t count)
{
    uint32_t value = UINT32_MAX;
    while (count--)
    {
        value ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) value = (value >> 1) ^ (0xedb88320U & (0U - (value & 1)));
    }
    return ~value;
}
bool nonzero(const uint8_t* bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (bytes[i]) return true;
    return false;
}
bool same(const Key& lhs, const Key& rhs)
{
    return !std::memcmp(lhs.transient, rhs.transient, 32) && !std::memcmp(lhs.destination, rhs.destination, 16);
}
Result openError(RecordFileIo::OpenStatus status)
{
    return status == RecordFileIo::OpenStatus::Unavailable ? Result::Unavailable : Result::IoError;
}
} // namespace

uint64_t PropagationCustodyFileStore::bankOffset(uint32_t slot, uint8_t bank) const
{
    return 64 + (uint64_t(slot) * 2 + bank) * (128 + uint64_t(limits_.payload_bytes) + 16);
}
uint64_t PropagationCustodyFileStore::fileBytes() const { return bankOffset(limits_.entries, 0); }
Result PropagationCustodyFileStore::finish(RecordFileIo::Handle file, Result result)
{
    if (!io_.close(file)) result = result == Result::Stored || result == Result::Indeterminate ? Result::Indeterminate : Result::IoError;
    if (result == Result::IoError || result == Result::Corrupt || result == Result::Unavailable || result == Result::Indeterminate) ready_ = false;
    return result;
}
bool PropagationCustodyFileStore::digest(const uint8_t* bytes, size_t count, const uint8_t expected[32])
{
    const bool ok = hash_.start() && hash_.update(bytes, count) && hash_.finish(digest_) && !std::memcmp(digest_, expected, 32);
    hash_.reset();
    return ok;
}
bool PropagationCustodyFileStore::verify(RecordFileIo::Handle file, uint64_t offset, const Record& record)
{
    if (!io_.seek(file, offset) || !hash_.start()) return false;
    size_t remaining = record.payload_size;
    while (remaining)
    {
        const auto count = std::min(remaining, sizeof(scratch_));
        if (io_.read(file, scratch_, count) != count || !hash_.update(scratch_, count))
        {
            hash_.reset();
            return false;
        }
        remaining -= count;
    }
    const bool ok = hash_.finish(digest_) && !std::memcmp(digest_, record.payload_hash, 32);
    hash_.reset();
    return ok;
}
Result PropagationCustodyFileStore::initialize()
{
    auto opened = io_.open(staging_, Mode::CreateTemporary);
    if (!opened.handle) return openError(opened.status);
    std::memset(metadata_, 0, sizeof(metadata_));
    std::memcpy(metadata_, "PCS1", 4);
    put(metadata_ + 4, limits_.entries, 4);
    put(metadata_ + 8, limits_.payload_bytes, 4);
    put(metadata_ + 12, limits_.total_bytes, 8);
    put(metadata_ + 60, crc(metadata_, 60), 4);
    bool ok = io_.write(opened.handle, metadata_, 64) == 64;
    std::memset(scratch_, 0, sizeof(scratch_));
    uint64_t remaining = fileBytes() - 64;
    while (ok && remaining)
    {
        const auto count = size_t(std::min<uint64_t>(remaining, sizeof(scratch_)));
        ok = io_.write(opened.handle, scratch_, count) == count;
        remaining -= count;
    }
    ok = ok && io_.sync(opened.handle);
    const auto closed = finish(opened.handle, ok ? Result::Ok : Result::IoError);
    if (closed != Result::Ok) return closed;
    return io_.publish(staging_, path_) ? Result::Ok : Result::IoError;
}
Result PropagationCustodyFileStore::select(RecordFileIo::Handle file, uint32_t slot, Selected& selected, bool verify_payload)
{
    selected = {};
    for (uint8_t bank = 0; bank < 2; ++bank)
    {
        const auto offset = bankOffset(slot, bank);
        if (!io_.seek(file, offset + 128 + limits_.payload_bytes) || io_.read(file, footer_, sizeof(footer_)) != sizeof(footer_)) return Result::IoError;
        // A zero commit byte is an uncommitted bank. It is invalidated and
        // synced before any bank content is overwritten, then set last.
        if (footer_[0] == 0) continue;
        if (footer_[0] != 1 || std::memcmp(footer_ + 1, "CMT", 3)) return Result::Corrupt;
        if (!io_.seek(file, offset) || io_.read(file, metadata_, sizeof(metadata_)) != sizeof(metadata_)) return Result::IoError;
        if (std::memcmp(metadata_, "PNC1", 4) || (metadata_[4] != 1 && metadata_[4] != 2) ||
            get(metadata_ + 104, 4) != slot || get(metadata_ + 108, 4) != crc(metadata_, 108) ||
            get(footer_ + 12, 4) != get(metadata_ + 108, 4) || get(footer_ + 4, 8) != get(metadata_ + 8, 8)) return Result::Corrupt;
        const auto generation = get(metadata_ + 8, 8);
        if (!generation || (selected.generation && generation == selected.generation)) return Result::Corrupt;
        Record candidate;
        std::memcpy(candidate.key.transient, metadata_ + 16, 32);
        std::memcpy(candidate.key.destination, metadata_ + 48, 16);
        std::memcpy(candidate.payload_hash, metadata_ + 64, 32);
        candidate.payload_size = uint32_t(get(metadata_ + 96, 4));
        candidate.received_s = uint32_t(get(metadata_ + 100, 4));
        const bool active = metadata_[4] == 1;
        if (!nonzero(candidate.key.transient, 32) || !nonzero(candidate.key.destination, 16) ||
            (active ? (!candidate.payload_size || candidate.payload_size > limits_.payload_bytes) : candidate.payload_size != 0)) return Result::Corrupt;
        if (active && verify_payload && !verify(file, offset + 128, candidate)) return Result::Corrupt;
        if (generation > selected.generation) selected = {candidate, generation, bank, active};
    }
    return Result::Ok;
}
Result PropagationCustodyFileStore::recover()
{
    ready_ = false;
    used_bytes_ = used_entries_ = 0;
    if (!limits_.valid() || !path_ || !*path_ || !staging_ || !*staging_ || !std::strcmp(path_, staging_)) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Read);
    if (!opened.handle && opened.status == RecordFileIo::OpenStatus::Missing)
    {
        const auto initialized = initialize();
        if (initialized != Result::Ok) return initialized;
        opened = io_.open(path_, Mode::Update);
        if (opened.handle && !io_.sync(opened.handle)) return finish(opened.handle, Result::IoError);
    }
    if (!opened.handle) return openError(opened.status);
    uint64_t size = 0;
    if (!io_.size(opened.handle, size) || !io_.seek(opened.handle, 0) || io_.read(opened.handle, metadata_, 64) != 64) return finish(opened.handle, Result::IoError);
    if (size != fileBytes() || std::memcmp(metadata_, "PCS1", 4) || get(metadata_ + 60, 4) != crc(metadata_, 60) ||
        get(metadata_ + 4, 4) != limits_.entries || get(metadata_ + 8, 4) != limits_.payload_bytes || get(metadata_ + 12, 8) != limits_.total_bytes) return finish(opened.handle, Result::Corrupt);
    Selected selected;
    for (uint32_t slot = 0; slot < limits_.entries; ++slot)
    {
        auto result = select(opened.handle, slot, selected, true);
        if (result != Result::Ok) return finish(opened.handle, result);
        if (!selected.active) continue;
        used_bytes_ += selected.record.payload_size;
        ++used_entries_;
        // Reject duplicate logical keys rather than quietly serving one copy.
        Selected other;
        for (uint32_t previous = 0; previous < slot; ++previous)
        {
            result = select(opened.handle, previous, other, false);
            if (result != Result::Ok) return finish(opened.handle, result);
            if (other.active && same(selected.record.key, other.record.key)) return finish(opened.handle, Result::Corrupt);
        }
    }
    if (used_bytes_ > limits_.total_bytes) return finish(opened.handle, Result::Corrupt);
    auto result = finish(opened.handle, Result::Ok);
    if (result != Result::Ok) return result;
    // A previous final sync may have failed before or after the medium took
    // the commit byte. Readback alone can see an OS/driver cache. Re-establish
    // sync through a writable session-bound handle before calling any recovered
    // record durable (including a later Duplicate response).
    opened = io_.open(path_, Mode::Update);
    if (!opened.handle) return openError(opened.status);
    result = finish(opened.handle, io_.sync(opened.handle) ? Result::Ok : Result::IoError);
    ready_ = result == Result::Ok;
    return result;
}
Result PropagationCustodyFileStore::locate(RecordFileIo::Handle file, const Key& key, uint32_t& slot, Selected& selected)
{
    for (slot = 0; slot < limits_.entries; ++slot)
    {
        const auto result = select(file, slot, selected, false);
        if (result != Result::Ok) return result;
        if (selected.active && same(key, selected.record.key)) return Result::Ok;
    }
    return Result::NotFound;
}
Result PropagationCustodyFileStore::mutate(RecordFileIo::Handle file, uint32_t slot, const Selected& old,
                                           const Record& record, const uint8_t* payload, bool deleting)
{
    if (old.generation == std::numeric_limits<uint64_t>::max()) return Result::Full;
    const auto offset = bankOffset(slot, old.bank ^ 1);
    const auto commit = offset + 128 + limits_.payload_bytes;
    const uint8_t pending = 0;
    if (!io_.seek(file, commit) || io_.write(file, &pending, 1) != 1 || !io_.sync(file)) return Result::IoError;
    std::memset(metadata_, 0, sizeof(metadata_));
    std::memcpy(metadata_, "PNC1", 4);
    metadata_[4] = deleting ? 2 : 1;
    put(metadata_ + 8, old.generation + 1, 8);
    std::memcpy(metadata_ + 16, record.key.transient, 32);
    std::memcpy(metadata_ + 48, record.key.destination, 16);
    if (!deleting) std::memcpy(metadata_ + 64, record.payload_hash, 32);
    put(metadata_ + 96, deleting ? 0 : record.payload_size, 4);
    put(metadata_ + 100, record.received_s, 4);
    put(metadata_ + 104, slot, 4);
    put(metadata_ + 108, crc(metadata_, 108), 4);
    std::memset(footer_, 0, sizeof(footer_));
    std::memcpy(footer_ + 1, "CMT", 3);
    put(footer_ + 4, old.generation + 1, 8);
    put(footer_ + 12, get(metadata_ + 108, 4), 4);
    bool ok = io_.seek(file, offset) && io_.write(file, metadata_, sizeof(metadata_)) == sizeof(metadata_);
    size_t copied = 0;
    while (ok && !deleting && copied < record.payload_size)
    {
        const auto count = std::min<size_t>(sizeof(scratch_), record.payload_size - copied);
        ok = io_.write(file, payload + copied, count) == count;
        copied += count;
    }
    ok = ok && io_.seek(file, commit + 1) && io_.write(file, footer_ + 1, 15) == 15 && io_.sync(file);
    const uint8_t committed = 1;
    if (!ok) return Result::IoError;
    if (!io_.seek(file, commit)) return Result::IoError;
    if (io_.write(file, &committed, 1) != 1 || !io_.sync(file)) return Result::Indeterminate;
    Selected verified;
    const auto checked = select(file, slot, verified, true);
    if (checked != Result::Ok || verified.generation != old.generation + 1) return Result::Indeterminate;
    return Result::Stored;
}
Result PropagationCustodyFileStore::putCommitted(const Record& record, const uint8_t* payload)
{
    if (!ready_) return Result::Unavailable;
    if (!payload || !record.payload_size || record.payload_size > limits_.payload_bytes ||
        !nonzero(record.key.transient, 32) || !nonzero(record.key.destination, 16) ||
        !digest(payload, record.payload_size, record.payload_hash)) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Update);
    if (!opened.handle)
    {
        ready_ = false;
        return openError(opened.status);
    }
    uint32_t slot = 0;
    Selected selected;
    const auto found = locate(opened.handle, record.key, slot, selected);
    if (found == Result::Ok)
    {
        if (selected.record.payload_size != record.payload_size || std::memcmp(selected.record.payload_hash, record.payload_hash, 32)) return finish(opened.handle, Result::Invalid);
        if (!io_.seek(opened.handle, bankOffset(slot, selected.bank) + 128)) return finish(opened.handle, Result::IoError);
        size_t copied = 0;
        while (copied < record.payload_size)
        {
            const auto count = std::min<size_t>(sizeof(scratch_), record.payload_size - copied);
            if (io_.read(opened.handle, scratch_, count) != count) return finish(opened.handle, Result::IoError);
            if (std::memcmp(scratch_, payload + copied, count)) return finish(opened.handle, Result::Corrupt);
            copied += count;
        }
        return finish(opened.handle, Result::Duplicate);
    }
    if (found != Result::NotFound) return finish(opened.handle, found);
    if (used_entries_ == limits_.entries || record.payload_size > limits_.total_bytes - used_bytes_) return finish(opened.handle, Result::Full);
    for (slot = 0; slot < limits_.entries; ++slot)
    {
        const auto result = select(opened.handle, slot, selected, false);
        if (result != Result::Ok) return finish(opened.handle, result);
        if (!selected.active) break;
    }
    if (slot == limits_.entries) return finish(opened.handle, Result::Corrupt);
    const auto result = finish(opened.handle, mutate(opened.handle, slot, selected, record, payload, false));
    if (result == Result::Stored)
    {
        ++used_entries_;
        used_bytes_ += record.payload_size;
    }
    return result;
}
Result PropagationCustodyFileStore::admissionSnapshot(const uint8_t* ids, size_t count,
                                                      chat::PropagationCustodyAdmission& output)
{
    output = {};
    if (!ready_) return Result::Unavailable;
    if (count > chat::PropagationCustodyLimits::kMaxEntries || (count && !ids)) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Read);
    if (!opened.handle)
    {
        ready_ = false;
        return openError(opened.status);
    }
    uint32_t present = 0, entries = 0;
    uint64_t bytes = 0;
    Result result = Result::Ok;
    for (uint32_t slot = 0; slot < limits_.entries; ++slot)
    {
        Selected selected;
        result = select(opened.handle, slot, selected, false);
        if (result != Result::Ok) break;
        if (!selected.active) continue;
        ++entries;
        bytes += selected.record.payload_size;
        bool candidate = false;
        for (size_t i = 0; i < count; ++i)
            candidate = candidate || (!std::memcmp(ids + i * 32, selected.record.key.transient, 32) &&
                                      !std::memcmp(ids + i * 32, selected.record.payload_hash, 32));
        if (!candidate || selected.record.payload_size < 16) continue;
        // Presence can retire the sender's unhandled responsibility. Verify
        // the actual retained bytes again, not just a cached recovery result.
        if (!verify(opened.handle, bankOffset(slot, selected.bank) + 128, selected.record))
        {
            result = Result::Corrupt;
            break;
        }
        if (!io_.seek(opened.handle, bankOffset(slot, selected.bank) + 128) ||
            io_.read(opened.handle, scratch_, 16) != 16)
        {
            result = Result::IoError;
            break;
        }
        if (std::memcmp(scratch_, selected.record.key.destination, 16)) continue;
        for (size_t i = 0; i < count; ++i)
            if (!std::memcmp(ids + i * 32, selected.record.key.transient, 32) &&
                !std::memcmp(ids + i * 32, selected.record.payload_hash, 32)) present |= uint32_t(1) << i;
    }
    if (result == Result::Ok && (entries != used_entries_ || bytes != used_bytes_)) result = Result::Corrupt;
    result = finish(opened.handle, result);
    if (result != Result::Ok) return result;
    output = {bytes, limits_.total_bytes, entries, limits_.entries, limits_.payload_bytes, present};
    return Result::Ok;
}
Result PropagationCustodyFileStore::list(const uint8_t destination[16], uint32_t& cursor, Record* output, size_t capacity, size_t& count)
{
    count = 0;
    if (!ready_) return Result::Unavailable;
    if (!destination || !nonzero(destination, 16) || !output || !capacity || cursor > limits_.entries) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Read);
    if (!opened.handle)
    {
        ready_ = false;
        return openError(opened.status);
    }
    auto next = cursor;
    Selected selected;
    while (next < limits_.entries && count < capacity)
    {
        const auto result = select(opened.handle, next++, selected, false);
        if (result != Result::Ok)
        {
            count = 0;
            return finish(opened.handle, result);
        }
        if (selected.active && !std::memcmp(selected.record.key.destination, destination, 16)) output[count++] = selected.record;
    }
    const auto result = finish(opened.handle, Result::Ok);
    if (result == Result::Ok) cursor = next;
    else count = 0;
    return result;
}
Result PropagationCustodyFileStore::read(const Key& key, uint32_t offset, uint8_t* output, size_t capacity, size_t& count, Record& record)
{
    count = 0;
    record = {};
    if (!ready_) return Result::Unavailable;
    if ((!output && capacity) || !nonzero(key.transient, 32) || !nonzero(key.destination, 16)) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Read);
    if (!opened.handle)
    {
        ready_ = false;
        return openError(opened.status);
    }
    uint32_t slot = 0;
    Selected selected;
    auto result = locate(opened.handle, key, slot, selected);
    if (result == Result::Ok && offset > selected.record.payload_size) result = Result::Invalid;
    if (result == Result::Ok && !verify(opened.handle, bankOffset(slot, selected.bank) + 128, selected.record)) result = Result::Corrupt;
    size_t copied = 0;
    if (result == Result::Ok)
    {
        copied = std::min<size_t>(capacity, selected.record.payload_size - offset);
        if (!io_.seek(opened.handle, bankOffset(slot, selected.bank) + 128 + offset) || (copied && io_.read(opened.handle, output, copied) != copied)) result = Result::IoError;
    }
    result = finish(opened.handle, result);
    if (result == Result::Ok)
    {
        count = copied;
        record = selected.record;
    }
    return result;
}
Result PropagationCustodyFileStore::eraseAuthorized(const Key& key)
{
    if (!ready_) return Result::Unavailable;
    if (!nonzero(key.transient, 32) || !nonzero(key.destination, 16)) return Result::Invalid;
    auto opened = io_.open(path_, Mode::Update);
    if (!opened.handle)
    {
        ready_ = false;
        return openError(opened.status);
    }
    uint32_t slot = 0;
    Selected selected;
    auto result = locate(opened.handle, key, slot, selected);
    const auto removed = selected.record.payload_size;
    if (result == Result::Ok) result = mutate(opened.handle, slot, selected, selected.record, nullptr, true);
    result = finish(opened.handle, result);
    if (result == Result::Stored)
    {
        --used_entries_;
        used_bytes_ -= removed;
        return Result::Ok;
    }
    return result;
}
} // namespace platform::esp::storage
