#pragma once

#include <cstdint>

namespace team
{
// Stable discriminants for the reserved kind byte in PSR2 records. Old
// writers emitted zero for every use, including destinations and track data.
enum class PositionKind : std::uint8_t
{
    Legacy = 0,
    Member = 1,
    Waypoint = 2,
    Track = 3,
    ChatLocation = 4
};
} // namespace team
