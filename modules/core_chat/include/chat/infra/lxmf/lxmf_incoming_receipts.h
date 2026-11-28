/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

/**
 * @file lxmf_incoming_receipts.h
 * @brief Bounded ownership of standard proofs awaiting inbox durability.
 */
#pragma once

#include "chat/domain/chat_types.h"
#include "chat/ports/i_incoming_delivery_commit_port.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace chat::lxmf::runtime
{

enum class IncomingProofKind : uint8_t
{
    DirectPacket,
    LinkPacket,
    LinkResource,
    PropagationCustody,
    ServerLocalDelivery
};

/** The signed LXMF domain and the business delivery it materialised. */
struct IncomingReceiptBinding
{
    std::array<uint8_t, 32> message_hash{};
    std::array<uint8_t, 16> local_destination{};
    std::array<uint8_t, 16> source_destination{};
    std::array<uint8_t, 16> conversation_destination{};
    std::array<uint8_t, 16> conversation_identity_hash{};
    NodeId from = 0;
    NodeId to = 0;
    bool source_unverified = false;
};

/** No borrowed packet, session pointer, signing key or payload is retained. */
struct IncomingReceiptTransport
{
    IncomingProofKind kind = IncomingProofKind::DirectPacket;
    // Actual RNS packet hash, used for packet proofs and forgetPacket retry
    // release. Never substitute a resource hash here. Resource completion may
    // have no single dedup packet; in that case this field remains zero.
    std::array<uint8_t, 32> proof_hash{};
    // Standard ResourcePrf is these two independent values concatenated.
    // Neither value is the signed LXMF message hash in binding.
    std::array<uint8_t, 32> resource_hash{};
    std::array<uint8_t, 32> resource_proof{};
    std::array<uint8_t, 32> transient_id{};
    std::array<uint8_t, 16> propagation_node{};
    std::array<uint8_t, 16> propagation_request{};
    std::array<uint8_t, 16> link_id{};
    std::array<uint8_t, 16> peer_identity_hash{};
    // Assigned monotonically by the adapter for each new Link incarnation.
    // A reused vector slot, link ID or wrapping millisecond clock is insufficient.
    uint64_t link_generation = 0;
    // Local PN inbox attempt; independent of Link incarnation and wire proofs.
    uint64_t local_owner_generation = 0;
    uint8_t ingress_interface = 0;
};

struct IncomingReceipt
{
    IncomingReceiptBinding binding{};
    IncomingReceiptTransport transport{};
    uint32_t reserved_ms = 0;
    bool admitted = false;
    bool durable = false;
    bool volatile_accepted = false;
    uint64_t owner_token = 0;
};

/**
 * Single-owner, non-reentrant adapter state. Keep this object in adapter/member
 * storage, not on an ESP task stack. It neither performs I/O nor defines a new
 * proof format. The adapter must verify the live Link generation and identity
 * before sending, and use the existing standard RNS packet/resource proof.
 *
 * Reserve before queue insertion, admit only after success. A reservation for
 * an already admitted business delivery needs no second queue item. Different
 * packet/resource attempts retain separate proof owners. Durable duplicates
 * after retirement go through the authoritative inbox dedup/commit path again.
 *
 * Every cancellation callback must release the matching transport packet's
 * dedup entry so the peer can retry. A failed send keeps the owner. Restart
 * discards this volatile state. Ordinary receipts become eligible only after
 * actual business acceptance. Persistent stores must finish their durable
 * transaction; explicitly volatile stores may acknowledge RAM acceptance.
 * Propagation custody remains persistent-only and is bound to its original
 * request, node and Link incarnation. Publication failure retains its owner.
 */
template <std::size_t Capacity = 24>
class IncomingReceiptLedger
{
  public:
    struct Reservation
    {
        std::size_t index = Capacity;
        uint64_t generation = 0;
        bool inserted = false;
        bool delivery_already_pending = false;
        explicit operator bool() const { return index < Capacity; }
    };

    std::size_t size() const { return count_; }
    constexpr std::size_t capacity() const { return Capacity; }

    Reservation reserve(const IncomingReceiptBinding& binding,
                        const IncomingReceiptTransport& transport,
                        uint32_t now_ms)
    {
        if (zero(binding.message_hash) || zero(binding.local_destination) ||
            zero(binding.source_destination) || zero(binding.conversation_destination) ||
            (transport.kind != IncomingProofKind::DirectPacket &&
             transport.kind != IncomingProofKind::LinkPacket &&
             transport.kind != IncomingProofKind::LinkResource &&
             transport.kind != IncomingProofKind::PropagationCustody &&
             transport.kind != IncomingProofKind::ServerLocalDelivery) ||
            (transport.kind == IncomingProofKind::PropagationCustody
                 ? (zero(transport.transient_id) || zero(transport.propagation_node) ||
                    zero(transport.propagation_request))
             : transport.kind == IncomingProofKind::ServerLocalDelivery
                 ? (zero(transport.transient_id) || !transport.local_owner_generation)
             : transport.kind == IncomingProofKind::LinkResource
                 ? (zero(transport.resource_hash) || zero(transport.resource_proof))
                 : zero(transport.proof_hash)) ||
            (transport.kind != IncomingProofKind::DirectPacket &&
             transport.kind != IncomingProofKind::ServerLocalDelivery &&
             (zero(transport.link_id) || transport.link_generation == 0)) ||
            (transport.kind == IncomingProofKind::ServerLocalDelivery &&
             (!zero(transport.link_id) || transport.link_generation != 0)))
        {
            return {};
        }
        std::size_t vacant = Capacity;
        bool pending = false;
        bool durable = false;
        bool volatile_accepted = false;
        for (std::size_t i = 0; i < Capacity; ++i)
        {
            const auto& slot = slots_[i];
            if (!slot.used)
            {
                if (vacant == Capacity) vacant = i;
                continue;
            }
            if (!sameBinding(slot.receipt.binding, binding)) continue;
            if (sameTransport(slot.receipt.transport, transport))
            {
                return {i, slot.generation, false, slot.receipt.admitted};
            }
            pending = pending || slot.receipt.admitted;
            durable = durable || slot.receipt.durable;
            volatile_accepted = volatile_accepted || slot.receipt.volatile_accepted;
        }
        if (vacant == Capacity || next_generation_ == 0) return {};
        auto& slot = slots_[vacant];
        slot.receipt = {binding, transport, now_ms, false, durable, volatile_accepted};
        slot.generation = next_generation_++;
        slot.receipt.owner_token = slot.generation;
        if (transport.kind == IncomingProofKind::PropagationCustody ||
            transport.kind == IncomingProofKind::ServerLocalDelivery)
            slot.receipt.volatile_accepted = false;
        slot.used = true;
        ++count_;
        return {vacant, slot.generation, true, pending};
    }

    bool admit(Reservation reservation)
    {
        auto* slot = resolve(reservation);
        if (!slot) return false;
        slot->receipt.admitted = true;
        return true;
    }

    template <typename Release>
    bool cancel(Reservation reservation, Release&& release)
    {
        auto* slot = resolve(reservation);
        if (!slot) return false;
        release(slot->receipt);
        retire(*slot);
        return true;
    }

    /**
     * MeshIncomingText does not carry the full signed source domain separately
     * for group conversations. Its full LXMF hash binds that signed source;
     * compare all callback scope fields as well as the full 32-byte hash.
     */
    template <typename Release>
    std::size_t commit(const MeshIncomingText& message,
                       const uint8_t* local_destination,
                       bool durable,
                       Release&& release)
    {
        return commit(message, local_destination,
                      durable ? IncomingDeliveryAcceptance::Persistent : IncomingDeliveryAcceptance::Rejected,
                      release);
    }

    template <typename Release>
    std::size_t commit(const MeshIncomingText& message,
                       const uint8_t* local_destination,
                       IncomingDeliveryAcceptance acceptance,
                       Release&& release)
    {
        if (!message.has_reticulum_lxmf_hash || !local_destination ||
            !hasReticulumDestinationIdentity(message.reticulum_identity)) return 0;
        std::size_t matched = 0;
        for (auto& slot : slots_)
        {
            if (!slot.used || !slot.receipt.admitted ||
                !matchesMessage(slot.receipt.binding, message, local_destination)) continue;
            ++matched;
            if (acceptance == IncomingDeliveryAcceptance::Persistent)
            {
                slot.receipt.durable = true;
                slot.receipt.volatile_accepted = false;
            }
            else if (acceptance == IncomingDeliveryAcceptance::Volatile)
            {
                if (slot.receipt.transport.kind == IncomingProofKind::ServerLocalDelivery)
                {
                    if (!slot.receipt.durable)
                    {
                        release(slot.receipt);
                        retire(slot);
                    }
                    continue;
                }
                if (!slot.receipt.durable &&
                    slot.receipt.transport.kind != IncomingProofKind::PropagationCustody)
                    slot.receipt.volatile_accepted = true;
            }
            else if (!slot.receipt.durable && !slot.receipt.volatile_accepted)
            {
                // A late rejection cannot retract an authoritative durable result.
                release(slot.receipt);
                retire(slot);
            }
        }
        return matched;
    }

    template <typename Send>
    std::size_t drainReady(Send&& send)
    {
        std::size_t sent = 0;
        for (auto& slot : slots_)
        {
            if (slot.used && slot.receipt.admitted &&
                (slot.receipt.durable || slot.receipt.volatile_accepted) && send(slot.receipt))
            {
                retire(slot);
                ++sent;
            }
        }
        return sent;
    }

    /** ttl_ms must be at most INT32_MAX; unsigned subtraction spans clock wrap. */
    template <typename Release>
    std::size_t expire(uint32_t now_ms, uint32_t ttl_ms, Release&& release)
    {
        if (ttl_ms == 0 || ttl_ms > INT32_MAX) return 0;
        return removeIf([=](const IncomingReceipt& receipt)
                        { return static_cast<uint32_t>(now_ms - receipt.reserved_ms) >= ttl_ms; },
                        release);
    }

    template <typename Release>
    std::size_t cancelLink(const uint8_t* link_id, uint64_t generation, Release&& release)
    {
        if (!link_id || generation == 0) return 0;
        return removeIf([=](const IncomingReceipt& receipt)
                        { return receipt.transport.kind != IncomingProofKind::DirectPacket &&
                                 receipt.transport.link_generation == generation &&
                                 std::memcmp(receipt.transport.link_id.data(), link_id, 16) == 0; },
                        release);
    }

    template <typename Release>
    std::size_t clear(Release&& release)
    {
        // Preserve reservation generations: stale handles never become valid
        // when the adapter resets this ledger without reconstructing it.
        return removeIf([](const IncomingReceipt&)
                        { return true; },
                        release);
    }

    template <typename Predicate, typename Release>
    std::size_t discardIf(Predicate&& predicate, Release&& release)
    {
        return removeIf(predicate, release);
    }

  private:
    struct Slot
    {
        IncomingReceipt receipt{};
        uint64_t generation = 0;
        bool used = false;
    };

    template <std::size_t N>
    static bool zero(const std::array<uint8_t, N>& bytes)
    {
        for (const auto byte : bytes)
            if (byte != 0) return false;
        return true;
    }

    static bool sameBinding(const IncomingReceiptBinding& a, const IncomingReceiptBinding& b)
    {
        return a.message_hash == b.message_hash && a.local_destination == b.local_destination &&
               a.source_destination == b.source_destination &&
               a.conversation_destination == b.conversation_destination &&
               a.conversation_identity_hash == b.conversation_identity_hash && a.from == b.from &&
               a.to == b.to && a.source_unverified == b.source_unverified;
    }

    static bool sameTransport(const IncomingReceiptTransport& a, const IncomingReceiptTransport& b)
    {
        return a.kind == b.kind && a.proof_hash == b.proof_hash &&
               a.resource_hash == b.resource_hash && a.resource_proof == b.resource_proof && a.link_id == b.link_id &&
               a.transient_id == b.transient_id && a.propagation_node == b.propagation_node &&
               a.propagation_request == b.propagation_request &&
               a.peer_identity_hash == b.peer_identity_hash && a.link_generation == b.link_generation &&
               a.local_owner_generation == b.local_owner_generation &&
               a.ingress_interface == b.ingress_interface;
    }

    static bool matchesMessage(const IncomingReceiptBinding& binding, const MeshIncomingText& message,
                               const uint8_t* local_destination)
    {
        return std::memcmp(binding.message_hash.data(), message.reticulum_lxmf_hash, 32) == 0 &&
               std::memcmp(binding.local_destination.data(), local_destination, 16) == 0 &&
               std::memcmp(binding.conversation_destination.data(), message.reticulum_identity.destination_hash, 16) == 0 &&
               std::memcmp(binding.conversation_identity_hash.data(), message.reticulum_identity.identity_hash, 16) == 0 &&
               binding.from == message.from && binding.to == message.to &&
               binding.source_unverified == message.source_unverified;
    }

    Slot* resolve(Reservation reservation)
    {
        if (!reservation || !slots_[reservation.index].used ||
            slots_[reservation.index].generation != reservation.generation) return nullptr;
        return &slots_[reservation.index];
    }

    void retire(Slot& slot)
    {
        slot.used = false;
        slot.receipt = {};
        --count_;
    }

    template <typename Predicate, typename Release>
    std::size_t removeIf(Predicate&& predicate, Release&& release)
    {
        std::size_t removed = 0;
        for (auto& slot : slots_)
        {
            if (slot.used && predicate(slot.receipt))
            {
                release(slot.receipt);
                retire(slot);
                ++removed;
            }
        }
        return removed;
    }

    std::array<Slot, Capacity> slots_{};
    std::size_t count_ = 0;
    uint64_t next_generation_ = 1;
};

} // namespace chat::lxmf::runtime
