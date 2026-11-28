/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include <cstdint>

namespace chat
{
// Unknown is absence of evidence. AdvertisedNone explicitly clears an older
// policy; AdvertisedCostQ8 includes zero, which still requests a delivery stamp.
enum class ReticulumDeliveryStampCostState : uint8_t
{
    Unknown = 0,
    AdvertisedNone = 1,
    AdvertisedCostQ8 = 2,
};
struct ReticulumDeliveryStampCost
{
    uint32_t seen_s = 0;
    uint16_t q8 = 0;
    ReticulumDeliveryStampCostState state = ReticulumDeliveryStampCostState::Unknown;
    bool valid() const
    {
        return (state == ReticulumDeliveryStampCostState::Unknown ||
                state == ReticulumDeliveryStampCostState::AdvertisedNone)
                   ? q8 == 0
                   : state == ReticulumDeliveryStampCostState::AdvertisedCostQ8 && q8 <= 25600;
    }
    bool known() const { return state != ReticulumDeliveryStampCostState::Unknown && valid(); }
    bool fresh(uint32_t now_s) const
    {
        return known() && seen_s && now_s >= seen_s && now_s - seen_s <= 45U * 24U * 60U * 60U;
    }
    bool operator==(const ReticulumDeliveryStampCost& other) const
    {
        return seen_s == other.seen_s && q8 == other.q8 && state == other.state;
    }
    bool operator!=(const ReticulumDeliveryStampCost& other) const { return !(*this == other); }
};
} // namespace chat
