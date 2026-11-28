#pragma once
#include <cstdint>

namespace platform::ui::reticulum_announce_clock
{
enum class BootstrapProof : uint8_t
{
    None,
    FreshIdentity,
    ObservedEpoch
};

enum class NextStatus : uint8_t
{
    Ready,
    AwaitingTime,
    StorageUnavailable,
    InvalidHistory,
    InvalidInput,
    Exhausted
};
} // namespace platform::ui::reticulum_announce_clock
