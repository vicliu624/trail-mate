#include "chat/infra/lxmf/lxmf_path_response_budget.h"
#include <cassert>
#include <cstdio>
#include <vector>
struct DataRate
{
    struct
    {
        uint8_t spreadingFactor, codingRate;
        float bandwidth;
    } lora;
};
struct PacketConfig
{
    struct
    {
        bool ldrOptimize, crcEnabled, implicitHeader;
        uint16_t preambleLength;
    } lora;
};
#include "radiolib_airtime_reference.inc"
int main()
{
    using Budget = chat::lxmf::runtime::PathResponseBudget;
    struct Failure
    {
        float bw;
        uint8_t sf, cr;
        unsigned bytes, actual, required;
    };
    std::vector<Failure> samples;
    unsigned total = 0, under = 0, defaults = 0, default_under = 0;
    for (float bw : {7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f, 62.5f, 125.0f, 250.0f, 500.0f})
        for (uint8_t sf = 5; sf <= 12; ++sf)
            for (uint8_t cr = 5; cr <= 8; ++cr)
                for (unsigned bytes = 1; bytes <= chat::rnode::kRNodeMaxPayloadSize; ++bytes)
                {
                    const uint32_t bandwidth_hz = static_cast<uint32_t>(std::lround(bw * 1000));
                    DataRate rate{{sf, cr, bw}};
                    PacketConfig packet{{(uint64_t(1) << sf) * 1000 >= uint64_t(bandwidth_hz) * 16,
                                         true, false, chat::rnode::recommendPreambleSymbols(bandwidth_hz, sf, cr)}};
                    uint64_t duration = 0;
                    unsigned remaining = bytes;
                    while (remaining)
                    {
                        const unsigned fragment = std::min<unsigned>(remaining, chat::rnode::kRNodeFragmentPayloadSize);
                        duration += oracle_lora(rate, packet, fragment + chat::rnode::kRNodeHeaderSize);
                        remaining -= fragment;
                    }
                    const unsigned required = std::max<uint64_t>(20000, (duration * 10 + 999) / 1000);
                    const auto actual = Budget::loraIntervalMs(bw, sf, cr, bytes);
                    ++total;
                    if (bytes == 500)
                    {
                        ++defaults;
                        default_under += actual < required;
                    }
                    if (actual < required)
                    {
                        ++under;
                        if (samples.size() < 12) samples.push_back({bw, sf, cr, bytes, actual, required});
                    }
                }
    std::printf("{\"total\":%u,\"underestimates\":%u,\"production_500_cases\":%u,\"production_500_underestimates\":%u,\"samples\":[",
                total, under, defaults, default_under);
    bool comma = false;
    for (const auto& item : samples)
    {
        if (comma) std::putchar(',');
        comma = true;
        std::printf("{\"bw\":%.3f,\"sf\":%u,\"cr\":%u,\"bytes\":%u,\"actual_ms\":%u,\"radio_lib_bound_ms\":%u}",
                    item.bw, item.sf, item.cr, item.bytes, item.actual, item.required);
    }
    std::puts("]}");
    return under ? 1 : 0;
}
