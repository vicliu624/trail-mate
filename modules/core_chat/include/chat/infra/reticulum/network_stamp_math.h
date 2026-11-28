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
#include <cstddef>
#include <cstdint>

namespace chat::reticulum
{
// Network costs use the official unsigned Q8.8 grid, independently of LXMF
// delivery/PN policy and their stamp lengths/workblock expansion.
constexpr uint16_t kNetworkStampCostScale = 256;
constexpr uint16_t kNetworkStampMaximumCostFp = 100U * kNetworkStampCostScale;
constexpr uint16_t kNetworkLinkMaximumCostFp = 40U * kNetworkStampCostScale;
bool networkStampCostFromNumber(double value, uint16_t& cost_fp);
// Cost zero accepts every 256-bit product and is encoded as all-FF here.
bool networkStampTarget(uint16_t cost_fp, uint8_t target[32]);
bool networkStampHashMeetsCost(const uint8_t product[32], uint16_t cost_fp);
// A zero digest has value256 (65536 on the Q8.8 grid).
uint32_t networkStampHashValueFp(const uint8_t product[32]);
} // namespace chat::reticulum

#include "chat/infra/reticulum/network_stamp_math_inline.h"
