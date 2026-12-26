#include "chat/infra/reticulum/network_stamp_egress.h"
#include "chat/linux_network_stamp_crypto.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace r = chat::reticulum;
namespace crypto = trailmate::linux_app;
struct Port
{
    uint32_t now = 100;
    uint64_t curves = 0, hashes = 0, max_curve_us = 0;
};
static bool randomBytes(void* context, uint8_t* output, size_t size)
{
    ++static_cast<Port*>(context)->hashes;
    return crypto::networkStampRandom(nullptr, output, size);
}
static bool curve(void* context, uint8_t* pub, uint8_t* priv)
{
    auto& port = *static_cast<Port*>(context);
    ++port.curves;
    const auto start = std::chrono::steady_clock::now();
    const bool ok = crypto::networkStampCurve(nullptr, pub, priv);
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    if (elapsed > static_cast<int64_t>(port.max_curve_us)) port.max_curve_us = elapsed;
    return ok;
}
static uint32_t now(void* context) { return static_cast<Port*>(context)->now; }
int main()
{
    // Logical poll cadence: each trial keeps the production 15 s deadline and
    // hard 32-detached/1-curve operation counts. Host crypto elapsed is measured
    // separately; this does not simulate an ESP curve's execution duration.
    for (const uint32_t step : {50U, 10U, 1U})
    {
        unsigned pr_ready = 0, lr_ready = 0, pr_expired = 0, lr_expired = 0;
        uint64_t curves = 0, hashes = 0, max_curve_us = 0;
        const auto start = std::chrono::steady_clock::now();
        for (unsigned trial = 0; trial < 8; ++trial)
        {
            r::NetworkStampEgress owner;
            r::NetworkStampJobBinding binding;
            binding.identity_generation = binding.owner_generation = binding.policy_generation = 1;
            std::memset(binding.owner, trial + 1, 16);
            owner.bind(binding);
            uint8_t destination[16];
            std::memset(destination, trial + 11, 16);
            Port port;
            assert(owner.requestPath(destination, 0, true, 4045, port.now, randomBytes, &port) == r::NetworkEgressState::Pending);
            assert(owner.prepareLink(destination, 3200, port.now, crypto::networkStampSigning, nullptr) == r::NetworkEgressState::Pending);
            bool path_done = false, link_done = false;
            while (!path_done || !link_done)
            {
                const auto poll = owner.poll(port.now, randomBytes, curve, &port, now, &port);
                assert(poll.detached_attempts <= 32 && poll.curve_attempts <= 1);
                const uint8_t* proof = nullptr;
                if (!path_done)
                {
                    const auto state = owner.pathReady(0, port.now, proof);
                    if (state != r::NetworkEgressState::Pending)
                    {
                        assert(state == r::NetworkEgressState::Ready || state == r::NetworkEgressState::Expired);
                        pr_ready += state == r::NetworkEgressState::Ready;
                        pr_expired += state == r::NetworkEgressState::Expired;
                        owner.releasePath(0);
                        path_done = true;
                    }
                }
                if (!link_done)
                {
                    const auto state = owner.linkState(port.now);
                    if (state != r::NetworkEgressState::Pending)
                    {
                        assert(state == r::NetworkEgressState::Ready || state == r::NetworkEgressState::Expired);
                        lr_ready += state == r::NetworkEgressState::Ready;
                        lr_expired += state == r::NetworkEgressState::Expired;
                        owner.releaseLink();
                        link_done = true;
                    }
                }
                port.now += step;
                assert(port.now <= 15100 + step);
            }
            curves += port.curves;
            hashes += port.hashes;
            if (port.max_curve_us > max_curve_us) max_curve_us = port.max_curve_us;
        }
        const auto host_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        std::printf("{\"logical_poll_ms\":%u,\"trials\":8,\"pr_cost_fp\":4045,\"lr_cost_fp\":3200,\"pr_ready\":%u,\"pr_expired\":%u,\"lr_ready\":%u,\"lr_expired\":%u,\"curves\":%llu,\"random_calls\":%llu,\"max_host_curve_us\":%llu,\"host_elapsed_ms\":%lld}\n",
                    step, pr_ready, pr_expired, lr_ready, lr_expired, static_cast<unsigned long long>(curves),
                    static_cast<unsigned long long>(hashes), static_cast<unsigned long long>(max_curve_us), static_cast<long long>(host_ms));
    }
}
