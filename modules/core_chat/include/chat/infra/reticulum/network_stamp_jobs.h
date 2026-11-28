/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include "chat/infra/reticulum/network_stamps.h"
#include <array>
#include <cstring>
#include <limits>

namespace chat::reticulum
{
enum class NetworkStampJobKind : uint8_t
{
    Announce,
    PathRequest,
    LinkRequest
};
enum class NetworkStampJobState : uint8_t
{
    Invalid,
    Pending,
    Ready,
    Expired,
    Failed
};

struct NetworkStampJobHandle
{
    uint64_t generation = 0;
    uint8_t slot = 0xff;
};
struct NetworkStampJobBinding
{
    uint64_t identity_generation = 0;
    uint64_t owner_generation = 0;
    uint64_t policy_generation = 0;
    uint8_t owner[16]{};
};
struct NetworkStampJobResult
{
    NetworkStampJobKind kind = NetworkStampJobKind::Announce;
    uint8_t stamp[kNetworkDetachedStampSize]{};
    uint8_t encryption_public[32]{};
    uint8_t encryption_private[32]{};
    uint32_t value_fp = 0;
    uint32_t attempts = 0;
};

// Mesh-task owner only: no heap, background thread, retained pointer or expanded
// workblock. Adapters supply their checked RNG and X25519 key-pair generator.
// Terminal slots stay owned until release; a full queue refuses new work.
class NetworkStampJobs
{
  public:
    static constexpr size_t kCapacity = 4;
    static constexpr uint32_t kRequestTimeoutMs = 15000;
    using Random = bool (*)(void*, uint8_t*, size_t);
    using KeyPair = bool (*)(void*, uint8_t public_key[32], uint8_t private_key[32]);
    using MonotonicMs = uint32_t (*)(void*);
    struct PollResult
    {
        uint8_t detached_attempts = 0;
        uint8_t curve_attempts = 0;
    };

    NetworkStampJobs() = default;
    NetworkStampJobs(const NetworkStampJobs&) = delete;
    NetworkStampJobs& operator=(const NetworkStampJobs&) = delete;
    ~NetworkStampJobs() { clear(); }

    // Material lengths are exact protocol domains, including destination:
    // announce90, path32, LR48 (destination || signing public key).
    // A repeated exact request returns the same handle without restarting its
    // deadline or consuming another slot. Zero timeout is announce-only.
    NetworkStampJobHandle ensure(NetworkStampJobKind kind, const uint8_t* material, size_t size,
                                 uint16_t cost_fp, const NetworkStampJobBinding& binding,
                                 uint32_t now, uint32_t timeout_ms = kRequestTimeoutMs)
    {
        if (!material || !validSize(kind, size) || cost_fp > (kind == NetworkStampJobKind::LinkRequest ? kNetworkLinkMaximumCostFp : kNetworkStampMaximumCostFp) ||
            timeout_ms >= 0x80000000U || (!timeout_ms && kind != NetworkStampJobKind::Announce)) return {};
        for (size_t index = 0; index < slots_.size(); ++index)
        {
            auto& slot = slots_[index];
            if (slot.occupied && slot.kind == kind && slot.cost_fp == cost_fp && slot.material_size == size &&
                equalBinding(slot.binding, binding) && std::memcmp(slot.material.data(), material, size) == 0)
            {
                expire(slot, now);
                return {slot.generation, static_cast<uint8_t>(index)};
            }
        }
        for (size_t index = 0; index < slots_.size(); ++index)
        {
            auto& slot = slots_[index];
            if (slot.occupied || slot.generation == std::numeric_limits<uint64_t>::max()) continue;
            ++slot.generation;
            slot.occupied = true;
            slot.state = NetworkStampJobState::Pending;
            slot.kind = kind;
            slot.cost_fp = cost_fp;
            slot.binding = binding;
            slot.started = now;
            slot.timeout = timeout_ms;
            slot.material_size = static_cast<uint8_t>(size);
            std::memcpy(slot.material.data(), material, size);
            return {slot.generation, static_cast<uint8_t>(index)};
        }
        return {};
    }

    NetworkStampJobState state(NetworkStampJobHandle handle, uint32_t now)
    {
        auto* slot = find(handle);
        if (!slot) return NetworkStampJobState::Invalid;
        expire(*slot, now);
        return slot->state;
    }

    // The caller owns output storage; LR private keys never escape on Pending,
    // failure or expiry. Release after installing a ready result exactly once.
    bool copyReady(NetworkStampJobHandle handle, const NetworkStampJobBinding& binding,
                   uint32_t now, NetworkStampJobResult& output)
    {
        wipe(&output, sizeof(output));
        auto* slot = find(handle);
        if (!slot || !equalBinding(slot->binding, binding)) return false;
        expire(*slot, now);
        if (slot->state != NetworkStampJobState::Ready) return false;
        output.kind = slot->kind;
        output.value_fp = slot->value_fp;
        output.attempts = slot->attempts;
        if (slot->kind == NetworkStampJobKind::LinkRequest)
        {
            std::memcpy(output.encryption_public, slot->candidate.data(), 32);
            std::memcpy(output.encryption_private, slot->private_key.data(), 32);
        }
        else std::memcpy(output.stamp, slot->candidate.data(), kNetworkDetachedStampSize);
        return true;
    }

    bool release(NetworkStampJobHandle handle)
    {
        auto* slot = find(handle);
        if (!slot) return false;
        erase(*slot);
        return true;
    }

    void clear()
    {
        for (auto& slot : slots_) erase(slot);
    }

    // Round-robin fairness. Hard operation counts are per call; elapsed2ms is
    // checked BETWEEN calls into crypto and cannot bound one curve operation.
    // The caller's monotonic clock must share now's domain (uint32 wrap safe).
    PollResult poll(uint32_t now, Random random, KeyPair key_pair, void* crypto_user,
                    MonotonicMs clock = nullptr, void* clock_user = nullptr)
    {
        PollResult result;
        const uint32_t began = clock ? clock(clock_user) : now;
        for (auto& slot : slots_) expire(slot, now);
        for (size_t scan = 0; scan < kCapacity * 32U; ++scan)
        {
            const uint32_t current = clock ? clock(clock_user) : now;
            if (clock && uint32_t(current - began) >= 2U) break;
            auto& slot = slots_[cursor_];
            cursor_ = static_cast<uint8_t>((cursor_ + 1U) % kCapacity);
            expire(slot, current);
            if (!slot.occupied || slot.state != NetworkStampJobState::Pending) continue;
            const bool link = slot.kind == NetworkStampJobKind::LinkRequest;
            if (link ? result.curve_attempts >= 1 : result.detached_attempts >= 32) continue;
            if (link) ++result.curve_attempts;
            else ++result.detached_attempts;
            ++slot.attempts;
            const bool generated = link ? key_pair && key_pair(crypto_user, slot.candidate.data(), slot.private_key.data())
                                        : random && random(crypto_user, slot.candidate.data(), kNetworkDetachedStampSize);
            if (!generated || !fullHashJoined(slot.material.data(), slot.material_size,
                                              slot.candidate.data(), link ? 32 : kNetworkDetachedStampSize, slot.product.data()))
            {
                fail(slot, NetworkStampJobState::Failed);
                continue;
            }
            // A callback may cross the deadline; never publish that candidate.
            const uint32_t completed = clock ? clock(clock_user) : now;
            expire(slot, completed);
            if (slot.state != NetworkStampJobState::Pending) continue;
            if (networkStampHashMeetsCost(slot.product.data(), slot.cost_fp))
            {
                slot.value_fp = networkStampHashValueFp(slot.product.data());
                slot.state = NetworkStampJobState::Ready;
            }
            else wipe(slot.private_key.data(), slot.private_key.size());
            if (result.detached_attempts >= 32 && result.curve_attempts >= 1) break;
        }
        return result;
    }

    size_t occupied() const
    {
        size_t count = 0;
        for (const auto& slot : slots_) count += slot.occupied ? 1 : 0;
        return count;
    }

    bool timedPendingDeadline(uint32_t now, uint32_t& deadline) const
    {
        uint32_t remaining = kRequestTimeoutMs + 1;
        for (const auto& slot : slots_)
        {
            if (!slot.occupied || slot.state != NetworkStampJobState::Pending || !slot.timeout) continue;
            const uint32_t age = now - slot.started;
            if (age >= slot.timeout) continue;
            const uint32_t candidate = slot.timeout - age;
            if (candidate < remaining) remaining = candidate;
        }
        if (remaining > kRequestTimeoutMs) return false;
        deadline = now + remaining;
        return true;
    }

  private:
    struct Slot
    {
        uint64_t generation = 0;
        NetworkStampJobBinding binding{};
        std::array<uint8_t, kNetworkStampMaterialCapacity> material{};
        std::array<uint8_t, 32> candidate{}, private_key{}, product{};
        uint32_t started = 0, timeout = 0, attempts = 0, value_fp = 0;
        uint16_t cost_fp = 0;
        uint8_t material_size = 0;
        NetworkStampJobKind kind = NetworkStampJobKind::Announce;
        NetworkStampJobState state = NetworkStampJobState::Invalid;
        bool occupied = false;
    };
    std::array<Slot, kCapacity> slots_{};
    uint8_t cursor_ = 0;

    static void wipe(void* bytes, size_t size)
    {
        auto* target = static_cast<volatile uint8_t*>(bytes);
        while (size--) *target++ = 0;
    }
    static bool validSize(NetworkStampJobKind kind, size_t size)
    {
        switch (kind)
        {
        case NetworkStampJobKind::Announce:
            return size == 90;
        case NetworkStampJobKind::PathRequest:
            return size == 32;
        case NetworkStampJobKind::LinkRequest:
            return size == 48;
        }
        return false;
    }
    static bool equalBinding(const NetworkStampJobBinding& left, const NetworkStampJobBinding& right)
    {
        return left.identity_generation == right.identity_generation && left.owner_generation == right.owner_generation &&
               left.policy_generation == right.policy_generation &&
               std::memcmp(left.owner, right.owner, sizeof(left.owner)) == 0;
    }
    Slot* find(NetworkStampJobHandle handle)
    {
        if (handle.slot >= slots_.size() || !handle.generation) return nullptr;
        auto& slot = slots_[handle.slot];
        return slot.occupied && slot.generation == handle.generation ? &slot : nullptr;
    }
    static void fail(Slot& slot, NetworkStampJobState state)
    {
        slot.state = state;
        slot.value_fp = 0;
        wipe(slot.candidate.data(), slot.candidate.size());
        wipe(slot.private_key.data(), slot.private_key.size());
        wipe(slot.product.data(), slot.product.size());
    }
    static void expire(Slot& slot, uint32_t now)
    {
        if (slot.occupied && slot.timeout && (slot.state == NetworkStampJobState::Pending || slot.state == NetworkStampJobState::Ready) &&
            uint32_t(now - slot.started) >= slot.timeout) fail(slot, NetworkStampJobState::Expired);
    }
    static void erase(Slot& slot)
    {
        const auto generation = slot.generation;
        wipe(&slot, sizeof(slot));
        slot.generation = generation;
        slot.state = NetworkStampJobState::Invalid;
    }
};
static_assert(sizeof(NetworkStampJobs) <= 2048, "Network jobs must stay inside the aggregate8KiB budget");
} // namespace chat::reticulum
