#include "radio_uvk10pro/k10_adapter.h"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string_view>

using namespace radio_link;

struct DiscoveryClock final : IRadioClock
{
    std::uint32_t now = 100;
    std::uint32_t monotonicMs() const override { return now; }
    AcceptedTime acceptedUtc() const override { return {}; }
};

struct DiscoveryCentral final : IBleCentralPort
{
    RequestId operation = 0;
    SessionToken session = 0;
    unsigned disconnects = 0;
    SubmitResult scan(SessionToken, RequestId, std::uint32_t) override { return {Admission::Accepted, Error::None}; }
    void stopScan(SessionToken, RequestId) override {}
    SubmitResult connect(const PeerBinding&, SessionToken token, RequestId request) override
    {
        session = token;
        operation = request;
        return {Admission::Accepted, Error::None};
    }
    SubmitResult discover(SessionToken, RequestId request) override
    {
        operation = request;
        return {Admission::Accepted, Error::None};
    }
    SubmitResult subscribe(SessionToken, RequestId, const GattEndpoint&) override { return {Admission::Accepted, Error::None}; }
    SubmitResult write(SessionToken, RequestId, const GattEndpoint&, ByteView, BleWriteMode) override { return {Admission::Accepted, Error::None}; }
    void disconnect(SessionToken) override { ++disconnects; }
    bool pollEvent(BleEventView&) override { return false; }
};

bool discoveryBudget(std::uint32_t initial)
{
    DiscoveryClock clock;
    clock.now = initial;
    DiscoveryCentral central;
    k10::Adapter adapter(central, clock, 77, 0x12345678);
    PeerBinding peer;
    peer.selected = true;
    constexpr std::string_view id = "radio.uvk10pro";
    peer.adapter_id.size = static_cast<std::uint16_t>(id.size());
    std::copy(id.begin(), id.end(), peer.adapter_id.bytes.begin());
    if (adapter.start(peer, 1).admission != Admission::Accepted) return false;
    const auto connection_operation = central.operation;
    clock.now += 14800;
    BleEventView connected;
    connected.kind = BleEventKind::Connected;
    connected.session = central.session;
    connected.operation = connection_operation;
    adapter.onBleEvent(connected);
    const auto discovery_started = clock.now;
    Snapshot snapshot;
    for (const std::uint32_t elapsed : {201U, 15000U, 34999U})
    {
        clock.now = discovery_started + elapsed;
        adapter.onBleEvent(connected); // A stale completion must not extend the budget.
        adapter.tick(clock.now, 1);
        adapter.snapshot(snapshot);
        if (snapshot.phase != Phase::Discovering || central.disconnects) return false;
    }
    clock.now = discovery_started + 35000;
    adapter.tick(clock.now, 1);
    adapter.snapshot(snapshot);
    return snapshot.phase == Phase::Fault && central.disconnects == 1;
}

int main()
{
    if (!discoveryBudget(100) || !discoveryBudget(UINT32_MAX - 20000))
    {
        std::cerr << "Independent bounded discovery deadline regression failed\n";
        return 1;
    }
    return 0;
}
