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
#include <cstring>

namespace chat::reticulum
{
// Three fixed local announce purposes, one64-byte record each. Persist only
// public proof data; no signing or encryption private key is serialized.
struct NetworkStampProofRecord
{
    uint8_t bytes[64]{};
};

inline bool encodeNetworkStampProofRecord(const uint8_t material[90], const uint8_t proof[14],
                                          uint16_t target, NetworkStampProofRecord& record, uint8_t hash[32])
{
    std::memset(record.bytes, 0, sizeof(record.bytes));
    if (!material || !proof || !hash || target > kNetworkStampMaximumCostFp ||
        !fullHashJoined(material, 90, proof, 14, hash) || !networkStampHashMeetsCost(hash, target)) return false;
    const uint32_t value = networkStampHashValueFp(hash);
    std::memcpy(record.bytes, "NSP1", 4);
    if (!fullHashJoined(material, 90, nullptr, 0, record.bytes + 4)) return false;
    std::memcpy(record.bytes + 36, proof, 14);
    record.bytes[50] = static_cast<uint8_t>(target >> 8);
    record.bytes[51] = static_cast<uint8_t>(target);
    for (unsigned i = 0; i < 4; ++i) record.bytes[52 + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
    if (!fullHashJoined(record.bytes, 56, nullptr, 0, hash)) return false;
    std::memcpy(record.bytes + 56, hash, 8);
    return true;
}

inline bool validateNetworkStampProofRecord(const NetworkStampProofRecord& record, const uint8_t material[90],
                                            uint16_t target, uint8_t hash[32])
{
    if (!material || !hash || target > kNetworkStampMaximumCostFp || std::memcmp(record.bytes, "NSP1", 4) ||
        ((uint16_t(record.bytes[50]) << 8) | record.bytes[51]) != target ||
        !fullHashJoined(record.bytes, 56, nullptr, 0, hash) || std::memcmp(hash, record.bytes + 56, 8) ||
        !fullHashJoined(material, 90, nullptr, 0, hash) || std::memcmp(hash, record.bytes + 4, 32) ||
        !fullHashJoined(material, 90, record.bytes + 36, 14, hash) || !networkStampHashMeetsCost(hash, target)) return false;
    uint32_t recorded = 0;
    for (unsigned i = 0; i < 4; ++i) recorded = (recorded << 8) | record.bytes[52 + i];
    return recorded == networkStampHashValueFp(hash);
}
} // namespace chat::reticulum
