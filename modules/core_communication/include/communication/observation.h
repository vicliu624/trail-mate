#pragma once

#include "message.h"

namespace communication::business
{
// One borrowed immutable observation. A packet carrying several observations
// can share its source and one storage transaction without fusing their clocks.
// These views are synchronous and never own transport or event buffers.
template <MessageKind K, typename Payload>
struct Observation
{
    static_assert(disposition(K) == Disposition::Observation);
    static constexpr MessageKind kind = K;
    const Payload& payload;
};

} // namespace communication::business
