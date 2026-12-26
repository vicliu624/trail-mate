#include "chat/linux_network_stamp_crypto.h"
#include "chat/linux_reticulum_announce.h"
#include "chat/linux_reticulum_radio_announce.h"
#include "platform/ui/settings_store.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

namespace r = chat::reticulum;
namespace linux_chat = trailmate::linux_app;
static unsigned checks = 0, clock_writes = 0;
static uint32_t now_ms = 100;
static void check(bool value)
{
    ++checks;
    assert(value);
}
static std::map<std::string, std::vector<uint8_t>> records;
namespace sys
{
uint32_t millis_now() { return now_ms; }
uint32_t epoch_seconds_now() { return 0; }
} // namespace sys
namespace platform::ui::settings_store
{
BlobReadResult read_blob_into(const char* ns, const char* key, void* output, size_t capacity, size_t* length)
{
    *length = 0;
    const auto found = records.find(std::string(ns) + "/" + key);
    if (found == records.end()) return BlobReadResult::Missing;
    if (found->second.size() > capacity) return BlobReadResult::Invalid;
    std::memcpy(output, found->second.data(), found->second.size());
    *length = found->second.size();
    return BlobReadResult::Ok;
}
bool put_blob(const char* ns, const char* key, const void* value, size_t size)
{
    records[std::string(ns) + "/" + key] = std::vector<uint8_t>(static_cast<const uint8_t*>(value), static_cast<const uint8_t*>(value) + size);
    if (!std::strcmp(ns, "rt_annclock")) ++clock_writes;
    return true;
}
} // namespace platform::ui::settings_store
static std::string hex(const uint8_t* data, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(size * 2);
    for (size_t i = 0; i < size; ++i)
    {
        text += digits[data[i] >> 4];
        text += digits[data[i] & 15];
    }
    return text;
}
struct Frames
{
    unsigned attempts = 0;
    bool succeeds = false;
    std::vector<uint8_t> last;
    static bool send(void* context, const uint8_t* bytes, size_t size)
    {
        auto& self = *static_cast<Frames*>(context);
        ++self.attempts;
        self.last.assign(bytes, bytes + size);
        return self.succeeds;
    }
};
static std::vector<uint8_t> pathFrame(r::NetworkStampEgress& requester, const uint8_t destination[16], bool stamped)
{
    check(requester.requestPath(destination, 0, stamped, 576, now_ms, linux_chat::networkStampRandom, nullptr) == r::NetworkEgressState::Pending);
    const uint8_t* proof = nullptr;
    for (unsigned i = 0; i < 2000 && requester.pathReady(0, now_ms, proof) == r::NetworkEgressState::Pending; ++i)
        requester.poll(now_ms, linux_chat::networkStampRandom, linux_chat::networkStampCurve, nullptr);
    check(requester.pathReady(0, now_ms, proof) == r::NetworkEgressState::Ready);
    uint8_t payload[64];
    std::vector<uint8_t> bytes(100);
    size_t size = bytes.size();
    const auto& request = requester.path(0);
    check(r::buildNetworkPathRequest(destination, requester.binding().owner, request.tag, proof, 0, payload, sizeof(payload), bytes.data(), &size));
    bytes.resize(size);
    requester.releasePath(0);
    return bytes;
}
static void radioControls(platform::linux_runtime::LinuxReticulumIdentity& identity)
{
    r::NetworkStampEgress owner, requester;
    r::NetworkStampJobBinding binding;
    binding.identity_generation = identity.generation();
    binding.policy_generation = binding.owner_generation = 1;
    std::memcpy(binding.owner, identity.identityHash().data(), 16);
    owner.bind(binding);
    binding.owner[0] ^= 1;
    requester.bind(binding);
    r::NetworkStampConfig config;
    config.stamp_destinations = true;
    config.destination_value_fp = 576;
    r::NetworkStampIngress ingress;
    r::NetworkStampIngressOptions options;
    options.policy.enforce_path_requests = true;
    options.policy.path_request_cost_fp = 576;
    check(ingress.configure(options) && ingress.bind(identity.identityHash().data(), identity.generation()));
    linux_chat::LinuxReticulumRadioAnnounce radio(identity);
    radio.bindNetworkStampIngress(ingress);
    radio.bindNetworkStampEgress(owner, config);
    radio.configure(true, "radio actual", now_ms);
    Frames frames;
    const auto ordinary = pathFrame(requester, identity.destinationHash().data(), false);
    check(radio.receive(ordinary.data(), ordinary.size(), now_ms, 0, Frames::send, &frames) && frames.attempts == 0);
    const auto request = pathFrame(requester, identity.destinationHash().data(), true);
    r::ParsedPacket packet;
    r::NetworkPathRequestView view;
    check(r::parsePacket(request.data(), request.size(), &packet) && !ingress.verifyPathRequest(packet, view));
    const auto writes = clock_writes;
    check(radio.receive(request.data(), request.size(), now_ms, 0, Frames::send, &frames) && frames.attempts == 0 && clock_writes == writes);
    check(ingress.probePathRequest(view, now_ms) == r::NetworkPathAdmission::Accepted);
    for (unsigned i = 0; i < 2000 && !frames.attempts; ++i)
    {
        owner.poll(now_ms, linux_chat::networkStampRandom, linux_chat::networkStampCurve, nullptr);
        check(radio.receive(request.data(), request.size(), now_ms, 0, Frames::send, &frames));
    }
    check(frames.attempts == 1 && clock_writes == writes + 1);
    check(ingress.probePathRequest(view, now_ms) == r::NetworkPathAdmission::Duplicate);
    check(radio.receive(request.data(), request.size(), now_ms, 0, Frames::send, &frames) && frames.attempts == 1);
    const auto next = pathFrame(requester, identity.destinationHash().data(), true);
    check(r::parsePacket(next.data(), next.size(), &packet) && !ingress.verifyPathRequest(packet, view));
    check(radio.receive(next.data(), next.size(), now_ms, 0, Frames::send, &frames) && frames.attempts == 1);
    check(ingress.probePathRequest(view, now_ms) == r::NetworkPathAdmission::Accepted);
    now_ms += 1000;
    frames.succeeds = true;
    check(radio.receive(next.data(), next.size(), now_ms, 0, Frames::send, &frames) && frames.attempts == 2);
    check(ingress.probePathRequest(view, now_ms) == r::NetworkPathAdmission::Duplicate);
}
int main(int argc, char** argv)
{
    const auto directory = std::filesystem::temp_directory_path() / ("trailmate-b-announce-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    {
        platform::linux_runtime::LinuxReticulumIdentity identity(directory / "identity.db");
        check(identity.begin());
        r::NetworkStampEgress owner;
        r::NetworkStampJobBinding binding;
        binding.identity_generation = identity.generation();
        binding.policy_generation = binding.owner_generation = 1;
        std::memcpy(binding.owner, identity.identityHash().data(), 16);
        owner.bind(binding);
        r::NetworkStampConfig config;
        config.stamp_destinations = true;
        config.destination_value_fp = 576;
        config.link_request_cost_fp = 384;
        linux_chat::LinuxReticulumAnnounce announce(identity);
        announce.bindNetworkStampEgress(owner, config);
        check(identity.hasFreshAnnouncePermit(0));
        check(!announce.build(linux_chat::LinuxReticulumAnnounce::Aspect::Delivery, "Actual emitter", 0));
        check(announce.networkPending() && clock_writes == 0 && identity.hasFreshAnnouncePermit(0));
        bool ready = false;
        for (unsigned i = 0; i < 1000; ++i)
        {
            owner.poll(now_ms, linux_chat::networkStampRandom, linux_chat::networkStampCurve, nullptr);
            if (announce.build(linux_chat::LinuxReticulumAnnounce::Aspect::Delivery, "Actual emitter", 0))
            {
                ready = true;
                break;
            }
            check(announce.networkPending() && clock_writes == 0 && identity.hasFreshAnnouncePermit(0));
        }
        check(ready && clock_writes == 1 && !identity.hasFreshAnnouncePermit(0));
        r::ParsedPacket packet;
        r::ParsedAnnounce parsed;
        check(r::parsePacket(announce.data(), announce.size(), &packet) && r::parseAnnounce(packet, &parsed));
        r::NetworkStampPolicy policy;
        policy.destination_cost_fp = 576;
        policy.enforce_announces = true;
        r::NetworkStampObservation observation;
        uint8_t scratch[500];
        check(!r::verifyAnnounceNetworkStamp(packet, parsed, policy, observation, scratch, sizeof(scratch)));
        check(observation.status == r::NetworkStampStatus::Valid && observation.application_size == std::strlen("Actual emitter") &&
              !std::memcmp(observation.application_data, "Actual emitter", observation.application_size) && observation.network_link_cost_fp == 384);
        std::memcpy(scratch, packet.destination_hash, 16);
        std::memcpy(scratch + 16, packet.payload, 84);
        std::memcpy(scratch + 100, parsed.app_data, parsed.app_data_len);
        check(platform::linux_runtime::LinuxReticulumIdentity::verify(parsed.public_key + 32, scratch, 100 + parsed.app_data_len, parsed.signature));
        scratch[100 + parsed.app_data_len - 1] ^= 1;
        check(!platform::linux_runtime::LinuxReticulumIdentity::verify(parsed.public_key + 32, scratch, 100 + parsed.app_data_len, parsed.signature));
        if (argc == 2)
        {
            std::ofstream output(argv[1]);
            output << "{\"announce\":\"" << hex(announce.data(), announce.size()) << "\",\"required_fp\":576,\"link_cost_fp\":384,\"application\":\""
                   << hex(reinterpret_cast<const uint8_t*>("Actual emitter"), std::strlen("Actual emitter")) << "\"}";
            check(bool(output));
        }
        const auto before = clock_writes;
        check(announce.build(linux_chat::LinuxReticulumAnnounce::Aspect::Delivery, "Actual emitter", 0));
        check(clock_writes == before + 1 && !announce.networkPending());
        config.stamp_destinations = false;
        check(announce.build(linux_chat::LinuxReticulumAnnounce::Aspect::Delivery, "Actual emitter", 0));
        check(r::parsePacket(announce.data(), announce.size(), &packet) && r::parseAnnounce(packet, &parsed));
        check(parsed.app_data_len == std::strlen("Actual emitter"));
        radioControls(identity);
    }
    std::filesystem::remove_all(directory);
    std::printf("{\"checks\":%u,\"actual_announce_emitter\":true,\"clock_storage_port\":true}\n", checks);
}
