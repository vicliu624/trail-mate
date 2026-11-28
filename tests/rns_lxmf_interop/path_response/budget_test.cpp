#include "chat/infra/lxmf/lxmf_path_response_budget.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main()
{
    using Budget = chat::lxmf::runtime::PathResponseBudget;
    unsigned cases = 0;
    const auto check = [&](bool value)
    { assert(value); ++cases; };
    Budget budget;
    check(!budget.admit(0, 0, 1000));
    check(!budget.admit(1, 0, 0));
    check(!budget.admit(1, 0, 0x80000000U));
    check(budget.admit(1, 0, 20000));
    check(!budget.admit(1, 1, 20000));
    check(!budget.admit(1, 19999, 1000)); // A faster new policy retains the prior debt.
    check(budget.admit(16, 1, 1000));
    check(budget.admit(32, 1, 1000));
    check(budget.admit(1, 20000, 1000));
    check(!budget.admit(1, 20500, 1000)); // Includes retries of failed attempts.
    check(budget.admit(1, 21000, 1000));
    Budget wrapped;
    check(wrapped.admit(1, 0xffffff9bU, 200));
    check(!wrapped.admit(1, 98, 200));
    check(wrapped.admit(1, 99, 200));
    Budget full;
    bool filled = true;
    for (uint8_t id = 1; id <= Budget::kCapacity; ++id) filled &= full.admit(id, 0, 1000);
    check(filled);
    check(!full.admit(17, 1000, 1000)); // No eviction to bypass an earlier debt.
    check(full.admit(1, 1000, 1000));
    // Independently calculated explicit-header/CRC16 LoRa golden:
    // SF9/BW125/CR4:5, preamble18, RNode fragments255+247:
    // (315.25+310.25)*4.096ms*10 = 25620.48ms, rounded up.
    check(Budget::loraIntervalMs(125, 9, 5) == 25621);
    check(Budget::loraIntervalMs(0, 0, 0) == 25621);
    check(Budget::loraIntervalMs(125, 12, 5) == 185304);
    check(Budget::loraIntervalMs(7.8f, 5, 5, 225) == 20195);
    check(Budget::loraIntervalMs(7.8f, 6, 5, 225) == 33826);
    check(Budget::loraIntervalMs(std::numeric_limits<float>::infinity(), 9, 5) == 0);
    check(Budget::loraIntervalMs(125, 9, 5, 0) == 0 && Budget::loraIntervalMs(125, 9, 5, 509) == 0);
    bool monotonic = true;
    for (uint8_t sf = 5; sf < 12; ++sf)
        monotonic &= Budget::loraIntervalMs(125, sf, 5) <= Budget::loraIntervalMs(125, sf + 1, 5);
    for (const auto bytes : {1U, 198U, 254U, 255U, 500U})
        monotonic &= Budget::loraIntervalMs(125, 12, 5, bytes) >= 20000 &&
                     Budget::loraIntervalMs(125, 12, 5, bytes) >= Budget::loraIntervalMs(250, 12, 5, bytes);
    check(monotonic);
    std::printf("{\"passed\":%u,\"budget_bytes\":%zu,\"default_lora_interval_ms\":%u}\n",
                cases, sizeof(Budget), Budget::loraIntervalMs(125, 9, 5));
}
