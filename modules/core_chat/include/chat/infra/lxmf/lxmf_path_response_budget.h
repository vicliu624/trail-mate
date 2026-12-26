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

#include "chat/infra/rnode/rnode_packet_wire.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace chat::lxmf::runtime
{
// One adapter owner, independent of tags and destination aspects. Six Auto
// peers, four TCP clients and LoRa fit without eviction. Metadata interface
// IDs come from the carrier, never from the requester. A failed send also
// consumes its attempt; configuration/reconnect does not reset the cooldown.
class PathResponseBudget
{
  public:
    static constexpr std::size_t kCapacity = 16;
    bool eligible(uint8_t interface_id, uint32_t now_ms, uint32_t interval_ms) const
    {
        if (!interface_id || !interval_ms || interval_ms >= 0x80000000U) return false;
        bool available = false;
        for (const auto& slot : slots_)
        {
            if (!slot.id)
            {
                available = true;
                continue;
            }
            if (slot.id == interface_id) return uint32_t(now_ms - slot.last_ms) >= std::max(slot.interval_ms, interval_ms);
        }
        return available;
    }
    bool admit(uint8_t interface_id, uint32_t now_ms, uint32_t interval_ms)
    {
        if (!interface_id || !interval_ms || interval_ms >= 0x80000000U) return false;
        Slot* empty = nullptr;
        for (auto& slot : slots_)
        {
            if (!slot.id)
            {
                if (!empty) empty = &slot;
                continue;
            }
            if (slot.id != interface_id) continue;
            if (uint32_t(now_ms - slot.last_ms) < std::max(slot.interval_ms, interval_ms)) return false;
            slot.last_ms = now_ms;
            slot.interval_ms = interval_ms;
            return true;
        }
        if (!empty) return false;
        *empty = {now_ms, interval_ms, interface_id};
        return true;
    }

    // Conservative upper bound for one response, including both RNode radio
    // fragments, the actual recommended preamble, explicit header and CRC16.
    // Limit this traffic class to 10% estimated airtime and at least 20s apart.
    // This is an application traffic budget, not a regional duty-cycle claim.
    static uint32_t loraIntervalMs(float bandwidth_khz, uint8_t sf, uint8_t cr,
                                   std::size_t wire_size = 500)
    {
        if (!(bandwidth_khz > 0)) bandwidth_khz = 125;
        if (!std::isfinite(bandwidth_khz) || bandwidth_khz < 1 || bandwidth_khz > 2000 ||
            !wire_size || wire_size > rnode::kRNodeMaxPayloadSize) return 0;
        sf = std::clamp<uint8_t>(sf ? sf : 9, 5, 12);
        cr = std::clamp<uint8_t>(cr ? cr : 5, 5, 8);
        const auto bandwidth_hz = static_cast<uint32_t>(std::lround(bandwidth_khz * 1000));
        const auto preamble = rnode::recommendPreambleSymbols(bandwidth_hz, sf, cr);
        const uint64_t symbols_per_second_scale = uint64_t(1) << sf;
        const uint64_t de = symbols_per_second_scale * 1000 >= uint64_t(bandwidth_hz) * 16 ? 1 : 0;
        uint64_t airtime_us = 0;
        while (wire_size)
        {
            const auto payload = std::min(wire_size, rnode::kRNodeFragmentPayloadSize);
            const uint64_t bytes = payload + rnode::kRNodeHeaderSize;
            // SX126x uses 6.25 additional symbols and omits eight header
            // coefficient bits at SF5/6 (datasheet section 6.1.4).
            const uint64_t numerator = 8 * bytes + (sf <= 6 ? 36 : 44) - 4 * sf;
            const uint64_t denominator = 4 * (sf - 2 * de);
            const uint64_t payload_symbols = 8 + ((numerator + denominator - 1) / denominator) * cr;
            const uint64_t quarter_symbols = 4 * (preamble + payload_symbols) + (sf <= 6 ? 25 : 17);
            const uint64_t divisor = 4ULL * bandwidth_hz;
            airtime_us += (quarter_symbols * symbols_per_second_scale * 1000000ULL + divisor - 1) / divisor;
            wire_size -= payload;
        }
        const uint64_t interval = std::max<uint64_t>(20000, (airtime_us * 10 + 999) / 1000);
        return interval < 0x80000000ULL ? static_cast<uint32_t>(interval) : 0;
    }

  private:
    struct Slot
    {
        uint32_t last_ms = 0, interval_ms = 0;
        uint8_t id = 0;
    };
    std::array<Slot, kCapacity> slots_{};
};
} // namespace chat::lxmf::runtime
