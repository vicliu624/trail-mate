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

#include "chat/domain/mesh_peer_directory.h"
#include <cstdint>

namespace trailmate::linux_app
{
// Match RNS Identity.RATCHET_EXPIRY. The timestamp is the local receipt time
// retained by the verified announce projection, not the peer's announce time.
inline constexpr uint32_t kLinuxPropagationRatchetExpirySeconds = 30U * 24U * 60U * 60U;

struct LinuxPropagationRatchet
{
    // Borrows the worker-owned directory snapshot for the synchronous encoder.
    const uint8_t* public_key = nullptr;
    bool allowed = true;
    const char* policy = "missing-base-key";
};

inline LinuxPropagationRatchet selectLinuxPropagationRatchet(const chat::ReticulumPeerFacts& peer, uint32_t now_s)
{
    if (!peer.has_ratchet) return {};
    // A cold recalled key cannot establish its age without a comparable UTC
    // receipt time. Do not silently downgrade a known ratchet in this case.
    if (!now_s || !peer.ratchet_seen_s) return {nullptr, false, "unknown-ratchet-age"};
    if (peer.ratchet_seen_s > now_s) return {nullptr, false, "future-ratchet-receipt"};
    if (now_s - peer.ratchet_seen_s >= kLinuxPropagationRatchetExpirySeconds)
        return {nullptr, true, "expired-base-key"};
    // Key validity is enforced by X25519 in the encoder. An invalid current key
    // must fail encryption instead of selecting the long-term identity key.
    return {peer.ratchet_pub, true, "current-ratchet"};
}
} // namespace trailmate::linux_app
