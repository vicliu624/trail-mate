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

#include "chat/infra/reticulum/network_stamp_state.h"
#include "chat/infra/reticulum/path_request_wire.h"
#include <limits>

namespace chat::reticulum
{
// Borrowed application bytes admitted after the original full announce signature.
// The raw ParsedAnnounce and packet remain the signature/archive/forwarding domain.
struct VerifiedAnnounceApplicationView
{
    const uint8_t* data = nullptr;
    std::size_t size = 0;
    uint64_t verification = 0;
};

struct NetworkStampIngressOptions
{
    NetworkStampPolicy policy{};
};

// One serialized protocol owner. All hashing scratch and replay/cost state have
// fixed storage; borrowed packet bytes are never retained for deferred work.
class NetworkStampIngress
{
  public:
    NetworkStampIngress() = default;
    NetworkStampIngress(const NetworkStampIngress&) = delete;
    NetworkStampIngress& operator=(const NetworkStampIngress&) = delete;
    // All carriers on the same worker bind the same configuration epoch.
    // Internal owner invalidation still changes on identity/interface resets.
    void bindPolicyGeneration(uint64_t generation)
    {
        if (policy_generation_ == generation) return;
        reset();
        policy_generation_ = generation;
    }
    uint64_t policyGeneration() const { return policy_generation_; }
    bool configure(const NetworkStampIngressOptions& options)
    {
        const auto& a = options_.policy;
        const auto& b = options.policy;
        if (a.enabled == b.enabled && a.enforce_announces == b.enforce_announces &&
            a.enforce_path_requests == b.enforce_path_requests && a.enforce_link_requests == b.enforce_link_requests &&
            a.destination_cost_fp == b.destination_cost_fp && a.path_request_cost_fp == b.path_request_cost_fp &&
            a.link_request_cost_fp == b.link_request_cost_fp) return usable_;
        reset();
        options_ = options;
        return usable_;
    }

    bool bind(const uint8_t owner[16], uint64_t owner_generation = 0)
    {
        if (!owner || !usable_) return false;
        if (!bound_ || owner_generation_ != owner_generation || std::memcmp(owner_, owner, sizeof(owner_)))
        {
            reset();
            std::memcpy(owner_, owner, sizeof(owner_));
            owner_generation_ = owner_generation;
            bound_ = true;
        }
        return usable_;
    }

    void reset()
    {
        state_.clear();
        observation_ = {};
        pending_ = false;
        bound_ = false;
        if (generation_ == std::numeric_limits<uint64_t>::max()) usable_ = false;
        else ++generation_;
        if (verification_ == std::numeric_limits<uint64_t>::max()) usable_ = false;
        else ++verification_;
    }

    // Precondition: full original signature and destination/identity binding
    // succeeded. This step never writes replay or advertised-cost state.
    const char* verifyAnnounce(const uint8_t* raw, std::size_t size, const ParsedPacket& packet,
                               const ParsedAnnounce& announce, VerifiedAnnounceApplicationView& view)
    {
        view = {};
        pending_ = false;
        if (!bound_ || !usable_ || verification_ == std::numeric_limits<uint64_t>::max()) return "network_stamp_owner_invalid";
        ++verification_;
        const char* error = verifyAnnounceNetworkStamp(packet, announce, options_.policy, observation_, scratch_, sizeof(scratch_));
        if (error) return error;
        view = {observation_.application_data, observation_.application_size, verification_};
        observation_.application_data = nullptr;
        observation_.application_size = 0;
        if (observation_.status == NetworkStampStatus::Valid)
        {
            if (!raw || !size || size > kReticulumMtu)
            {
                view = {};
                return "network_stamp_packet_hash_failed";
            }
            computePacketHash(raw, size, packet_hash_);
            std::memcpy(destination_, packet.destination_hash, sizeof(destination_));
            pending_ = true;
        }
        return nullptr;
    }

    // Call only after the route owner has accepted a fresh route. A cached
    // response/replay never extends the cost lifetime.
    NetworkCostObservation acceptAnnounce(const VerifiedAnnounceApplicationView& view, uint32_t now, bool fresh_route)
    {
        if (!pending_ || !bound_ || !usable_ || view.verification != verification_) return NetworkCostObservation::Ignored;
        pending_ = false;
        return state_.observeCost(destination_, packet_hash_, observation_, generation_, now, fresh_route);
    }

    bool recallCost(const uint8_t destination[16], const uint8_t current_material_hash[32], uint32_t now, NetworkDestinationCost& cost)
    {
        cost = {};
        return bound_ && usable_ && state_.recallCost(destination, current_material_hash, generation_, now, cost);
    }

    const char* verifyPathRequest(const ParsedPacket& packet, NetworkPathRequestView& view)
    {
        view = {};
        if (!bound_ || !usable_) return "network_stamp_owner_invalid";
        uint8_t control[16];
        computePathRequestDestinationHash(control);
        if (!packet.valid || packet.packet_type != PacketType::Data || packet.destination_type != DestinationType::Plain ||
            packet.context != static_cast<uint8_t>(PacketContext::None) || !packet.destination_hash ||
            std::memcmp(packet.destination_hash, control, sizeof(control)) || !parseNetworkPathRequest(packet.payload, packet.payload_len, view))
            return "invalid_network_path_request";
        return verifyPathRequestNetworkStamp(view, options_.policy, scratch_, sizeof(scratch_));
    }

    const char* verifyLinkRequest(const ParsedPacket& packet)
    {
        if (!bound_ || !usable_) return "network_stamp_owner_invalid";
        if (!packet.valid || packet.packet_type != PacketType::LinkRequest || packet.destination_type != DestinationType::Single ||
            packet.context != static_cast<uint8_t>(PacketContext::None)) return "invalid_network_link_request";
        // Upstream STAMPS_ENABLED controls announces/PRs. LR enforcement is
        // independent and still applies while those checks are disabled.
        NetworkStampPolicy link_policy = options_.policy;
        link_policy.enabled = true;
        return verifyLinkRequestNetworkStamp(packet.destination_hash, packet.payload, packet.payload_len, link_policy, scratch_, sizeof(scratch_));
    }

    NetworkPathAdmission admitPathRequest(const NetworkPathRequestView& view, uint32_t now)
    {
        return bound_ && usable_ ? state_.admitPath(view, now) : NetworkPathAdmission::Invalid;
    }
    NetworkPathAdmission probePathRequest(const NetworkPathRequestView& view, uint32_t now) const
    {
        return bound_ && usable_ ? state_.probePath(view, now) : NetworkPathAdmission::Invalid;
    }

    template <class Gate>
    NetworkPathAdmission admitPathRequestWhen(const NetworkPathRequestView& view, uint32_t now, Gate&& gate)
    {
        return bound_ && usable_ ? state_.admitPathWhen(view, now, static_cast<Gate&&>(gate)) : NetworkPathAdmission::Invalid;
    }

    const NetworkStampPolicy& policy() const { return options_.policy; }

  private:
    NetworkStampState state_;
    NetworkStampIngressOptions options_;
    NetworkStampObservation observation_;
    uint8_t scratch_[90]{};
    uint8_t packet_hash_[32]{}, destination_[16]{}, owner_[16]{};
    uint64_t generation_ = 1, verification_ = 1, owner_generation_ = 0, policy_generation_ = 0;
    bool bound_ = false, pending_ = false, usable_ = true;
};
} // namespace chat::reticulum
