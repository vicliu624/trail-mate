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

#include "chat/linux_reticulum_announce.h"
#include "chat/infra/lxmf/lxmf_announce_defaults.h"
#include "chat/infra/lxmf/lxmf_announce_readiness.h"
#include "platform/linux/epoch_quality.h"
#include "platform/ui/reticulum_announce_clock.h"
#include "sys/clock.h"
#include <algorithm>
#include <cstring>
#if defined(TRAIL_MATE_HAS_OPENSSL)
#include <openssl/rand.h>
#endif
namespace trailmate::linux_app
{
namespace r = ::chat::reticulum;
void LinuxReticulumAnnounce::destination(Aspect aspect, uint8_t output[16]) const
{
    uint8_t name[10];
    r::computeNameHash(aspect == Aspect::Delivery ? "lxmf" : "lxst", aspect == Aspect::Delivery ? "delivery" : "telephony", name);
    r::computeDestinationHash(name, identity_.identityHash().data(), output);
}
bool LinuxReticulumAnnounce::prepareStamp(Aspect aspect, const uint8_t*& proof)
{
    proof = nullptr;
    network_pending_ = false;
    if (!stamp_config_ || !stamp_config_->stamp_destinations) return true;
    if (!stamps_ || !identity_.ready()) return false;
    destination(aspect, signed_.data());
    std::memcpy(signed_.data() + 16, identity_.publicKey().data(), 64);
    r::computeNameHash(aspect == Aspect::Delivery ? "lxmf" : "lxst", aspect == Aspect::Delivery ? "delivery" : "telephony", signed_.data() + 80);
    const auto state = stamps_->announce(aspect == Aspect::Delivery ? 0 : 2, signed_.data(),
                                         stamp_config_->destination_value_fp, ::sys::millis_now(), proof);
    network_pending_ = state == r::NetworkEgressState::Pending || state == r::NetworkEgressState::Busy;
    return state == r::NetworkEgressState::Ready;
}
bool LinuxReticulumAnnounce::build(Aspect aspect, const char* name, uint32_t utc, bool response)
{
    size_ = 0;
    network_pending_ = false;
    namespace clock = ::platform::ui::reticulum_announce_clock;
    clock_status_ = clock::NextStatus::InvalidInput;
    if (!identity_.ready()) return false;
    name = ::chat::lxmf::announceDisplayName(name);
    uint8_t target[16];
    destination(aspect, target);
    std::memcpy(payload_.data(), identity_.publicKey().data(), 64);
    r::computeNameHash(aspect == Aspect::Delivery ? "lxmf" : "lxst", aspect == Aspect::Delivery ? "delivery" : "telephony", payload_.data() + 64);
    const uint8_t* network_proof = nullptr;
    if (!prepareStamp(aspect, network_proof)) return false;
    uint64_t emitted = 0;
    const uint8_t purpose = aspect == Aspect::Delivery ? 0 : 2;
    auto proof = identity_.hasFreshAnnouncePermit(purpose) ? clock::BootstrapProof::FreshIdentity : clock::BootstrapProof::None;
    if (sys::has_fresh_epoch_observation(utc) || platform::linux_runtime::observe_synchronized_epoch(utc))
        proof = clock::BootstrapProof::ObservedEpoch;
    const bool clock_ready = clock::next(target, utc, identity_.generation(), emitted, proof, &clock_status_);
    identity_.noteAnnounceState(purpose, ::chat::lxmf::runtime::announceReadiness(clock_status_));
    if (!clock_ready) return false;
    identity_.consumeFreshAnnouncePermit(purpose);
#if defined(TRAIL_MATE_HAS_OPENSSL)
    if (RAND_bytes(payload_.data() + 74, 5) != 1) return false;
#else
    return false;
#endif
    for (unsigned index = 0; index < 5; ++index) payload_[79 + index] = uint8_t(emitted >> (8 * (4 - index)));
    size_t label_size = name ? std::min<size_t>(strnlen(name, 128), 31) : 0;
    if (name)
        while (label_size && (uint8_t(name[label_size]) & 0xc0) == 0x80) --label_size;
    std::memcpy(signed_.data(), target, 16);
    std::memcpy(signed_.data() + 16, payload_.data(), 84);
    if (label_size) std::memcpy(signed_.data() + 100, name, label_size);
    const size_t extension_size = network_proof ? r::kNetworkAnnounceExtensionSize : 0;
    if (network_proof && !r::writeNetworkAnnounceExtension(network_proof, stamp_config_->link_request_cost_fp, 0,
                                                           signed_.data() + 100 + label_size, signed_.size() - 100 - label_size)) return false;
    if (!identity_.sign(signed_.data(), 100 + label_size + extension_size, payload_.data() + 84)) return false;
    if (label_size) std::memcpy(payload_.data() + 148, name, label_size);
    if (extension_size) std::memcpy(payload_.data() + 148 + label_size, signed_.data() + 100 + label_size, extension_size);
    size_ = packet_.size();
    return r::buildHeader1Packet(r::PacketType::Announce, r::DestinationType::Single,
                                 response ? r::PacketContext::PathResponse : r::PacketContext::None,
                                 false, target, payload_.data(), 148 + label_size + extension_size, packet_.data(), &size_);
}
} // namespace trailmate::linux_app
