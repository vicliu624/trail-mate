#pragma once
#include <cstdint>

namespace sys
{
enum class EpochSource : uint8_t
{
    None = 0,
    Network,
    Gnss,
    Manual,
    Host,
    OsSynchronized
};

struct EpochObservation
{
    uint32_t epoch_s = 0;
    uint64_t observed_ms = 0;
    EpochSource source = EpochSource::None;
};
} // namespace sys
