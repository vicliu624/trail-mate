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

#pragma once

#include "chat/infra/lxmf/lxmf_announce_clock_retry.h"
#include "chat/infra/lxmf/lxmf_announce_defaults.h"
#include "chat/infra/reticulum/network_stamp_ingress.h"
#include "chat/linux_reticulum_announce.h"
#include "sys/epoch_observation.h"
#include <cstring>
#include <string>

namespace trailmate::linux_app
{
// Owned by the mesh worker. Uses its normal packet sender and never opens a
// second radio or IP interface.
class LinuxReticulumRadioAnnounce
{
  public:
    using Sender = bool (*)(void*, const uint8_t*, size_t);
    explicit LinuxReticulumRadioAnnounce(const platform::linux_runtime::LinuxReticulumIdentity& identity)
        : announce_(identity), identity_(identity) {}
    void bindNetworkStampIngress(::chat::reticulum::NetworkStampIngress& ingress) { ingress_ = &ingress; }
    void bindNetworkStampEgress(::chat::reticulum::NetworkStampEgress& owner, const ::chat::reticulum::NetworkStampConfig& config)
    {
        announce_.bindNetworkStampEgress(owner, config);
    }

    void configure(bool enabled, const std::string& name, uint32_t now)
    {
        const char* effective_name = ::chat::lxmf::announceDisplayName(name.c_str());
        if (enabled_ == enabled && name_ == effective_name) return;
        enabled_ = enabled;
        name_ = effective_name;
        started_ = now;
        interval_ = 5000;
        responded_ = false;
    }

    void tick(uint32_t now, uint32_t utc, Sender send, void* context)
    {
        if (!enabled_ || (!clock_retry_.sourceChanged(sys::epoch_observation_revision()) && uint32_t(now - started_) < interval_)) return;
        const bool sent = advertise(now, utc, false, send, context);
        if (announce_.networkPending()) return;
        started_ = now;
        interval_ = 30000;
        if (sent) interval_ = ::chat::lxmf::kDefaultAnnounceIntervalMs;
        else if (clock_retry_.waiting()) interval_ = ::chat::lxmf::runtime::AnnounceClockRetry::kAwaitingRetryMs;
    }

    bool receive(const uint8_t* bytes, size_t size, uint32_t now, uint32_t utc, Sender send, void* context)
    {
        if (!enabled_) return false;
        ::chat::reticulum::ParsedPacket packet;
        if (!::chat::reticulum::parsePacket(bytes, size, &packet)) return false;
        uint8_t control[16], local[16];
        ::chat::reticulum::computePathRequestDestinationHash(control);
        if (packet.packet_type != ::chat::reticulum::PacketType::Data ||
            packet.destination_type != ::chat::reticulum::DestinationType::Plain ||
            packet.context != 0 || packet.payload_len < 16 ||
            std::memcmp(packet.destination_hash, control, 16)) return false;
        announce_.destination(LinuxReticulumAnnounce::Aspect::Delivery, local);
        if (std::memcmp(packet.payload, local, 16)) return false;
        ::chat::reticulum::NetworkPathRequestView request;
        if (ingress_ && (!ingress_->bind(identity_.identityHash().data(), identity_.generation()) || ingress_->verifyPathRequest(packet, request) ||
                         ingress_->probePathRequest(request, now) != ::chat::reticulum::NetworkPathAdmission::Accepted)) return true;
        if (!responded_ || uint32_t(now - responded_at_) >= 1000)
        {
            (void)advertise(now, utc, true, send, context);
            if (attempted_)
            {
                if (ingress_) (void)ingress_->admitPathRequest(request, now);
                responded_ = true;
                responded_at_ = now;
            }
        }
        return true;
    }

  private:
    bool advertise(uint32_t now, uint32_t utc, bool response, Sender send, void* context)
    {
        attempted_ = false;
        if (!send || !clock_retry_.due(now, sys::epoch_observation_revision())) return false;
        const bool built = announce_.build(LinuxReticulumAnnounce::Aspect::Delivery, name_.c_str(), utc, response);
        if (!announce_.networkPending()) clock_retry_.record(now, sys::epoch_observation_revision(), announce_.clockStatus());
        if (!built) return false;
        attempted_ = true;
        return send(context, announce_.data(), announce_.size());
    }
    LinuxReticulumAnnounce announce_;
    const platform::linux_runtime::LinuxReticulumIdentity& identity_;
    ::chat::reticulum::NetworkStampIngress* ingress_ = nullptr;
    ::chat::lxmf::runtime::AnnounceClockRetry clock_retry_;
    std::string name_;
    uint32_t started_ = 0, interval_ = 5000, responded_at_ = 0;
    bool enabled_ = false, responded_ = false, attempted_ = false;
};
} // namespace trailmate::linux_app
