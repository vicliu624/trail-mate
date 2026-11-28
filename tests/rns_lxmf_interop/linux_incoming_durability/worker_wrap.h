#pragma once
#include "chat/domain/chat_types.h"
#include <array>
#include <cstdint>
#include <vector>

namespace incoming_worker_test
{
struct Commit
{
    std::array<uint8_t, 32> hash{};
    bool durable = false;
};
struct Snapshot
{
    std::vector<Commit> dequeued;
    unsigned returned = 0, failed_proofs = 0, proof_before_commit = 0;
    uint64_t ticks = 0, received = 0;
    size_t pending = 0;
    bool blocked = false;
};
// The latch is outside the worker mutex, at its external Links call. It never
// substitutes an admission result, a queue, or a persistence decision.
void arm();
void release();
void waitBlocked();
void failProofs(bool);
Snapshot snapshot();
} // namespace incoming_worker_test
