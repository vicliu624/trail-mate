#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/linux_network_stamp_crypto.h"
#include "chat/linux_reticulum_calls.h"
#include "platform/ui/reticulum_call_runtime.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <unistd.h>

namespace r = chat::reticulum;
namespace native = trailmate::linux_app;
namespace call = platform::ui::reticulum_call;
static unsigned checks = 0, exclusive = 0;
static uint32_t now_ms = 100;
static void check(bool value)
{
    ++checks;
    if (!value) std::fprintf(stderr, "failed check %u\n", checks);
    assert(value);
}
static void checkLine(bool value, unsigned line)
{
    if (!value) std::fprintf(stderr, "line %u\n", line);
    check(value);
}
#define check(value) checkLine((value), __LINE__)
namespace sys
{
uint32_t millis_now() { return now_ms; }
uint32_t epoch_seconds_now() { return 1794441600; }
} // namespace sys
struct Blob final : chat::IMeshPeerDirectoryBlobStore
{
    chat::MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>&) override { return chat::MeshPeerDirectoryBlobLoadResult::Missing; }
    bool saveBlob(const uint8_t*, size_t) override { return true; }
    void clearBlob() override {}
};
struct Frames
{
    std::vector<std::vector<uint8_t>> values;
    static bool send(void* context, const uint8_t* data, size_t size)
    {
        static_cast<Frames*>(context)->values.emplace_back(data, data + size);
        return true;
    }
};
int main()
{
    const auto directory = std::filesystem::temp_directory_path() / ("trailmate-b-links-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    {
        platform::linux_runtime::LinuxReticulumIdentity identity(directory / "local.db"), remote(directory / "remote.db");
        check(identity.begin() && remote.begin());
        r::NetworkStampEgress owner;
        r::NetworkStampJobBinding binding;
        binding.identity_generation = identity.generation();
        binding.owner_generation = binding.policy_generation = 1;
        std::memcpy(binding.owner, identity.identityHash().data(), 16);
        owner.bind(binding);
        r::NetworkStampConfig config;
        config.always_stamp_link_requests = true;
        config.link_request_cost_fp = 384;
        native::LinuxReticulumLinks links(identity);
        links.bindNetworkStampEgress(owner, config);
        Frames frames;
        chat::lxmf::runtime::ResourcePayloadBuffer envelope;
        uint8_t message_hash[32];
        check(links.buildTextEnvelope(remote.destinationHash().data(), "same signed envelope", 1794441600, envelope, message_hash));
        const auto* allocation = envelope.data();
        const auto capacity = envelope.capacity();
        check(links.queuePreparedEnvelope(remote.destinationHash().data(), remote.publicKey().data(), envelope, message_hash, 17, now_ms, Frames::send, &frames) == native::LinuxReticulumLinks::QueueResult::Preparing);
        check(envelope.data() == allocation && envelope.capacity() == capacity && !envelope.empty() && frames.values.empty() && !links.hasOpenDestination(remote.destinationHash().data()));
        for (unsigned i = 0; i < 2000 && owner.linkState(now_ms) == r::NetworkEgressState::Pending; ++i)
            owner.poll(now_ms, native::networkStampRandom, native::networkStampCurve, nullptr);
        check(owner.linkState(now_ms) == r::NetworkEgressState::Ready);
        check(links.queuePreparedEnvelope(remote.destinationHash().data(), remote.publicKey().data(), envelope, message_hash, 17, now_ms, Frames::send, &frames, 2, binding.owner) == native::LinuxReticulumLinks::QueueResult::Queued);
        check(envelope.empty() && frames.values.size() == 1 && links.hasOpenDestination(remote.destinationHash().data()));
        r::ParsedPacket packet;
        check(r::parsePacket(frames.values.back().data(), frames.values.back().size(), &packet));
        check(packet.packet_type == r::PacketType::LinkRequest && packet.header_type == 1 && packet.payload_len == 67);
        r::NetworkStampPolicy policy;
        policy.enforce_link_requests = true;
        policy.link_request_cost_fp = 384;
        uint8_t scratch[90], id[16];
        check(!r::verifyLinkRequestNetworkStamp(packet.destination_hash, packet.payload, packet.payload_len, policy, scratch, sizeof(scratch)));
        check(r::computeLinkRequestId(frames.values.back().data(), frames.values.back().size(), id) && links.hasLink(id));
        links.reset();
        frames.values.clear();
        uint8_t pn[16], name[10];
        r::computeNameHash("lxmf", "propagation", name);
        r::computeDestinationHash(name, remote.identityHash().data(), pn);
        check(links.openPropagation(pn, remote.publicKey().data(), now_ms, Frames::send, &frames) == native::LinuxReticulumLinks::OpenResult::Preparing);
        links.closePropagation(pn, now_ms, Frames::send, &frames);
        check(owner.occupied() == 0 && !owner.linkPendingFor(pn) && frames.values.empty());

#if !defined(TRAIL_MATE_RNS_SOURCE_ONLY)
        Blob blob;
        chat::MeshPeerDirectoryCore peers(blob);
        check(peers.begin().succeeded());
        const auto target = chat::makeReticulumPeerIdentity(remote.destinationHash().data(), remote.identityHash().data());
        chat::MeshPeerRecord record;
        record.identity = chat::makeMeshPeerReticulumIdentity(target);
        record.valid = true;
        record.reticulum.identity = target;
        record.reticulum.has_public_keys = true;
        std::memcpy(record.reticulum.enc_pub, remote.publicKey().data(), 32);
        std::memcpy(record.reticulum.sig_pub, remote.publicKey().data() + 32, 32);
        check(peers.record(record).succeeded());
        call::set_media_hooks({[]
                               { return true; },
                               nullptr, nullptr, nullptr, nullptr});
        call::RealtimeHooks hooks;
        hooks.begin_exclusive = [](const uint8_t*)
        { ++exclusive; return true; };
        call::set_realtime_hooks(hooks);
        native::LinuxReticulumCalls calls(links, peers);
        calls.tick(now_ms, true, Frames::send, &frames);
        native::LinuxReticulumCalls::Route route;
        route.waiting_for_path = true;
        uint8_t real_id[16];
        std::memset(real_id, 0x55, 16);
        check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok);
        const auto pending = call::snapshot();
        check(pending.preparing && std::all_of(std::begin(pending.link_id), std::end(pending.link_id), [](uint8_t byte)
                                               { return byte == 0; }));
        check(exclusive == 0 && owner.occupied() == 0 && frames.values.empty());
        check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok && call::snapshot().updated_ms == pending.updated_ms);
        route.waiting_for_path = false;
        check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok && calls.preparing() && frames.values.empty());
        for (unsigned i = 0; i < 2000 && calls.preparing(); ++i)
        {
            owner.poll(now_ms, native::networkStampRandom, native::networkStampCurve, nullptr);
            check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok);
        }
        const auto ready = call::snapshot();
        check(!ready.preparing && ready.state == call::State::Outgoing && exclusive == 1 && frames.values.size() == 1);
        check(r::computeLinkRequestId(frames.values.back().data(), frames.values.back().size(), id) && !std::memcmp(real_id, id, 16) && !std::memcmp(ready.link_id, id, 16));
        calls.reset(now_ms, Frames::send, &frames);
        links.reset();
        call::hangup();
        call::notify_link_closed(id);
        call::service_ui_runtime();
        frames.values.clear();
        calls.tick(now_ms, true, Frames::send, &frames);
        route.waiting_for_path = true;
        check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok);
        calls.cancelPreparation();
        check(!calls.preparing() && !call::snapshot().preparing && owner.occupied() == 0 && frames.values.empty());
        check(calls.dial(target, route, now_ms, Frames::send, &frames, real_id).ok);
        calls.tick(now_ms, false, Frames::send, &frames);
        check(!call::snapshot().preparing && call::snapshot().state == call::State::Failed && frames.values.empty() && owner.occupied() == 0);
#endif
    }
    std::filesystem::remove_all(directory);
    std::printf("{\"linux_actual_links_calls_checks\":%u}\n", checks);
}
