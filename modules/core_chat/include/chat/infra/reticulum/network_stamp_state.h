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

namespace chat::reticulum
{
enum class NetworkPathAdmission : uint8_t
{
    Accepted,
    Duplicate,
    Full,
    Invalid
};
enum class NetworkCostObservation : uint8_t
{
    Stored,
    Duplicate,
    Ignored
};
struct NetworkDestinationCost
{
    uint16_t link_request_cost_fp = 0;
    uint32_t announce_stamp_value_fp = 0;
};

// Single mesh-task owner. This bounded cache supplements the existing accepted
// path/identity state; it cannot decide whether an announce route is fresh.
// Local capacity/expiry are explicit ESP policy, not upstream's16000-tag sets.
class NetworkStampState
{
  public:
    static constexpr size_t kPathCapacity = 32;
    static constexpr size_t kCostCapacity = 16;
    static constexpr uint32_t kPathTtlMs = 60000;
    static constexpr uint32_t kCostTtlMs = 600000;

    // Read-only probe for deferred egress. A Pending stamp/clock must not burn
    // a replay slot. The serialized owner commits with admitPath only after
    // its actual response attempt; no other request may interleave that pair.
    NetworkPathAdmission probePath(const NetworkPathRequestView& request, uint32_t now) const
    {
        if (!request.destination || !request.tag) return NetworkPathAdmission::Invalid;
        bool available = false;
        for (const auto& entry : paths_)
        {
            if (!entry.active || uint32_t(now - entry.accepted) >= kPathTtlMs)
            {
                available = true;
                continue;
            }
            if (!std::memcmp(entry.destination.data(), request.destination, 16) && !std::memcmp(entry.tag.data(), request.tag, 16))
                return NetworkPathAdmission::Duplicate;
        }
        return available ? NetworkPathAdmission::Accepted : NetworkPathAdmission::Full;
    }

    // Only call after shape, context, required-stamp and local response policy
    // checks. Forwarding transport ID is deliberately outside this identity.
    // Refuse when all32 live entries are occupied; never evict a live replay
    // guard under pressure. A duplicate does not refresh its expiry.
    NetworkPathAdmission admitPath(const NetworkPathRequestView& request, uint32_t now)
    {
        return admitPathWhen(request, now, []() noexcept
                             { return true; });
    }

    // Gate must not allocate, throw or reenter this owner. Duplicate/full
    // requests never consume its pacing budget; a closed gate never burns a tag.
    template <class Gate>
    NetworkPathAdmission admitPathWhen(const NetworkPathRequestView& request, uint32_t now, Gate&& gate)
    {
        static_assert(noexcept(gate()), "Network path pacing gate must not throw");
        if (!request.destination || !request.tag) return NetworkPathAdmission::Invalid;
        Path* free = nullptr;
        for (auto& entry : paths_)
        {
            if (entry.active && uint32_t(now - entry.accepted) >= kPathTtlMs) entry.active = false;
            if (!entry.active)
            {
                if (!free) free = &entry;
                continue;
            }
            if (std::memcmp(entry.destination.data(), request.destination, 16) == 0 &&
                std::memcmp(entry.tag.data(), request.tag, 16) == 0) return NetworkPathAdmission::Duplicate;
        }
        if (!free) return NetworkPathAdmission::Full;
        if (!gate()) return NetworkPathAdmission::Invalid;
        std::memcpy(free->destination.data(), request.destination, 16);
        std::memcpy(free->tag.data(), request.tag, 16);
        free->accepted = now;
        free->active = true;
        return NetworkPathAdmission::Accepted;
    }

    // Supply the original packet's full hash and a VALID observation, after the
    // owning route policy accepts this fresh announce. Same-material stamps may
    // legitimately recur in different signed packets. Replaying one packet
    // cannot extend a cache lifetime. Invalid/opaque tails never supply a cost.
    NetworkCostObservation observeCost(const uint8_t destination[16], const uint8_t packet_hash[32],
                                       const NetworkStampObservation& observation, uint64_t policy_generation,
                                       uint32_t now, bool fresh_route_accepted)
    {
        if (!fresh_route_accepted || !destination || !packet_hash || observation.status != NetworkStampStatus::Valid ||
            observation.network_link_cost_fp > kNetworkStampMaximumCostFp) return NetworkCostObservation::Ignored;
        Cost* selected = nullptr;
        Cost* oldest = nullptr;
        for (auto& entry : costs_)
        {
            if (entry.active && uint32_t(now - entry.accepted) >= kCostTtlMs) entry.active = false;
            if (!entry.active)
            {
                if (!selected) selected = &entry;
                continue;
            }
            if (entry.policy_generation == policy_generation && std::memcmp(entry.destination.data(), destination, 16) == 0)
            {
                if (std::memcmp(entry.packet_hash.data(), packet_hash, 32) == 0) return NetworkCostObservation::Duplicate;
                selected = &entry;
                break;
            }
            if (!oldest || uint32_t(now - entry.accepted) > uint32_t(now - oldest->accepted)) oldest = &entry;
        }
        if (!selected) selected = oldest;
        if (!selected) return NetworkCostObservation::Ignored;
        selected->active = true;
        selected->accepted = now;
        selected->policy_generation = policy_generation;
        selected->cost.link_request_cost_fp = observation.network_link_cost_fp;
        selected->cost.announce_stamp_value_fp = observation.value_fp;
        std::memcpy(selected->destination.data(), destination, 16);
        std::memcpy(selected->material_hash.data(), observation.material_hash, 32);
        std::memcpy(selected->packet_hash.data(), packet_hash, 32);
        return NetworkCostObservation::Stored;
    }

    // Recompute material_hash from the CURRENT peer destination/public/name.
    // A destination-only lookup could silently reuse an old identity's cost.
    bool recallCost(const uint8_t destination[16], const uint8_t material_hash[32], uint64_t policy_generation,
                    uint32_t now, NetworkDestinationCost& output)
    {
        output = {};
        if (!destination || !material_hash) return false;
        for (auto& entry : costs_)
        {
            if (entry.active && uint32_t(now - entry.accepted) >= kCostTtlMs) entry.active = false;
            if (entry.active && entry.policy_generation == policy_generation &&
                std::memcmp(entry.destination.data(), destination, 16) == 0 &&
                std::memcmp(entry.material_hash.data(), material_hash, 32) == 0)
            {
                output = entry.cost;
                return true;
            }
        }
        return false;
    }

    void clear()
    {
        for (auto& entry : paths_) entry = {};
        for (auto& entry : costs_) entry = {};
    }

  private:
    struct Path
    {
        std::array<uint8_t, 16> destination{}, tag{};
        uint32_t accepted = 0;
        bool active = false;
    };
    struct Cost
    {
        uint64_t policy_generation = 0;
        std::array<uint8_t, 16> destination{};
        std::array<uint8_t, 32> material_hash{}, packet_hash{};
        NetworkDestinationCost cost{};
        uint32_t accepted = 0;
        bool active = false;
    };
    std::array<Path, kPathCapacity> paths_{};
    std::array<Cost, kCostCapacity> costs_{};
};
static_assert(sizeof(NetworkStampState) <= 4096, "Keep bounded network state within aggregate8KiB budget");
} // namespace chat::reticulum
