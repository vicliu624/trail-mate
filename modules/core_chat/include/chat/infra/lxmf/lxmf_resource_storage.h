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

#include "chat/infra/lxmf/lxmf_memory.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <new>

namespace chat::lxmf::runtime
{
// Receive storage must report allocation failure even in builds without exceptions.
// Existing RuntimeByteBuffer and PsramAllocator retain their public semantics.
template <typename T>
class ResourceStorage
{
  public:
    ResourceStorage() = default;
    ResourceStorage(const ResourceStorage&) = delete;
    ResourceStorage& operator=(const ResourceStorage&) = delete;
    ResourceStorage(ResourceStorage&& other) noexcept { swap(other); }
    ResourceStorage& operator=(ResourceStorage&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            swap(other);
        }
        return *this;
    }
    ~ResourceStorage() { reset(); }
    T* data() { return data_; }
    const T* data() const { return data_; }
    T* begin() { return data_; }
    const T* begin() const { return data_; }
    T* end() { return size_ ? data_ + size_ : data_; }
    const T* end() const { return size_ ? data_ + size_ : data_; }
    std::size_t size() const { return size_; }
    std::size_t capacity() const { return capacity_; }
    bool empty() const { return size_ == 0; }
    T& operator[](std::size_t i) { return data_[i]; }
    const T& operator[](std::size_t i) const { return data_[i]; }
    T& front() { return data_[0]; }
    const T& front() const { return data_[0]; }
    T& back() { return data_[size_ - 1]; }
    const T& back() const { return data_[size_ - 1]; }
    bool reserve(std::size_t count)
    {
        if (count <= capacity_) return true;
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) return false;
#if defined(ESP_PLATFORM)
        auto* next = static_cast<T*>(heap_caps_malloc(count * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
        auto* next = static_cast<T*>(std::malloc(count * sizeof(T)));
#endif
        if (!next) return false;
        for (std::size_t i = 0; i < size_; ++i) new (next + i) T(std::move(data_[i]));
        for (std::size_t i = 0; i < size_; ++i) data_[i].~T();
        release(data_);
        data_ = next;
        capacity_ = count;
        return true;
    }
    bool resize(std::size_t count)
    {
        if (!count)
        {
            reset();
            return true;
        }
        if (!reserve(count)) return false;
        while (size_ > count) data_[--size_].~T();
        while (size_ < count)
        {
            new (data_ + size_) T{};
            ++size_;
        }
        return true;
    }
    template <typename It>
    bool assign(It first, It last)
    {
        const std::size_t count = first == last ? 0 : static_cast<std::size_t>(last - first);
        if (!resize(count)) return false;
        if (!count) return true;
        std::copy(first, last, begin());
        return true;
    }
    bool assign(std::size_t count, const T& value)
    {
        if (!resize(count)) return false;
        std::fill(begin(), end(), value);
        return true;
    }
    bool push_back(T&& value)
    {
        if (!reserve(size_ + 1)) return false;
        new (data_ + size_) T(std::move(value));
        ++size_;
        return true;
    }
    bool push_back(const T& value)
    {
        if (!reserve(size_ + 1)) return false;
        new (data_ + size_) T(value);
        ++size_;
        return true;
    }
    bool emplace_back() { return resize(size_ + 1); }
    void pop_back()
    {
        if (size_) data_[--size_].~T();
    }
    T* erase(T* first, T* last)
    {
        if (first == last) return first;
        const auto offset = static_cast<std::size_t>(first - begin());
        const auto count = static_cast<std::size_t>(last - first);
        std::move(last, end(), first);
        resize(size_ - count);
        return data_ ? data_ + offset : nullptr;
    }
    T* erase(T* item) { return erase(item, item + 1); }
    template <typename It>
    bool insert(T* position, It first, It last)
    {
        // Resource byte/hash streams append only. No general vector emulation.
        if (position != end()) return false;
        const auto count = first == last ? 0 : static_cast<std::size_t>(last - first);
        if (!count) return true;
        const auto old_size = size_;
        if (count > std::numeric_limits<std::size_t>::max() - size_ || !resize(size_ + count)) return false;
        std::copy(first, last, data_ + old_size);
        return true;
    }
    void clear() { reset(); }
    void swap(ResourceStorage& other) noexcept
    {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
        std::swap(capacity_, other.capacity_);
    }

  private:
    static void release(T* pointer)
    {
        if (!pointer) return;
#if defined(ESP_PLATFORM)
        heap_caps_free(pointer);
#else
        std::free(pointer);
#endif
    }
    void reset()
    {
        while (size_) data_[--size_].~T();
        release(data_);
        data_ = nullptr;
        capacity_ = 0;
    }
    T* data_ = nullptr;
    std::size_t size_ = 0, capacity_ = 0;
};

// ESP's existing propagation admission advertises 64 KiB. This is also the
// device limit for decoded Nomad pages; larger pages and all split resources
// are unsupported. Linux keeps its separate shared resource limits.
constexpr uint32_t kEspResourceDataLimit = 64U * 1024U;
constexpr uint32_t kEspResourceWireLimit = kEspResourceDataLimit + 96U;
constexpr uint32_t kEspResourcePartLimit = 160;
// bzip2 small-memory decoding of a level-9 block needs 2.25 MB plus state.
constexpr std::size_t kEspResourceBzipWorkspace = 2500U * 1024U;
constexpr std::size_t kEspResourceGlobalBytes = 3U * 1024U * 1024U;
constexpr std::size_t kEspResourceSessionBytes = 3U * 1024U * 1024U;
constexpr std::size_t kEspResourceGlobalMetadata = 32U * 1024U;
constexpr std::size_t kEspResourceSessionMetadata = 16U * 1024U;

// Serialized by the adapter runtime, like LinkManager. Fixed slots avoid an
// allocating accounting map. Link IDs survive session-vector relocation.
class ResourceAdmissionLease
{
    struct Slot
    {
        uint8_t link[16];
        std::size_t bytes, metadata;
        std::size_t consumer_bytes, consumer_metadata, consumer_users;
        uint64_t generation;
    };
    inline static Slot slots_[4] = {};
    inline static uint64_t next_generation_ = 0;
    static bool occupied(const Slot& slot) { return slot.bytes || slot.consumer_users; }
    static uint64_t nextGeneration()
    {
        if (!++next_generation_) ++next_generation_;
        return next_generation_;
    }

  public:
    static constexpr std::size_t kConsumerLinkMetadata = 64U * 1024U;
    static constexpr std::size_t kConsumerGlobalMetadata = 128U * 1024U;
    // Temporary consumer scratch shares the receive owner's slot. Each token
    // owns only its deltas; an old destructor cannot restore over a new owner.
    class ConsumerExtra
    {
      public:
        ConsumerExtra() = default;
        ConsumerExtra(const ConsumerExtra&) = delete;
        ConsumerExtra& operator=(const ConsumerExtra&) = delete;
        ~ConsumerExtra() { release(); }
        bool active() const { return valid(); }
        bool acquireOwner(const ResourceAdmissionLease& owner)
        {
            if (slot_ >= 0 || owner.slot_ < 0 || !slots_[owner.slot_].bytes) return false;
            slot_ = owner.slot_;
            generation_ = slots_[slot_].generation;
            ++slots_[slot_].consumer_users;
            return true;
        }
        bool acquire(const uint8_t link[16])
        {
            if (slot_ >= 0 || !link) return false;
            int selected = -1, available = -1;
            for (int index = 0; index < 4; ++index)
            {
                const auto& slot = slots_[index];
                if (!occupied(slot)) available = index;
                else if (!std::memcmp(slot.link, link, 16)) selected = index;
            }
            if (selected < 0)
            {
                if (available < 0) return false;
                selected = available;
                slots_[selected] = {};
                std::memcpy(slots_[selected].link, link, 16);
                slots_[selected].generation = nextGeneration();
            }
            slot_ = selected;
            generation_ = slots_[selected].generation;
            ++slots_[selected].consumer_users;
            return true;
        }
        bool tryReserveExtra(std::size_t bytes, std::size_t metadata)
        {
            if (!valid()) return false;
            std::size_t total = 0, local = 0, global_meta = 0, local_meta = 0;
            for (const auto& slot : slots_)
            {
                const auto pressure = slot.bytes + slot.consumer_bytes + slot.consumer_metadata;
                total += pressure;
                global_meta += slot.consumer_metadata;
                if (!std::memcmp(slot.link, slots_[slot_].link, 16))
                {
                    local += pressure;
                    local_meta += slot.consumer_metadata;
                }
            }
            if (total > kEspResourceGlobalBytes || local > kEspResourceSessionBytes ||
                bytes > kEspResourceGlobalBytes - total || metadata > kEspResourceGlobalBytes - total - bytes ||
                bytes > kEspResourceSessionBytes - local || metadata > kEspResourceSessionBytes - local - bytes ||
                global_meta > kConsumerGlobalMetadata || metadata > kConsumerGlobalMetadata - global_meta ||
                local_meta > kConsumerLinkMetadata || metadata > kConsumerLinkMetadata - local_meta) return false;
            slots_[slot_].consumer_bytes += bytes;
            slots_[slot_].consumer_metadata += metadata;
            bytes_ += bytes;
            metadata_ += metadata;
            return true;
        }
        void releaseExtra(std::size_t bytes, std::size_t metadata)
        {
            if (!valid() || bytes > bytes_ || metadata > metadata_) return;
            slots_[slot_].consumer_bytes -= bytes;
            slots_[slot_].consumer_metadata -= metadata;
            bytes_ -= bytes;
            metadata_ -= metadata;
        }
        void release()
        {
            if (valid())
            {
                releaseExtra(bytes_, metadata_);
                auto& slot = slots_[slot_];
                --slot.consumer_users;
                if (!occupied(slot)) slot = {};
            }
            slot_ = -1;
            bytes_ = metadata_ = 0;
        }
        static bool reserveBytes(std::size_t size, void* context)
        {
            return static_cast<ConsumerExtra*>(context)->tryReserveExtra(size, 0);
        }
        static void releaseBytes(std::size_t size, void* context)
        {
            static_cast<ConsumerExtra*>(context)->releaseExtra(size, 0);
        }
        static bool reserveMetadata(std::size_t size, void* context)
        {
            return static_cast<ConsumerExtra*>(context)->tryReserveExtra(0, size);
        }
        static void releaseMetadata(std::size_t size, void* context)
        {
            static_cast<ConsumerExtra*>(context)->releaseExtra(0, size);
        }

      private:
        bool valid() const { return slot_ >= 0 && slots_[slot_].generation == generation_; }
        int slot_ = -1;
        uint64_t generation_ = 0;
        std::size_t bytes_ = 0, metadata_ = 0;
    };
    ResourceAdmissionLease() = default;
    ResourceAdmissionLease(const ResourceAdmissionLease&) = delete;
    ResourceAdmissionLease& operator=(const ResourceAdmissionLease&) = delete;
    ResourceAdmissionLease(ResourceAdmissionLease&& other) noexcept { std::swap(slot_, other.slot_); }
    ResourceAdmissionLease& operator=(ResourceAdmissionLease&& other) noexcept
    {
        if (this != &other)
        {
            release();
            std::swap(slot_, other.slot_);
        }
        return *this;
    }
    ~ResourceAdmissionLease() { release(); }
    bool acquire(const uint8_t link[16], std::size_t bytes, std::size_t metadata)
    {
        if (slot_ >= 0 || !link || !bytes) return false;
        std::size_t total = 0, meta = 0, local = 0, local_meta = 0, count = 0;
        int free_slot = -1;
        for (int i = 0; i < 4; ++i)
        {
            const auto& slot = slots_[i];
            total += slot.bytes + slot.consumer_bytes + slot.consumer_metadata;
            meta += slot.metadata;
            if (!occupied(slot))
            {
                free_slot = i;
                continue;
            }
            if (std::memcmp(link, slot.link, 16) == 0)
            {
                local += slot.bytes + slot.consumer_bytes + slot.consumer_metadata;
                local_meta += slot.metadata;
                if (slot.bytes) ++count;
            }
        }
        if (free_slot < 0 || count >= 2 || bytes > kEspResourceGlobalBytes - total ||
            bytes > kEspResourceSessionBytes - local || metadata > kEspResourceGlobalMetadata - meta ||
            metadata > kEspResourceSessionMetadata - local_meta) return false;
        slot_ = free_slot;
        std::memcpy(slots_[slot_].link, link, 16);
        slots_[slot_].bytes = bytes;
        slots_[slot_].metadata = metadata;
        slots_[slot_].generation = nextGeneration();
        return true;
    }
    void release()
    {
        if (slot_ >= 0)
        {
            auto& slot = slots_[slot_];
            slot.bytes = slot.metadata = 0;
            if (!occupied(slot)) slot = {};
            slot_ = -1;
        }
    }
    bool active() const { return slot_ >= 0; }
    bool matchesLink(const uint8_t link[16]) const
    {
        return link && slot_ >= 0 && std::memcmp(slots_[slot_].link, link, 16) == 0;
    }
    static std::size_t reservedBytes()
    {
        std::size_t bytes = 0;
        for (const auto& slot : slots_) bytes += slot.bytes + slot.consumer_bytes + slot.consumer_metadata;
        return bytes;
    }

  private:
    int slot_ = -1;
};

#if defined(ESP_PLATFORM)
template <typename T>
using ResourceTransferStorage = ResourceStorage<T>;
#else
template <typename T>
using ResourceTransferStorage = std::vector<T, PsramAllocator<T>>;
#endif
} // namespace chat::lxmf::runtime
