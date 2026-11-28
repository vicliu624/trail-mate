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
#include "chat/domain/reticulum_network_stamp_config.h"
#include "chat/infra/reticulum/network_stamp_egress.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "platform/linux/mesh/linux_reticulum_identity.h"
#include "platform/ui/reticulum_announce_clock_types.h"

namespace trailmate::linux_app
{
// Worker-owned scratch for signed local delivery/telephony advertisements.
class LinuxReticulumAnnounce
{
  public:
    enum class Aspect
    {
        Delivery,
        Telephony
    };
    explicit LinuxReticulumAnnounce(const platform::linux_runtime::LinuxReticulumIdentity& identity) : identity_(identity) {}
    bool build(Aspect, const char* display_name, uint32_t utc_seconds, bool path_response = false);
    bool prepareStamp(Aspect, const uint8_t*& proof);
    void bindNetworkStampEgress(::chat::reticulum::NetworkStampEgress& owner, const ::chat::reticulum::NetworkStampConfig& config)
    {
        stamps_ = &owner;
        stamp_config_ = &config;
    }
    bool networkPending() const { return network_pending_; }
    const uint8_t* data() const { return packet_.data(); }
    size_t size() const { return size_; }
    platform::ui::reticulum_announce_clock::NextStatus clockStatus() const { return clock_status_; }
    void destination(Aspect, uint8_t output[16]) const;

  private:
    const platform::linux_runtime::LinuxReticulumIdentity& identity_;
    std::array<uint8_t, ::chat::reticulum::kReticulumMtu> packet_{}, payload_{}, signed_{};
    size_t size_ = 0;
    ::chat::reticulum::NetworkStampEgress* stamps_ = nullptr;
    const ::chat::reticulum::NetworkStampConfig* stamp_config_ = nullptr;
    bool network_pending_ = false;
    platform::ui::reticulum_announce_clock::NextStatus clock_status_ = platform::ui::reticulum_announce_clock::NextStatus::Ready;
};
} // namespace trailmate::linux_app
