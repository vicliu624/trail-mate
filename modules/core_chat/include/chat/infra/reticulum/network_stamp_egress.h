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

#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "chat/infra/reticulum/network_stamp_proof_record.h"
#include "chat/infra/reticulum/network_stamp_wire.h"

namespace chat::reticulum
{
enum class NetworkEgressState : uint8_t
{
    Pending,
    Ready,
    Busy,
    Expired,
    Failed
};

struct NetworkLinkKeyView
{
    const uint8_t* encryption_public = nullptr;
    const uint8_t* encryption_private = nullptr;
    const uint8_t* signing_public = nullptr;
    const uint8_t* signing_private = nullptr;
};

// One serialized mesh-task owner shared by ANN/PR/LR emitters. There is ONE
// four-slot jobs engine, not one per emitter. Private Pending state is never a
// LinkSession, UI Link ID or transport binding. All views expire on the next
// owner operation and must be copied synchronously into final owner storage.
// Exactly1 ANN +2 PR +1 LR admissions fit; full refuses without eviction. Ready
// PR/LR slots retain their original15s deadline. Only an actual emission updates
// carrier/path/clock/pacing state in the platform continuation.
class NetworkStampEgress
{
  public:
    using Random = NetworkStampJobs::Random;
    using KeyPair = NetworkStampJobs::KeyPair;
    using Clock = NetworkStampJobs::MonotonicMs;
    using SigningKey = bool (*)(void*, uint8_t public_key[32], uint8_t private_key[64]);
    struct Persistence
    {
        bool (*load)(void*, uint8_t purpose, NetworkStampProofRecord&) = nullptr;
        bool (*save)(void*, uint8_t purpose, const NetworkStampProofRecord&) = nullptr;
        void* context = nullptr;
    };
    struct Path
    {
        NetworkStampJobHandle handle{};
        uint8_t destination[16]{}, tag[16]{};
        uint32_t started = 0;
        uint8_t route = 0;
        bool live = false, stamped = false;
    };

    NetworkStampEgress() = default;
    bool timedPendingDeadline(uint32_t now, uint32_t& deadline) const { return jobs_.timedPendingDeadline(now, deadline); }
    NetworkStampEgress(const NetworkStampEgress&) = delete;
    NetworkStampEgress& operator=(const NetworkStampEgress&) = delete;
    ~NetworkStampEgress() { reset(); }
    void setPersistence(Persistence port) { persistence_ = port; }

    bool bind(const NetworkStampJobBinding& binding)
    {
        if (bound_ && equal(binding_, binding)) return false;
        reset();
        binding_ = binding;
        bound_ = true;
        return true;
    }
    void reset()
    {
        jobs_.clear();
        wipe(&link_, sizeof(link_));
        wipe(&result_, sizeof(result_));
        for (auto& path : paths_) wipe(&path, sizeof(path));
        announce_ = {};
        bound_ = false;
    }
    const NetworkStampJobBinding& binding() const { return binding_; }

    NetworkStampJobs::PollResult poll(uint32_t now, Random random, KeyPair key_pair, void* crypto,
                                      Clock clock = nullptr, void* clock_user = nullptr)
    {
        return jobs_.poll(now, random, key_pair, crypto, clock, clock_user);
    }

    // A Pending announce does not enter the platform clock/sign/send path.
    // Different purposes retry through their existing bounded scheduler; the
    // proof cache covers all3 purposes without retaining a packet/app pointer.
    NetworkEgressState announce(uint8_t purpose, const uint8_t material[90], uint16_t target, uint32_t now,
                                const uint8_t*& proof)
    {
        proof = nullptr;
        if (!bound_ || !material || purpose >= records_.size() || target > kNetworkStampMaximumCostFp) return NetworkEgressState::Failed;
        const uint8_t bit = uint8_t(1U << purpose);
        if (!(loaded_ & bit))
        {
            loaded_ |= bit;
            if (persistence_.load && !persistence_.load(persistence_.context, purpose, records_[purpose]))
                std::memset(records_[purpose].bytes, 0, sizeof(records_[purpose].bytes));
        }
        if (validateNetworkStampProofRecord(records_[purpose], material, target, hash_))
        {
            proof = records_[purpose].bytes + 36;
            return NetworkEgressState::Ready;
        }
        if (announce_.handle.generation)
        {
            if (announce_.purpose != purpose || announce_.target != target) return NetworkEgressState::Busy;
            if (!fullHashJoined(material, 90, nullptr, 0, hash_) || std::memcmp(hash_, announce_.material_hash, 32)) return NetworkEgressState::Busy;
            const auto state = jobs_.state(announce_.handle, now);
            if (state == NetworkStampJobState::Pending) return NetworkEgressState::Pending;
            const bool ready = state == NetworkStampJobState::Ready && jobs_.copyReady(announce_.handle, binding_, now, result_) &&
                               encodeNetworkStampProofRecord(material, result_.stamp, target, records_[purpose], hash_);
            jobs_.release(announce_.handle);
            announce_ = {};
            wipe(&result_, sizeof(result_));
            if (!ready) return state == NetworkStampJobState::Expired ? NetworkEgressState::Expired : NetworkEgressState::Failed;
            dirty_ |= bit;
            proof = records_[purpose].bytes + 36;
            return NetworkEgressState::Ready;
        }
        announce_.handle = jobs_.ensure(NetworkStampJobKind::Announce, material, 90, target, binding_, now, 0);
        if (!announce_.handle.generation) return NetworkEgressState::Busy;
        announce_.purpose = purpose;
        announce_.target = target;
        if (!fullHashJoined(material, 90, nullptr, 0, announce_.material_hash))
        {
            jobs_.release(announce_.handle);
            announce_ = {};
            return NetworkEgressState::Failed;
        }
        return NetworkEgressState::Pending;
    }
    void flushPersistence()
    {
        if (!persistence_.save) return;
        for (uint8_t i = 0; i < records_.size(); ++i)
            if ((dirty_ & (1U << i)) && persistence_.save(persistence_.context, i, records_[i])) dirty_ &= uint8_t(~(1U << i));
    }

    NetworkEgressState requestPath(const uint8_t destination[16], uint8_t route, bool stamped, uint16_t target,
                                   uint32_t now, Random random, void* crypto)
    {
        if (!bound_ || !destination || target > kNetworkStampMaximumCostFp) return NetworkEgressState::Failed;
        for (auto& path : paths_)
            if (path.live && path.route == route && !std::memcmp(path.destination, destination, 16)) return NetworkEgressState::Pending;
        for (auto& path : paths_)
        {
            if (path.live) continue;
            if (!random || !random(crypto, path.tag, 16)) return NetworkEgressState::Failed;
            bool nonzero = false;
            for (auto byte : path.tag) nonzero |= byte != 0;
            if (!nonzero) return NetworkEgressState::Failed;
            std::memcpy(path.destination, destination, 16);
            path.route = route;
            path.started = now;
            path.stamped = stamped;
            if (stamped)
            {
                std::memcpy(material_, destination, 16);
                std::memcpy(material_ + 16, path.tag, 16);
                path.handle = jobs_.ensure(NetworkStampJobKind::PathRequest, material_, 32, target, binding_, now);
                if (!path.handle.generation)
                {
                    wipe(&path, sizeof(path));
                    return NetworkEgressState::Busy;
                }
            }
            path.live = true;
            return NetworkEgressState::Pending;
        }
        return NetworkEgressState::Busy;
    }
    const Path& path(size_t index) const { return paths_[index]; }
    static constexpr size_t pathCapacity() { return 2; }
    NetworkEgressState pathReady(size_t index, uint32_t now, const uint8_t*& proof)
    {
        proof = nullptr;
        if (index >= paths_.size() || !paths_[index].live) return NetworkEgressState::Failed;
        auto& path = paths_[index];
        if (uint32_t(now - path.started) >= NetworkStampJobs::kRequestTimeoutMs) return NetworkEgressState::Expired;
        if (!path.stamped) return NetworkEgressState::Ready;
        const auto state = jobs_.state(path.handle, now);
        if (state == NetworkStampJobState::Pending) return NetworkEgressState::Pending;
        if (state == NetworkStampJobState::Expired) return NetworkEgressState::Expired;
        if (state != NetworkStampJobState::Ready || !jobs_.copyReady(path.handle, binding_, now, result_)) return NetworkEgressState::Failed;
        proof = result_.stamp;
        return NetworkEgressState::Ready;
    }
    void releasePath(size_t index)
    {
        if (index >= paths_.size()) return;
        jobs_.release(paths_[index].handle);
        wipe(&paths_[index], sizeof(paths_[index]));
        wipe(&result_, sizeof(result_));
    }

    NetworkEgressState prepareLink(const uint8_t destination[16], uint16_t target, uint32_t now,
                                   SigningKey signing, void* crypto)
    {
        if (!bound_ || !destination || target > kNetworkLinkMaximumCostFp) return NetworkEgressState::Failed;
        if (link_.handle.generation)
        {
            if (std::memcmp(link_.destination, destination, 16)) return NetworkEgressState::Busy;
            if (link_.target != target)
            {
                // A newly authenticated requirement invalidates this private
                // admission. Never publish its old, possibly weaker key or
                // restart an attacker's repeated cost-change deadline.
                releaseLink();
                return NetworkEgressState::Failed;
            }
            return linkState(now);
        }
        if (!signing || !signing(crypto, link_.public_key, link_.private_key))
        {
            wipe(&link_, sizeof(link_));
            return NetworkEgressState::Failed;
        }
        std::memcpy(material_, destination, 16);
        std::memcpy(material_ + 16, link_.public_key, 32);
        link_.handle = jobs_.ensure(NetworkStampJobKind::LinkRequest, material_, 48, target, binding_, now);
        if (!link_.handle.generation)
        {
            wipe(&link_, sizeof(link_));
            return NetworkEgressState::Busy;
        }
        std::memcpy(link_.destination, destination, 16);
        link_.target = target;
        return NetworkEgressState::Pending;
    }
    NetworkEgressState linkState(uint32_t now)
    {
        switch (jobs_.state(link_.handle, now))
        {
        case NetworkStampJobState::Pending:
            return NetworkEgressState::Pending;
        case NetworkStampJobState::Ready:
            return NetworkEgressState::Ready;
        case NetworkStampJobState::Expired:
            return NetworkEgressState::Expired;
        default:
            return NetworkEgressState::Failed;
        }
    }
    bool linkKeys(const uint8_t destination[16], uint32_t now, NetworkLinkKeyView& keys)
    {
        keys = {};
        if (!destination || std::memcmp(destination, link_.destination, 16) ||
            !jobs_.copyReady(link_.handle, binding_, now, result_)) return false;
        keys = {result_.encryption_public, result_.encryption_private, link_.public_key, link_.private_key};
        return true;
    }
    bool linkPendingFor(const uint8_t destination[16]) const
    {
        return link_.handle.generation && destination && !std::memcmp(destination, link_.destination, 16);
    }
    void releaseLink()
    {
        jobs_.release(link_.handle);
        wipe(&link_, sizeof(link_));
        wipe(&result_, sizeof(result_));
    }
    size_t occupied() const { return jobs_.occupied(); }

  private:
    NetworkStampJobs jobs_;
    NetworkStampJobBinding binding_{};
    Persistence persistence_{};
    std::array<NetworkStampProofRecord, 3> records_{};
    std::array<Path, 2> paths_{};
    struct Announce
    {
        NetworkStampJobHandle handle{};
        uint8_t material_hash[32]{};
        uint16_t target = 0;
        uint8_t purpose = 0;
    } announce_;
    struct Link
    {
        NetworkStampJobHandle handle{};
        uint8_t destination[16]{}, public_key[32]{}, private_key[64]{};
        uint16_t target = 0;
    } link_;
    NetworkStampJobResult result_{};
    uint8_t material_[90]{}, hash_[32]{};
    uint8_t loaded_ = 0, dirty_ = 0;
    bool bound_ = false;

    static bool equal(const NetworkStampJobBinding& a, const NetworkStampJobBinding& b)
    {
        return a.identity_generation == b.identity_generation && a.owner_generation == b.owner_generation &&
               a.policy_generation == b.policy_generation && !std::memcmp(a.owner, b.owner, 16);
    }
    static void wipe(void* data, size_t size)
    {
        auto* bytes = static_cast<volatile uint8_t*>(data);
        while (size--) *bytes++ = 0;
    }
};
static_assert(sizeof(NetworkStampEgress) <= 2304, "Shared network egress owner must fit the all-in8192 ledger");
} // namespace chat::reticulum
