#include "platform/linux/detail/aprs_reconnect_policy.h"
#include <cassert>
#include <cstdint>

using platform::linux_runtime::detail::ReconnectPolicy;
using namespace radio_link;
int main()
{
    ReconnectPolicy policy;
    assert(!policy.due(0, Phase::Idle, Error::None));
    policy.configure(true);
    assert(!policy.due(100, Phase::Fault, Error::Disconnected));
    assert(!policy.due(2099, Phase::Fault, Error::Disconnected));
    assert(policy.due(2100, Phase::Fault, Error::Disconnected));
    // Backoff increases, rather than issuing one request per worker tick.
    assert(!policy.due(2200, Phase::Unavailable, Error::BackendUnavailable));
    assert(!policy.due(6199, Phase::Unavailable, Error::BackendUnavailable));
    assert(policy.due(6200, Phase::Unavailable, Error::BackendUnavailable));
    policy.manualDisconnect();
    assert(!policy.due(100000, Phase::Idle, Error::None));
    policy.connecting();
    assert(!policy.due(100001, Phase::Connecting, Error::None));
    assert(!policy.due(100002, Phase::Receiving, Error::None));
    assert(!policy.due(100003, Phase::Idle, Error::Disconnected));
    assert(policy.due(102003, Phase::Idle, Error::Disconnected));
    for (const auto error : {Error::UnsupportedFirmware, Error::AuthenticationRequired, Error::InvalidInput, Error::ProtocolError})
    {
        policy.configure(true);
        assert(!policy.due(0, Phase::Fault, error));
        assert(!policy.due(60000, Phase::Fault, error));
    }
    // No retries while a connection, handshake, stop or missing-time wait runs.
    for (const auto phase : {Phase::Connecting, Phase::Discovering, Phase::Handshaking, Phase::ForwardingRequested, Phase::AwaitingTime, Phase::Stopping})
    {
        policy.configure(true);
        assert(!policy.due(0, phase, Error::None));
        assert(!policy.due(60000, phase, Error::None));
    }
    policy.configure(true);
    assert(!policy.due(UINT32_MAX - 999, Phase::Idle, Error::Disconnected));
    assert(!policy.due(999, Phase::Idle, Error::Disconnected));
    assert(policy.due(1000, Phase::Idle, Error::Disconnected));
    // Saturate at one minute without arithmetic overflow.
    policy.configure(true);
    std::uint32_t now = 0;
    for (const auto delay : {2000u, 4000u, 8000u, 16000u, 32000u, 60000u, 60000u})
    {
        assert(!policy.due(now, Phase::Fault, Error::Disconnected));
        assert(!policy.due(now + delay - 1, Phase::Fault, Error::Disconnected));
        assert(policy.due(now + delay, Phase::Fault, Error::Disconnected));
        now += delay + 1;
    }
    policy.configure(false);
    assert(!policy.due(now + 60000, Phase::Idle, Error::Disconnected));
    for (const auto error : {Error::Unsupported, Error::UnsupportedFirmware, Error::AuthenticationRequired, Error::InvalidInput, Error::ProtocolError})
    {
        policy.configure(true);
        assert(!policy.due(0, Phase::Fault, error));
        assert(!policy.due(60000, Phase::Fault, error));
    }
}
