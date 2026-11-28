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

#include "chat/infra/lxmf/lxmf_consumer_storage.h"
#include "chat/infra/lxmf/lxmf_resource_storage.h"
#include <array>

namespace chat::lxmf::runtime
{
// Serialized synchronous adapter consumption, like the admission ledger.
// Copies Link incarnation and owns a generation-checked budget token; retains
// no session/resource/pending-response pointer. The caller retains input.
class ConsumerAdmissionScope
{
  public:
    enum class OwnerKind : uint8_t
    {
        Link,
        ServerLocal
    };
    // A local custody reservation has its own generation and domain. It never
    // claims that a destination or packet slot is a live Link incarnation.
    bool acquireServerLocal(const uint8_t destination[16], uint64_t generation, size_t input_capacity)
    {
        if (!destination || !generation || token.active()) return false;
        uint8_t nonzero = 0;
        for (size_t i = 0; i < 16; ++i) nonzero |= destination[i];
        if (!nonzero || !token.acquire(destination)) return false;
        if (!token.tryReserveExtra(input_capacity, 0))
        {
            token.release();
            return false;
        }
        owner_kind = OwnerKind::ServerLocal;
        std::memcpy(owner_destination.data(), destination, 16);
        owner_generation = generation;
        link_id.fill(0);
        link_incarnation = 0;
        return true;
    }
    bool ownerCurrent() const
    {
        if (!token.active()) return false;
        uint8_t nonzero = 0;
        if (owner_kind == OwnerKind::Link)
        {
            for (auto value : link_id) nonzero |= value;
            return nonzero && link_incarnation != 0;
        }
        for (auto value : owner_destination) nonzero |= value;
        uint8_t link_nonzero = 0;
        for (auto value : link_id) link_nonzero |= value;
        return nonzero && owner_generation != 0 && !link_nonzero && !link_incarnation;
    }
    bool acquire(const uint8_t link[16], uint64_t incarnation,
                 const ResourceAdmissionLease* response_owner, size_t unleased_input_bytes = 0)
    {
        if (!link || !incarnation || token.active()) return false;
        if (response_owner)
        {
            if (!response_owner->active() || !response_owner->matchesLink(link)) return false;
            if (!token.acquireOwner(*response_owner)) return false;
        }
        else if (!token.acquire(link)) return false;
        if (!token.tryReserveExtra(unleased_input_bytes, 0))
        {
            token.release();
            return false;
        }
        std::memcpy(link_id.data(), link, 16);
        link_incarnation = incarnation;
        owner_kind = OwnerKind::Link;
        owner_generation = 0;
        owner_destination.fill(0);
        return true;
    }
    static ConsumerAdmissionScope* current() { return active_; }
    class Activation
    {
      public:
        explicit Activation(ConsumerAdmissionScope* scope) : previous_(active_) { active_ = scope; }
        ~Activation() { active_ = previous_; }
        Activation(const Activation&) = delete;
        Activation& operator=(const Activation&) = delete;

      private:
        ConsumerAdmissionScope* previous_;
    };
    void configure(ConsumerMemory& memory)
    {
        memory.limit = kEspResourceGlobalBytes;
        memory.context = &token;
        memory.reserve = ResourceAdmissionLease::ConsumerExtra::reserveBytes;
        memory.release = ResourceAdmissionLease::ConsumerExtra::releaseBytes;
        memory.reserve_metadata = ResourceAdmissionLease::ConsumerExtra::reserveMetadata;
        memory.release_metadata = ResourceAdmissionLease::ConsumerExtra::releaseMetadata;
    }
    ResourceAdmissionLease::ConsumerExtra token;
    OwnerKind owner_kind = OwnerKind::Link;
    std::array<uint8_t, 16> owner_destination{};
    uint64_t owner_generation = 0;
    std::array<uint8_t, 16> link_id{};
    uint64_t link_incarnation = 0;

  private:
    inline static ConsumerAdmissionScope* active_ = nullptr;
};
} // namespace chat::lxmf::runtime
