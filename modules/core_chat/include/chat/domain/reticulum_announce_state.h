#pragma once
#include <cstdint>

namespace chat
{
enum class ReticulumAnnounceState : uint8_t
{
    Pending,
    Ready,
    WaitingForTime,
    StorageUnavailable,
    NeedsRepair,
};
} // namespace chat
