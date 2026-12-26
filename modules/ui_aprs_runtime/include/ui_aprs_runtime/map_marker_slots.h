#pragma once

#include "radio_aprs/communication_types.h"
#include <algorithm>
#include <array>

namespace ui::aprs_runtime::detail
{
inline bool sameMapEntity(const communication::PositionView& a, const communication::PositionView& b)
{
    const auto* left = std::get_if<communication::AprsStationId>(&a.station.value);
    const auto* right = std::get_if<communication::AprsStationId>(&b.station.value);
    if (!left || !right || a.station.protocol != b.station.protocol || left->ssid != right->ssid ||
        left->callsign.size != right->callsign.size || a.entity_kind != b.entity_kind ||
        a.entity_name.size != b.entity_name.size) return false;
    return std::equal(left->callsign.bytes.begin(), left->callsign.bytes.begin() + left->callsign.size, right->callsign.bytes.begin()) &&
           std::equal(a.entity_name.bytes.begin(), a.entity_name.bytes.begin() + a.entity_name.size, b.entity_name.bytes.begin());
}

// Reserve surviving entities first, so a new arrival cannot steal the button
// (and keyboard focus) of a later entity in the read model. N means unassigned.
template <std::size_t N>
std::array<std::size_t, N> assignMapMarkerSlots(const std::array<communication::PositionView, N>& previous,
                                                const std::array<communication::PositionView, N>& visible,
                                                std::size_t count)
{
    std::array<std::size_t, N> slots;
    slots.fill(N);
    std::array<bool, N> reserved{};
    count = std::min(count, N);
    for (std::size_t i = 0; i < count; ++i)
        for (std::size_t slot = 0; slot < N; ++slot)
            if (!reserved[slot] && sameMapEntity(previous[slot], visible[i]))
            {
                slots[i] = slot;
                reserved[slot] = true;
                break;
            }
    for (std::size_t i = 0; i < count; ++i)
        if (slots[i] == N)
            for (std::size_t slot = 0; slot < N; ++slot)
                if (!reserved[slot])
                {
                    slots[i] = slot;
                    reserved[slot] = true;
                    break;
                }
    return slots;
}
} // namespace ui::aprs_runtime::detail
