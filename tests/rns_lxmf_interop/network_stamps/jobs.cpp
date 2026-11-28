#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "chat/infra/reticulum/network_stamp_wire.h"
#include <cassert>
#include <cstdio>
#include <iostream>
#include <openssl/evp.h>
#include <string>
#include <vector>

namespace r = chat::reticulum;
namespace
{
struct Crypto
{
    uint64_t counter = 0;
    uint32_t clock = 0;
    uint32_t clock_step = 0;
    uint32_t random_calls = 0, key_calls = 0;
    bool fail = false;
};
bool randomBytes(void* user, uint8_t* output, size_t size)
{
    auto& crypto = *static_cast<Crypto*>(user);
    ++crypto.random_calls;
    if (crypto.fail) return false;
    ++crypto.counter;
    uint8_t digest[32];
    if (size > sizeof(digest) || !r::fullHashJoined(reinterpret_cast<uint8_t*>(&crypto.counter), sizeof(crypto.counter), nullptr, 0, digest)) return false;
    std::memcpy(output, digest, size);
    crypto.clock += crypto.clock_step;
    return true;
}
bool keyPair(void* user, uint8_t* public_key, uint8_t* private_key)
{
    auto& crypto = *static_cast<Crypto*>(user);
    ++crypto.key_calls;
    if (!randomBytes(user, private_key, 32)) return false;
    auto* key = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, private_key, 32);
    size_t size = 32;
    const bool valid = key && EVP_PKEY_get_raw_public_key(key, public_key, &size) == 1 && size == 32;
    EVP_PKEY_free(key);
    return valid;
}
uint32_t monotonic(void* user) { return static_cast<Crypto*>(user)->clock; }
std::string hex(const uint8_t* bytes, size_t size)
{
    std::string result;
    for (size_t index = 0; index < size; ++index)
    {
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02x", bytes[index]);
        result += pair;
    }
    return result;
}
std::vector<uint8_t> unhex(const std::string& input)
{
    assert(input.size() % 2 == 0);
    std::vector<uint8_t> result;
    for (size_t index = 0; index < input.size(); index += 2) result.push_back(std::stoul(input.substr(index, 2), nullptr, 16));
    return result;
}
void stateChecks()
{
    using State = r::NetworkStampJobState;
    using Kind = r::NetworkStampJobKind;
    r::NetworkStampJobs jobs;
    r::NetworkStampJobBinding binding;
    binding.identity_generation = 1;
    binding.owner_generation = 2;
    uint8_t material[90]{};
    Crypto crypto;
    unsigned checks = 0;
    const auto check = [&](bool value)
    { ++checks; assert(value); };
    check(jobs.state({}, 0) == State::Invalid);
    check(!jobs.ensure(Kind::Announce, nullptr, 90, 0, binding, 0).generation);
    check(!jobs.ensure(Kind::Announce, material, 89, 0, binding, 0).generation);
    check(!jobs.ensure(Kind::PathRequest, material, 32, 0, binding, 0, 0).generation);
    check(!jobs.ensure(Kind::LinkRequest, material, 48, r::kNetworkLinkMaximumCostFp + 1, binding, 0).generation);
    check(!jobs.ensure(Kind::Announce, material, 90, 0, binding, 0, 0x80000000U).generation);
    auto first = jobs.ensure(Kind::Announce, material, 90, 0, binding, 0, 0);
    auto same = jobs.ensure(Kind::Announce, material, 90, 0, binding, 100, 0);
    check(first.slot == same.slot && first.generation == same.generation && jobs.occupied() == 1);
    r::NetworkStampJobResult result;
    check(!jobs.copyReady(first, binding, 0, result));
    auto poll = jobs.poll(0, randomBytes, keyPair, &crypto);
    check(poll.detached_attempts == 1 && poll.curve_attempts == 0 && jobs.state(first, 1) == State::Ready);
    check(jobs.copyReady(first, binding, 1, result) && result.attempts == 1);
    ++binding.owner_generation;
    check(!jobs.copyReady(first, binding, 1, result));
    check(result.encryption_private[0] == 0);
    --binding.owner_generation;
    ++binding.policy_generation;
    check(!jobs.copyReady(first, binding, 1, result));
    --binding.policy_generation;
    ++binding.identity_generation;
    check(!jobs.copyReady(first, binding, 1, result));
    --binding.identity_generation;
    check(jobs.release(first) && !jobs.release(first));
    auto reused = jobs.ensure(Kind::Announce, material, 90, 0, binding, 0, 0);
    check(reused.slot == first.slot && reused.generation != first.generation && jobs.state(first, 0) == State::Invalid);
    check(!jobs.release(first) && jobs.state(reused, 0) == State::Pending);
    auto link = jobs.ensure(Kind::LinkRequest, material, 48, r::kNetworkLinkMaximumCostFp, binding, 0);
    auto path = jobs.ensure(Kind::PathRequest, material, 32, r::kNetworkStampMaximumCostFp, binding, 0);
    ++binding.owner_generation;
    auto fourth = jobs.ensure(Kind::Announce, material, 90, r::kNetworkStampMaximumCostFp, binding, 0);
    check(jobs.occupied() == 4);
    ++binding.owner_generation;
    check(!jobs.ensure(Kind::Announce, material, 90, 0, binding, 0).generation);
    poll = jobs.poll(0, randomBytes, keyPair, &crypto);
    check(poll.detached_attempts == 32 && poll.curve_attempts == 1);
    check(jobs.state(path, 14999) == State::Pending && jobs.state(link, 14999) == State::Pending);
    check(jobs.state(path, 15000) == State::Expired && jobs.state(link, 15000) == State::Expired);
    check(jobs.occupied() == 4); // Expiry cannot silently steal an owner's slot.
    jobs.clear();
    check(jobs.occupied() == 0 && jobs.state(fourth, 0) == State::Invalid);
    const uint32_t start = UINT32_MAX - 9;
    auto wrapping = jobs.ensure(Kind::PathRequest, material, 32, 0, binding, start, 15);
    check(jobs.state(wrapping, 4) == State::Pending && jobs.state(wrapping, 5) == State::Expired);
    jobs.clear();
    auto failed = jobs.ensure(Kind::LinkRequest, material, 48, 0, binding, 0);
    crypto.fail = true;
    jobs.poll(0, randomBytes, keyPair, &crypto);
    check(jobs.state(failed, 0) == State::Failed && !jobs.copyReady(failed, binding, 0, result));
    jobs.clear();
    crypto.fail = false;
    crypto.clock = 0;
    crypto.clock_step = 3;
    auto timed = jobs.ensure(Kind::PathRequest, material, 32, r::kNetworkStampMaximumCostFp, binding, 0);
    poll = jobs.poll(0, randomBytes, keyPair, &crypto, monotonic, &crypto);
    check(poll.detached_attempts == 1 && crypto.clock == 3 && jobs.state(timed, 3) == State::Pending);
    jobs.clear();
    crypto.clock = 14999;
    crypto.clock_step = 2;
    auto crossed = jobs.ensure(Kind::LinkRequest, material, 48, 0, binding, 0);
    jobs.poll(14999, randomBytes, keyPair, &crypto, monotonic, &crypto);
    check(jobs.state(crossed, 15001) == State::Expired && !jobs.copyReady(crossed, binding, 15001, result));
    jobs.clear();
    crypto.clock_step = 0;
    auto ready = jobs.ensure(Kind::LinkRequest, material, 48, 0, binding, 0);
    jobs.poll(0, randomBytes, keyPair, &crypto);
    check(jobs.copyReady(ready, binding, 0, result) && jobs.state(ready, 14999) == State::Ready);
    check(jobs.state(ready, 15000) == State::Expired && !jobs.copyReady(ready, binding, 15000, result));
    uint8_t extension[18], stamp[14], payload[64], frame[83], destination[16]{1}, transport[16]{}, tag[16]{2};
    for (unsigned index = 0; index < sizeof(stamp); ++index) stamp[index] = index + 1;
    for (auto cost : {0U, 384U, 4045U, 25600U})
    {
        check(r::writeNetworkAnnounceExtension(stamp, static_cast<uint16_t>(cost), 0xff, extension, sizeof(extension)));
        check(extension[0] == 0xc1 && extension[1] == 0xff && extension[16] == uint8_t(cost) && extension[17] == uint8_t(cost >> 8));
        check(std::memcmp(extension + 2, stamp, sizeof(stamp)) == 0);
    }
    std::memcpy(extension, stamp, sizeof(stamp));
    check(r::writeNetworkAnnounceExtension(extension, 384, 0, extension, sizeof(extension)));
    check(std::memcmp(extension + 2, stamp, sizeof(stamp)) == 0);
    check(!r::writeNetworkAnnounceExtension(stamp, 25601, 0, extension, sizeof(extension)));
    check(!r::writeNetworkAnnounceExtension(stamp, 0, 0, extension, sizeof(extension) - 1));
    check(!r::writeNetworkAnnounceExtension(nullptr, 0, 0, extension, sizeof(extension)));
    size_t size = sizeof(frame);
    check(r::buildNetworkPathRequest(destination, transport, tag, stamp, 0xff, payload, sizeof(payload), frame, &size));
    check(size == sizeof(frame));
    r::ParsedPacket parsed;
    r::NetworkPathRequestView view;
    check(r::parsePacket(frame, size, &parsed) && parsed.destination_type == r::DestinationType::Plain && parsed.payload_len == 64);
    check(r::parseNetworkPathRequest(parsed.payload, parsed.payload_len, view) && view.extension[0] == 0xc1 && view.extension[1] == 0xff);
    check(std::memcmp(view.destination, destination, 16) == 0 && std::memcmp(view.tag, tag, 16) == 0 &&
          std::memcmp(view.extension + 2, stamp, 14) == 0);
    size = sizeof(frame) - 1;
    check(!r::buildNetworkPathRequest(destination, transport, tag, stamp, 0, payload, sizeof(payload), frame, &size) && size == 0);
    size = sizeof(frame);
    check(!r::buildNetworkPathRequest(destination, transport, tag, stamp, 0, payload, sizeof(payload) - 1, frame, &size) && size == 0);
    size = sizeof(frame);
    check(!r::buildNetworkPathRequest(destination, nullptr, tag, stamp, 0, payload, sizeof(payload), frame, &size));
    size = 67;
    check(r::buildNetworkPathRequest(destination, transport, tag, nullptr, 0, payload, 48, frame, &size) && size == 67);
    check(r::parsePacket(frame, size, &parsed) && parsed.payload_len == 48);
    check(r::parseNetworkPathRequest(parsed.payload, parsed.payload_len, view) && !view.extension);
    std::memset(destination, 0, sizeof(destination));
    size = sizeof(frame);
    check(!r::buildNetworkPathRequest(destination, transport, tag, stamp, 0, payload, sizeof(payload), frame, &size));
    std::printf("{\"kind\":\"state\",\"checks\":%u,\"job_storage_bytes\":%zu}\n", checks, sizeof(jobs));
}
} // namespace
int main()
{
    stateChecks();
    std::string kind, material_hex;
    unsigned cost;
    while (std::cin >> kind >> material_hex >> cost)
    {
        assert(cost <= UINT16_MAX);
        const auto material = unhex(material_hex);
        const auto type = kind == "announce" ? r::NetworkStampJobKind::Announce : kind == "path" ? r::NetworkStampJobKind::PathRequest
                                                                                                 : r::NetworkStampJobKind::LinkRequest;
        r::NetworkStampJobs jobs;
        r::NetworkStampJobBinding binding;
        auto handle = jobs.ensure(type, material.data(), material.size(), static_cast<uint16_t>(cost), binding, 0);
        assert(handle.generation);
        Crypto crypto;
        unsigned polls = 0;
        while (jobs.state(handle, 0) == r::NetworkStampJobState::Pending && ++polls < 100000)
        {
            const auto result = jobs.poll(0, randomBytes, keyPair, &crypto);
            assert(result.detached_attempts <= 32 && result.curve_attempts <= 1);
        }
        r::NetworkStampJobResult result;
        assert(jobs.copyReady(handle, binding, 0, result));
        uint8_t wire[96]{}, payload[64]{}, transport[16]{};
        size_t wire_size = sizeof(wire);
        if (type == r::NetworkStampJobKind::Announce)
        {
            assert(r::writeNetworkAnnounceExtension(result.stamp, 384, 0, wire, sizeof(wire)));
            wire_size = r::kNetworkAnnounceExtensionSize;
        }
        else if (type == r::NetworkStampJobKind::PathRequest)
        {
            assert(r::buildNetworkPathRequest(material.data(), transport, material.data() + 16, result.stamp, 0,
                                              payload, sizeof(payload), wire, &wire_size));
        }
        else
        {
            uint8_t request[67];
            std::memcpy(request, result.encryption_public, 32);
            std::memcpy(request + 32, material.data() + 16, 32);
            r::buildLinkSignalling(500, request + 64);
            assert(r::buildHeader1Packet(r::PacketType::LinkRequest, r::DestinationType::Single, r::PacketContext::None,
                                         false, material.data(), request, sizeof(request), wire, &wire_size));
        }
        std::printf("{\"kind\":\"%s\",\"material\":\"%s\",\"cost_fp\":%u,\"stamp\":\"%s\",\"private_key\":\"%s\",\"value_fp\":%u,\"attempts\":%u,\"polls\":%u,\"wire\":\"%s\"}\n",
                    kind.c_str(), material_hex.c_str(), cost,
                    hex(type == r::NetworkStampJobKind::LinkRequest ? result.encryption_public : result.stamp, type == r::NetworkStampJobKind::LinkRequest ? 32 : 14).c_str(),
                    type == r::NetworkStampJobKind::LinkRequest ? hex(result.encryption_private, 32).c_str() : "", result.value_fp, result.attempts, polls, hex(wire, wire_size).c_str());
    }
}
