/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once

#include "platform/memory/psram_ptr.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace chat::lxmf::runtime
{
// Caller-owned accounting also covers old+new allocations during growth.
// Hooks can reserve the same session/global resource ledger before allocation.
struct ConsumerMemory
{
    using Allocate = void* (*)(size_t, void*);
    using Free = void (*)(void*, void*);
    using Reserve = bool (*)(size_t, void*);
    using Release = void (*)(size_t, void*);
    size_t limit = 0, used = 0, peak = 0;
    size_t metadata_limit = 64U * 1024U, metadata_used = 0, metadata_peak = 0;
    bool failed = false;
    Allocate allocate = nullptr;
    Free free = nullptr;
    Reserve reserve = nullptr;
    Release release = nullptr;
    Reserve reserve_metadata = nullptr;
    Release release_metadata = nullptr;
    void* context = nullptr;

    bool charge(size_t size)
    {
        if (used > limit || size > limit - used || (reserve && !reserve(size, context)))
        {
            failed = true;
            return false;
        }
        used += size;
        peak = std::max(peak, used);
        return true;
    }
    void uncharge(size_t size)
    {
        used -= size;
        if (release) release(size, context);
    }
    static bool chargeMetadata(size_t size, void* context)
    {
        auto& memory = *static_cast<ConsumerMemory*>(context);
        if (memory.metadata_used > memory.metadata_limit || size > memory.metadata_limit - memory.metadata_used ||
            (memory.reserve_metadata && !memory.reserve_metadata(size, memory.context)))
        {
            memory.failed = true;
            return false;
        }
        memory.metadata_used += size;
        memory.metadata_peak = std::max(memory.metadata_peak, memory.metadata_used);
        return true;
    }
    static void unchargeMetadata(size_t size, void* context)
    {
        auto& memory = *static_cast<ConsumerMemory*>(context);
        memory.metadata_used -= size;
        if (memory.release_metadata) memory.release_metadata(size, memory.context);
    }
    static void allocationFailed(void* context) { static_cast<ConsumerMemory*>(context)->failed = true; }
};

// Does not use std::vector or throwing allocation; failure preserves the old
// storage. Lifetime must be shorter than the caller's ConsumerMemory object.
class ConsumerBuffer
{
  public:
    explicit ConsumerBuffer(ConsumerMemory& memory) : memory_(memory) {}
    ConsumerBuffer(const ConsumerBuffer&) = delete;
    ConsumerBuffer& operator=(const ConsumerBuffer&) = delete;
    ~ConsumerBuffer() { reset(); }
    uint8_t* data() { return bytes_; }
    const uint8_t* data() const { return bytes_; }
    size_t size() const { return size_; }
    size_t capacity() const { return capacity_; }
    bool reserve(size_t count)
    {
        if (count <= capacity_) return true;
        if (!memory_.charge(count)) return false;
        auto* next = static_cast<uint8_t*>(memory_.allocate ? memory_.allocate(count, memory_.context)
                                                            : ::platform::memory::allocatePsram(count));
        if (!next)
        {
            memory_.failed = true;
            memory_.uncharge(count);
            return false;
        }
        if (size_) std::memcpy(next, bytes_, size_);
        release();
        bytes_ = next;
        capacity_ = count;
        return true;
    }
    bool resize(size_t count)
    {
        if (!reserve(count)) return false;
        size_ = count;
        return true;
    }
    bool append(const uint8_t* data, size_t size)
    {
        if ((!data && size) || size > memory_.limit || size_ > memory_.limit - size) return false;
        const size_t required = size_ + size;
        if (required > capacity_)
        {
            const size_t doubled = capacity_ <= memory_.limit / 2 ? capacity_ * 2 : memory_.limit;
            if (!reserve(std::max(required, doubled))) return false;
        }
        if (size) std::memcpy(bytes_ + size_, data, size);
        size_ = required;
        return true;
    }
    void clear() { size_ = 0; }
    void noteFailure() { memory_.failed = true; }
    void reset()
    {
        release();
        size_ = 0;
    }
    static bool appendCallback(const uint8_t* data, size_t size, void* context)
    {
        return context && static_cast<ConsumerBuffer*>(context)->append(data, size);
    }

  private:
    void release()
    {
        if (!bytes_) return;
        if (memory_.free) memory_.free(bytes_, memory_.context);
        else ::platform::memory::freePsram(bytes_);
        memory_.uncharge(capacity_);
        bytes_ = nullptr;
        capacity_ = 0;
    }
    ConsumerMemory& memory_;
    uint8_t* bytes_ = nullptr;
    size_t size_ = 0, capacity_ = 0;
};
} // namespace chat::lxmf::runtime
