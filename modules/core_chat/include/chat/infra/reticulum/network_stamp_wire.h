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
#include <algorithm>
#include <cstring>

namespace chat::reticulum
{
// Append to BOTH the original signed announce domain and transmitted app bytes.
// Announce's fractional/integer byte order deliberately differs from fp_bytes.
inline bool writeNetworkAnnounceExtension(const uint8_t stamp[kNetworkDetachedStampSize], uint16_t link_cost_fp,
                                          uint8_t flags, uint8_t* output, size_t capacity)
{
    if (!stamp || !output || capacity < kNetworkAnnounceExtensionSize || link_cost_fp > kNetworkStampMaximumCostFp) return false;
    std::memmove(output + 2, stamp, kNetworkDetachedStampSize);
    output[0] = 0xc1;
    output[1] = flags;
    output[16] = static_cast<uint8_t>(link_cost_fp);
    output[17] = static_cast<uint8_t>(link_cost_fp >> 8U);
    return true;
}

// Current transport-aware48/64-byte PR format. Stamps bind destination+tag;
// forwarding transport ID may change without invalidating the stamp.
// Caller owns payload scratch and packet storage; these must not overlap any
// input or each other. No legacy fallback is emitted here.
inline bool buildNetworkPathRequest(const uint8_t destination[16], const uint8_t transport_id[16], const uint8_t tag[16],
                                    const uint8_t* stamp, uint8_t flags, uint8_t* scratch, size_t scratch_capacity,
                                    uint8_t* output, size_t* capacity)
{
    if (!capacity) return false;
    const size_t available = *capacity;
    *capacity = 0;
    const size_t payload_size = stamp ? 64 : 48;
    if (!destination || !transport_id || !tag || !scratch || !output || scratch_capacity < payload_size ||
        available < payload_size + kPacketHeader1Size ||
        !std::any_of(destination, destination + 16, [](uint8_t byte)
                     { return byte != 0; }) ||
        !std::any_of(tag, tag + 16, [](uint8_t byte)
                     { return byte != 0; })) return false;
    std::memcpy(scratch, destination, 16);
    std::memcpy(scratch + 16, transport_id, 16);
    std::memcpy(scratch + 32, tag, 16);
    if (stamp)
    {
        scratch[48] = 0xc1;
        scratch[49] = flags;
        std::memcpy(scratch + 50, stamp, kNetworkDetachedStampSize);
    }
    uint8_t control[16];
    computePathRequestDestinationHash(control);
    size_t size = available;
    if (!buildHeader1Packet(PacketType::Data, DestinationType::Plain, PacketContext::None, false,
                            control, scratch, payload_size, output, &size)) return false;
    *capacity = size;
    return true;
}
} // namespace chat::reticulum
