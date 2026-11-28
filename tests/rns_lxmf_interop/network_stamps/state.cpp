#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "chat/infra/reticulum/network_stamp_state.h"
#include <cassert>
#include <cstdio>

namespace r = chat::reticulum;
int main()
{
    r::NetworkStampState state;
    uint8_t destination[16]{}, tag[16]{}, transport[16]{};
    r::NetworkPathRequestView request{destination, transport, tag, nullptr};
    unsigned checks = 0;
    auto check = [&](bool value)
    { ++checks; assert(value); };
    using Path = r::NetworkPathAdmission;
    using Cost = r::NetworkCostObservation;
    check(state.admitPath({}, 0) == Path::Invalid);
    check(state.admitPath(request, 0) == Path::Accepted);
    transport[0] = 1;
    check(state.admitPath(request, 1) == Path::Duplicate);
    check(state.admitPath(request, r::NetworkStampState::kPathTtlMs - 1) == Path::Duplicate);
    check(state.admitPath(request, r::NetworkStampState::kPathTtlMs) == Path::Accepted);
    state.clear();
    for (unsigned index = 0; index < 32; ++index)
    {
        tag[0] = index;
        check(state.admitPath(request, 0) == Path::Accepted);
    }
    tag[0] = 32;
    check(state.admitPath(request, 1) == Path::Full);
    tag[0] = 0;
    check(state.admitPath(request, 1) == Path::Duplicate);
    tag[0] = 32;
    check(state.admitPath(request, r::NetworkStampState::kPathTtlMs) == Path::Accepted);
    state.clear();
    const uint32_t start = UINT32_MAX - 9;
    check(state.admitPath(request, start) == Path::Accepted);
    check(state.admitPath(request, start + r::NetworkStampState::kPathTtlMs - 1) == Path::Duplicate);
    check(state.admitPath(request, start + r::NetworkStampState::kPathTtlMs) == Path::Accepted);
    state.clear();

    r::NetworkStampObservation observation;
    observation.value_fp = 800;
    observation.network_link_cost_fp = 384;
    observation.material_hash[0] = 42;
    uint8_t packet[32]{};
    r::NetworkDestinationCost recalled;
    check(state.observeCost(destination, packet, observation, 1, 0, true) == Cost::Ignored);
    observation.status = r::NetworkStampStatus::Valid;
    check(state.observeCost(destination, packet, observation, 1, 0, false) == Cost::Ignored);
    check(!state.recallCost(destination, observation.material_hash, 1, 0, recalled));
    check(state.observeCost(destination, packet, observation, 1, 0, true) == Cost::Stored);
    check(state.recallCost(destination, observation.material_hash, 1, 0, recalled));
    check(recalled.link_request_cost_fp == 384 && recalled.announce_stamp_value_fp == 800);
    check(!state.recallCost(destination, observation.material_hash, 2, 0, recalled));
    check(recalled.link_request_cost_fp == 0);
    observation.material_hash[0] = 43;
    check(!state.recallCost(destination, observation.material_hash, 1, 0, recalled));
    observation.material_hash[0] = 42;
    check(state.observeCost(destination, packet, observation, 1, 100, true) == Cost::Duplicate);
    check(state.recallCost(destination, observation.material_hash, 1, r::NetworkStampState::kCostTtlMs - 1, recalled));
    check(!state.recallCost(destination, observation.material_hash, 1, r::NetworkStampState::kCostTtlMs, recalled));
    check(state.observeCost(destination, packet, observation, 1, start, true) == Cost::Stored);
    check(state.recallCost(destination, observation.material_hash, 1, start + r::NetworkStampState::kCostTtlMs - 1, recalled));
    check(!state.recallCost(destination, observation.material_hash, 1, start + r::NetworkStampState::kCostTtlMs, recalled));
    state.clear();
    for (unsigned index = 0; index < 16; ++index)
    {
        destination[0] = index;
        check(state.observeCost(destination, packet, observation, 1, index, true) == Cost::Stored);
    }
    destination[0] = 16;
    check(state.observeCost(destination, packet, observation, 1, 16, true) == Cost::Stored);
    destination[0] = 0;
    check(!state.recallCost(destination, observation.material_hash, 1, 16, recalled));
    destination[0] = 1;
    check(state.recallCost(destination, observation.material_hash, 1, 16, recalled));
    // A reused destination stamp is legal in a fresh packet. Only the original
    // packet hash is a duplicate; no detached-nonce blacklist is introduced.
    packet[0] = 1;
    check(state.observeCost(destination, packet, observation, 1, 100, true) == Cost::Stored);
    check(state.recallCost(destination, observation.material_hash, 1, 100, recalled));
    state.clear();
    check(!state.recallCost(destination, observation.material_hash, 1, 100, recalled));
    static_assert(sizeof(r::NetworkStampState) + sizeof(r::NetworkStampJobs) <= 8192);
    std::printf("{\"checks\":%u,\"state_storage_bytes\":%zu,\"job_storage_bytes\":%zu,\"aggregate_bytes\":%zu}\n",
                checks, sizeof(state), sizeof(r::NetworkStampJobs), sizeof(state) + sizeof(r::NetworkStampJobs));
}
