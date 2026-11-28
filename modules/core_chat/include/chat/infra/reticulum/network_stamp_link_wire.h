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

#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/infra/reticulum/network_stamp_egress.h"

namespace chat::reticulum
{
// Ready borrowed keys only. Complete the canonical payload and REAL Link ID
// before creating/publishing any session or transport binding. Callers reuse
// their existing packet scratch; no frame or private key is automatic storage.
inline bool buildPreparedNetworkLinkRequest(const uint8_t destination[16], const NetworkLinkKeyView& keys, uint16_t mtu,
                                            uint8_t* payload, size_t payload_capacity, uint8_t* packet, size_t* packet_size,
                                            uint8_t link_id[16])
{
    if (!destination || !keys.encryption_public || !keys.signing_public || !payload || payload_capacity < 67 || !packet || !packet_size || !link_id) return false;
    std::memcpy(payload, keys.encryption_public, 32);
    std::memcpy(payload + 32, keys.signing_public, 32);
    buildLinkSignalling(mtu, payload + 64);
    return buildHeader1Packet(PacketType::LinkRequest, DestinationType::Single, PacketContext::None, false,
                              destination, payload, 67, packet, packet_size) &&
           computeLinkRequestId(packet, *packet_size, link_id);
}
inline void wipeNetworkPrivateBytes(uint8_t* bytes, size_t size)
{
    auto* output = static_cast<volatile uint8_t*>(bytes);
    while (size--) *output++ = 0;
}
} // namespace chat::reticulum
