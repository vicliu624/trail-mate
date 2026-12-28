#include "platform/ui/settings_store.h"
#include <cassert>
#include <map>
#include <fstream>
#include <nvs.h>

static unsigned checks = 0, clock_writes = 0, exclusive_begins = 0, exclusive_ends = 0;
static void check(bool value) { ++checks; if (!value) { std::cerr << "failed check " << checks << '\n'; std::abort(); } }
static void checkLine(bool value, unsigned line) { if (!value) std::cerr << "line " << line << '\n'; check(value); }
#define check(value) checkLine((value), __LINE__)
static std::map<std::string, std::vector<uint8_t>> settings;
static std::map<std::string, std::vector<uint8_t>> emitted;
static uint32_t fixture_epoch = 1794441600;
namespace sys
{
uint32_t millis_now() { return clock_ms; }
uint32_t epoch_seconds_now() { return fixture_epoch; }
}
namespace platform::ui::settings_store
{
BlobReadResult read_blob_into(const char* ns, const char* key, void* out, size_t capacity, size_t* size)
{
    *size = 0;
    const auto found = settings.find(std::string(ns) + "/" + key);
    if (found == settings.end()) return BlobReadResult::Missing;
    if (found->second.size() > capacity) return BlobReadResult::Invalid;
    std::memcpy(out, found->second.data(), found->second.size());
    *size = found->second.size();
    return BlobReadResult::Ok;
}
bool put_blob(const char* ns, const char* key, const void* data, size_t size)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    settings[std::string(ns) + "/" + key] = {bytes, bytes + size};
    if (!std::strcmp(ns, "rt_annclock")) ++clock_writes;
    return true;
}
}
namespace r = chat::reticulum;
namespace call = platform::ui::reticulum_call;
using Adapter = chat::lxmf::LxmfAdapter;
static auto& configuration()
{
    return const_cast<r::ReticulumNetworkConfig&>(platform::ui::reticulum_network_config::active());
}
static void bind(Adapter& adapter)
{
    configuration() = r::ReticulumNetworkConfig{};
    platform::ui::reticulum_network_config::fixture_status.valid = true;
    platform::ui::reticulum_network_config::fixture_status.generation = 1;
    r::NetworkStampJobBinding binding;
    binding.identity_generation = binding.policy_generation = binding.owner_generation = 1;
    std::memcpy(binding.owner, adapter.identity_.identityHash(), 16);
    adapter.network_stamp_egress_.bind(binding);
    auto& ingress = adapter.announce_ingestor_.networkStampIngress();
    ingress.bindPolicyGeneration(1);
    check(ingress.bind(adapter.identity_.identityHash(), 1));
    check(adapter.networkStampContextCurrent());
}
static auto& peer(Adapter& adapter, const chat::lxmf::LxmfIdentity& remote)
{
    auto& value = adapter.destination_registry_.upsertDestination(remote.destinationHash());
    std::memcpy(value.identity_hash, remote.identityHash(), 16);
    std::memcpy(value.enc_pub, remote.encryptionPublicKey(), 32);
    std::memcpy(value.sig_pub, remote.signingPublicKey(), 32);
    value.node_id = 42;
    std::strcpy(value.display_name, "remote");
    return value;
}
static auto& route(Adapter& adapter, const uint8_t* destination, uint8_t interface_id = 32)
{
    auto& value = adapter.path_manager_.upsertPath(destination, 96);
    value.updated_ms = clock_ms;
    value.last_seen_s = 1794441600;
    value.interface_id = interface_id;
    value.direct = true;
    value.hops = 1;
    return value;
}
static r::ParsedPacket parsed(const std::vector<uint8_t>& frame)
{
    r::ParsedPacket packet;
    check(r::parsePacket(frame.data(), frame.size(), &packet));
    return packet;
}
#include "lifecycle_ports.inc"
#include "f02_sender_cases.inc"
static int ifacMtuControls()
{
    namespace state = chat::lxmf::runtime;
    const auto receivedProof = [](const std::vector<uint8_t>& wire)
    {
        auto packet = parsed(wire);
        check(packet.hops == 0);
        // The real handleRawPacket increments parsed ingress hop metadata
        // before dispatching a proof; the signed/raw wire remains unchanged.
        ++packet.hops;
        return packet;
    };
    struct Scenario { uint16_t capacity, negotiated; };
    for (const auto scenario : {Scenario{500, 500}, Scenario{444, 444}, Scenario{500, 444}})
    {
        const auto capacity = scenario.capacity;
        const auto negotiated = scenario.negotiated;
        Adapter adapter;
        bind(adapter);
        adapter.interfaces_.radio_capacity = capacity;
        chat::lxmf::LxmfIdentity remote;
        auto& destination = peer(adapter, remote);
        route(adapter, destination.destination_hash, 1);
        bool admitted = false;
        auto* session = adapter.ensureOutboundLinkSession(destination, Adapter::LocalDestinationKind::Delivery, &admitted);
        for (unsigned turn = 0; turn < 2000 && !session; ++turn)
        {
            adapter.pumpNetworkStampEgress(adapter.fixture_budget);
            // This handshake-only control has no application payload for the
            // production worker pump to dispatch. Retry the real request API
            // after its asynchronous key preparation has progressed.
            session = adapter.ensureOutboundLinkSession(destination, Adapter::LocalDestinationKind::Delivery, &admitted);
        }
        check(session && adapter.interfaces_.frames.size() == 1);
        const auto request = parsed(adapter.interfaces_.frames.front());
        check(request.packet_type == r::PacketType::LinkRequest && request.payload_len == 67);
        uint8_t signalling[3];
        r::buildLinkSignalling(capacity, signalling);
        check(!std::memcmp(request.payload + 64, signalling, sizeof(signalling)));
        check(session->interface_id == 1 && session->mtu == capacity && session->mdu == r::linkPayloadMdu(capacity));
        // Re-preparation and resend must retain the actual radio-bound MTU.
        check(adapter.prepareLinkRequest(*session) && adapter.sendLinkRequest(*session));
        check(session->mtu == capacity && session->mdu == r::linkPayloadMdu(capacity));
        uint8_t ephemeral_public[32], ephemeral_private[32];
        Curve25519::dh1(ephemeral_public, ephemeral_private);
        const auto proofFor = [&](uint16_t offered)
        {
            uint8_t payload[99]{}, domain[83]{};
            std::memcpy(payload + 64, ephemeral_public, 32);
            r::buildLinkSignalling(offered, payload + 96);
            std::memcpy(domain, session->link_id, 16);
            std::memcpy(domain + 16, ephemeral_public, 32);
            std::memcpy(domain + 48, remote.signingPublicKey(), 32);
            std::memcpy(domain + 80, payload + 96, 3);
            check(remote.sign(domain, sizeof(domain), payload));
            std::vector<uint8_t> wire(500);
            size_t length = wire.size();
            check(r::buildHeader1Packet(r::PacketType::Proof, r::DestinationType::Link, r::PacketContext::LrProof,
                                       false, session->link_id, payload, sizeof(payload), wire.data(), &length));
            wire.resize(length);
            return wire;
        };
        if (capacity == 444)
        {
            const auto oversized = proofFor(500);
            const auto packet = receivedProof(oversized);
            const auto frames = adapter.interfaces_.frames.size();
            check(!adapter.handleLinkProofPacket(*session, oversized.data(), oversized.size(), packet));
            check(session->state == state::LinkState::Pending && session->mtu == 444 && adapter.interfaces_.frames.size() == frames);
        }
        const auto proof = proofFor(negotiated);
        const auto packet = receivedProof(proof);
        auto forged = proof;
        forged[static_cast<size_t>(packet.payload - proof.data())] ^= 1;
        const auto invalid = receivedProof(forged);
        check(!adapter.handleLinkProofPacket(*session, forged.data(), forged.size(), invalid));
        check(adapter.handleLinkProofPacket(*session, proof.data(), proof.size(), packet));
        check(session->state == state::LinkState::Active && session->mtu == negotiated && session->mdu == r::linkPayloadMdu(negotiated));
        std::array<uint8_t, 800> body{};
        uint32_t random = 89;
        for (auto& byte : body)
        {
            random = random * 1664525U + 1013904223U;
            byte = static_cast<uint8_t>(random >> 24);
        }
        // RNS Resource SDU is mtu-HEADER_MAXSIZE-IFAC_MIN_SIZE, distinct
        // from the encrypted Link MDU. These sizes distinguish their ceils.
        const size_t payload_size = negotiated == 444 ? 700 : 800;
        const auto part_capacity = state::resourcePartCapacity(negotiated);
        check(part_capacity == (negotiated == 444 ? 408 : 464));
        check(adapter.queueOutgoingResource(*session, body.data(), payload_size, 0, nullptr, 0, 0));
        check(session->outgoing_resources.size() == 1);
        const auto& resource = session->outgoing_resources.back();
        check(resource.part_count > 1 && resource.parts.front().size() == part_capacity);
        check(resource.part_count == (resource.transfer_size + part_capacity - 1) / part_capacity);
        check(resource.part_count != (resource.transfer_size + session->mdu - 1) / session->mdu);
        for (const auto& part : resource.parts) check(part.size() <= part_capacity);
        const auto advertisement = parsed(adapter.interfaces_.frames.back());
        check(advertisement.context == static_cast<uint8_t>(r::PacketContext::ResourceAdv));
        for (const auto& frame : adapter.interfaces_.frames) check(frame.size() <= negotiated);
        std::cout << "ESP IFAC MTU capacity=" << capacity << " session=" << session->mtu << " mdu=" << session->mdu
                  << " resource_part=" << resource.parts.front().size() << " parts=" << resource.part_count << '\n';
    }
    std::cout << "ESP actual IFAC MTU controls=" << checks << " public500/private444, signed proof bounds and actual Resource preparation passed\n";
    return 0;
}
int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--ifac-mtu") return ifacMtuControls();
    if (argc >= 2 && std::string(argv[1]) == "--f02") return f02SenderControls(argc == 3 ? argv[2] : nullptr);
    const bool source_only = argc >= 2 && std::string(argv[1]) == "--rns-source";
    const char* frame_output = source_only ? (argc == 3 ? argv[2] : nullptr) : (argc == 2 ? argv[1] : nullptr);
    call::set_media_hooks({[] { return true; }, nullptr, nullptr, nullptr, nullptr});
    call::RealtimeHooks hooks;
    hooks.begin_exclusive = [](const uint8_t*) { ++exclusive_begins; return true; };
    hooks.end = [](const uint8_t*) { ++exclusive_ends; };
    call::set_realtime_hooks(hooks);
    {
        Adapter adapter; bind(adapter);
        configuration().stamps.stamp_destinations = true;
        configuration().stamps.destination_value_fp = 576;
        configuration().stamps.link_request_cost_fp = 384;
        check(!adapter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None));
        check(adapter.network_announce_pending_ && !adapter.network_announce_attempted_ && adapter.interfaces_.frames.empty());
        check(clock_writes == 0 && adapter.identity_.fresh[0]);
        bool ready = false;
        for (unsigned i = 0; i < 2000; ++i)
        {
            adapter.pumpNetworkStampEgress(adapter.fixture_budget);
            if (adapter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None)) { ready = true; break; }
        }
        check(ready && adapter.interfaces_.frames.size() == 1 && !adapter.identity_.fresh[0] && clock_writes == 1);
        auto packet = parsed(adapter.interfaces_.frames.back());
        emitted["announce"] = adapter.interfaces_.frames.back();
        r::ParsedAnnounce announce;
        check(r::parseAnnounce(packet, &announce));
        r::NetworkStampPolicy policy; policy.enforce_announces = true; policy.destination_cost_fp = 576;
        r::NetworkStampObservation observation; uint8_t scratch[500];
        check(!r::verifyAnnounceNetworkStamp(packet, announce, policy, observation, scratch, sizeof(scratch)));
        check(observation.status == r::NetworkStampStatus::Valid && observation.network_link_cost_fp == 384);
        std::memcpy(scratch, packet.destination_hash, 16);
        std::memcpy(scratch + 16, packet.payload, 84);
        std::memcpy(scratch + 100, announce.app_data, announce.app_data_len);
        check(chat::lxmf::LxmfIdentity::verify(announce.public_key + 32, announce.signature, scratch, 100 + announce.app_data_len));
        scratch[100 + announce.app_data_len - 1] ^= 1;
        check(!chat::lxmf::LxmfIdentity::verify(announce.public_key + 32, announce.signature, scratch, 100 + announce.app_data_len));
        configuration().stamps.stamp_destinations = false;
        check(adapter.sendAnnounce(Adapter::LocalDestinationKind::Delivery, r::PacketContext::None));
        packet = parsed(adapter.interfaces_.frames.back());
        check(r::parseAnnounce(packet, &announce));
        policy.enforce_announces = false;
        check(!r::verifyAnnounceNetworkStamp(packet, announce, policy, observation, scratch, sizeof(scratch)));
        check(observation.status != r::NetworkStampStatus::Valid);
    }
    {
        Adapter adapter; bind(adapter);
        configuration().stamps.stamp_path_requests = true;
        configuration().stamps.path_request_value_fp = 576;
        uint8_t destination[16]; std::memset(destination, 0x71, 16);
        check(adapter.sendPathRequestForDestination(destination));
        const auto first = adapter.network_stamp_egress_.path(0);
        check(adapter.sendPathRequestForDestination(destination));
        check(!std::memcmp(first.tag, adapter.network_stamp_egress_.path(0).tag, 16));
        check(adapter.interfaces_.frames.empty() && !adapter.path_manager_.findPendingPathRequest(destination));
        for (unsigned i = 0; i < 2000 && adapter.interfaces_.frames.empty(); ++i) adapter.pumpNetworkStampEgress(adapter.fixture_budget);
        check(adapter.interfaces_.frames.size() == 1 && adapter.path_manager_.findPendingPathRequest(destination));
        auto packet = parsed(adapter.interfaces_.frames.back());
        emitted["path"] = adapter.interfaces_.frames.back();
        r::NetworkPathRequestView view;
        check(packet.payload_len == 64 && r::parseNetworkPathRequest(packet.payload, packet.payload_len, view));
        check(!std::memcmp(view.tag, first.tag, 16) && !std::memcmp(view.transport_id, adapter.identity_.identityHash(), 16));
        r::NetworkStampPolicy policy; policy.enforce_path_requests = true; policy.path_request_cost_fp = 576;
        uint8_t scratch[90]; check(!r::verifyPathRequestNetworkStamp(view, policy, scratch, sizeof(scratch)));
    }
    {
        Adapter adapter; bind(adapter);
        chat::lxmf::LxmfIdentity remote;
        auto& destination = peer(adapter, remote);
        configuration().stamps.always_stamp_link_requests = true;
        configuration().stamps.link_request_cost_fp = 384;
        auto& path = route(adapter, destination.destination_hash);
        bool admitted = false;
        check(!adapter.ensureOutboundLinkSession(destination, Adapter::LocalDestinationKind::Delivery, &admitted) && admitted);
        check(adapter.link_manager_.size() == 0 && adapter.interfaces_.frames.empty());
        chat::lxmf::runtime::ResourcePayloadBuffer payload(512, 0x5a);
        const auto* allocation = payload.data();
        check(adapter.queueNetworkLinkPayload(std::move(payload), 123));
        check(adapter.network_link_.deferred.payload.data() == allocation && payload.empty());
        for (unsigned i = 0; i < 2000 && adapter.interfaces_.frames.empty(); ++i) adapter.pumpNetworkStampEgress(adapter.fixture_budget);
        check(adapter.link_manager_.size() == 1 && adapter.interfaces_.frames.size() == 1 && !adapter.network_link_.live);
        auto packet = parsed(adapter.interfaces_.frames.back());
        emitted["link"] = adapter.interfaces_.frames.back();
        check(packet.packet_type == r::PacketType::LinkRequest && packet.payload_len == 67);
        r::NetworkStampPolicy policy; policy.enforce_link_requests = true; policy.link_request_cost_fp = 384;
        uint8_t verification[90];
        check(!r::verifyLinkRequestNetworkStamp(packet.destination_hash, packet.payload, packet.payload_len, policy, verification, sizeof(verification)));
        uint8_t real_id[16]; check(r::computeLinkRequestId(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size(), real_id));
        auto* session = adapter.link_manager_.findOpenSessionByDestination(destination.destination_hash, Adapter::LocalDestinationKind::Delivery);
        check(session && !std::memcmp(real_id, session->link_id, 16));
        unsigned buffers = 0;
        adapter.link_manager_.forEachDeferredPayload(*session, [&](const auto& deferred) { ++buffers; check(deferred.payload.data() == allocation && deferred.message_id == 123); });
        check(buffers == 1);
        path.direct = false; path.hops = 2; std::memset(path.next_hop_transport, 0x73, 16);
        check(adapter.sendLinkRequest(*session));
        packet = parsed(adapter.interfaces_.frames.back());
        emitted["link_routed"] = adapter.interfaces_.frames.back();
        check(packet.header_type == 1 && packet.payload_len == 67);
        check(r::computeLinkRequestId(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size(), real_id));
        check(!std::memcmp(real_id, session->link_id, 16));
        adapter.closeLinkSession(*session, chat::lxmf::runtime::LinkCloseReason::LocalClose);
        check(chat::lxmf::isZeroBytes(session->local_enc_priv, 32) && chat::lxmf::isZeroBytes(session->local_sig_priv, 64));
    }
    {
        Adapter adapter; bind(adapter);
        chat::lxmf::LxmfIdentity remote; auto& remote_peer = peer(adapter, remote);
        const auto destination = chat::makeReticulumPeerIdentity(remote.destinationHash(), remote.identityHash());
        if (source_only)
        {
            route(adapter, remote_peer.destination_hash);
            bool admitted = false;
            check(!adapter.ensureOutboundLinkSession(remote_peer, Adapter::LocalDestinationKind::Delivery, &admitted) && admitted);
        }
        else check(adapter.startReticulumAudioCall(destination).ok);
        r::NetworkLinkKeyView keys;
        check(adapter.prepareNetworkLinkKeys(adapter.network_link_.destination,
            source_only ? Adapter::LocalDestinationKind::Delivery : Adapter::LocalDestinationKind::CallAudio,
            source_only ? &remote_peer : nullptr, keys) == r::NetworkEgressState::Pending);
        adapter.network_stamp_egress_.poll(clock_ms,
            [](void*, uint8_t* out, size_t size) { chat::lxmf::fillRandomBytes(out, size); return true; },
            [](void*, uint8_t* pub, uint8_t* priv) { Curve25519::dh1(pub, priv); return true; }, nullptr);
        check(adapter.network_stamp_egress_.linkKeys(adapter.network_link_.destination, clock_ms, keys));
        const auto* private_bytes = keys.signing_private;
        check(!chat::lxmf::isZeroBytes(private_bytes, 64));
        configuration().stamps.stamp_path_requests = true;
        check(adapter.sendPathRequestForDestination(remote.destinationHash()));
        adapter.refreshNetworkStampWork();
        check(platform::ui::reticulum_network_work::service(clock_ms));
        adapter.retireNetworkPreparation();
        check(!adapter.network_link_.live && !call::snapshot().preparing && adapter.network_stamp_egress_.occupied() == 0);
        check(chat::lxmf::isZeroBytes(private_bytes, 64));
        check(!platform::ui::reticulum_network_work::service(clock_ms));
        check(adapter.interfaces_.frames.empty() && adapter.link_manager_.size() == 0);
    }
    {
        namespace work = platform::ui::reticulum_network_work;
        const int owner = 1, stranger = 2;
        check(!work::publish(&owner, clock_ms + 15001, clock_ms));
        check(work::publish(&owner, clock_ms + 15000, clock_ms));
        check(work::service(clock_ms));
        check(!work::publish(&stranger, clock_ms + 1000, clock_ms));
        work::cancel(&stranger);
        check(work::service(clock_ms));
        check(!work::service(clock_ms + 15000));
        check(work::publish(&stranger, clock_ms + 1000, clock_ms));
        work::cancel(&owner);
        check(work::service(clock_ms));
        work::cancel(&stranger);
        check(!work::service(clock_ms));
    }
    {
        Adapter adapter; bind(adapter);
        configuration().stamps.always_stamp_link_requests = true;
        configuration().stamps.link_request_cost_fp = 10240;
        chat::lxmf::LxmfIdentity remote;
        auto& destination = peer(adapter, remote);
        route(adapter, destination.destination_hash);
        bool admitted = false;
        check(!adapter.ensureOutboundLinkSession(destination, Adapter::LocalDestinationKind::Delivery, &admitted) && admitted);
        check(adapter.link_manager_.size() == 0 && adapter.interfaces_.frames.empty());
        clock_ms += 15001;
        adapter.pumpNetworkStampEgress(adapter.fixture_budget);
        check(!adapter.network_link_.live && adapter.link_manager_.size() == 0 && adapter.interfaces_.frames.empty());
    }
    if (!source_only)
    {
        Adapter adapter; bind(adapter);
        chat::lxmf::LxmfIdentity remote;
        peer(adapter, remote);
        const auto destination = chat::makeReticulumPeerIdentity(remote.destinationHash(), remote.identityHash());
        check(adapter.startReticulumAudioCall(destination).ok);
        auto first = call::snapshot();
        check(first.preparing && first.state == call::State::Outgoing && chat::lxmf::isZeroBytes(first.link_id, 16));
        check(!first.accepted && !first.link_active && !first.media_active && first.realtime_phase == call::RealtimePhase::Idle);
        check(exclusive_begins == 0 && adapter.link_manager_.size() == 0 && adapter.interfaces_.frames.empty());
        const auto token = adapter.network_link_.call;
        check(adapter.startReticulumAudioCall(destination).ok && adapter.network_link_.call.value == token.value && call::snapshot().updated_ms == first.updated_ms);
        route(adapter, adapter.network_link_.destination);
        for (unsigned i = 0; i < 2000 && adapter.interfaces_.frames.empty(); ++i) adapter.pumpNetworkStampEgress(adapter.fixture_budget);
        auto ready = call::snapshot();
        check(!ready.preparing && ready.state == call::State::Outgoing && exclusive_begins == 1);
        check(adapter.interfaces_.frames.size() == 1 && adapter.link_manager_.size() == 1);
        emitted["call_link"] = adapter.interfaces_.frames.back();
        uint8_t real_id[16]; check(r::computeLinkRequestId(adapter.interfaces_.frames.back().data(), adapter.interfaces_.frames.back().size(), real_id));
        check(!std::memcmp(real_id, ready.link_id, 16) && !std::memcmp(ready.peer_destination_hash, destination.destination_hash, 16));
        call::hangup(); call::notify_link_closed(real_id); call::service_ui_runtime();
    }
    if (!source_only)
    {
        Adapter adapter; bind(adapter);
        chat::lxmf::LxmfIdentity remote; peer(adapter, remote);
        const auto destination = chat::makeReticulumPeerIdentity(remote.destinationHash(), remote.identityHash());
        check(adapter.startReticulumAudioCall(destination).ok);
        const auto token = adapter.network_link_.call;
        call::hangup(); adapter.pumpNetworkLinkPreparation();
        check(!adapter.network_link_.live && !call::preparation_current(token) && adapter.interfaces_.frames.empty() && adapter.link_manager_.size() == 0);
        check(adapter.startReticulumAudioCall(destination).ok);
        platform::ui::reticulum_network_config::fixture_status.generation = 2;
        adapter.pumpNetworkLinkPreparation();
        check(!adapter.network_link_.live && !call::snapshot().preparing && adapter.interfaces_.frames.empty());
    }
    configurationSwitchControls();
    if (!source_only) lifecycleControls();
    if (frame_output)
    {
        std::ofstream output(frame_output);
        output << '{'; bool first = true;
        constexpr char digits[] = "0123456789abcdef";
        for (const auto& frame : emitted)
        {
            if (!first) output << ','; first = false;
            output << '"' << frame.first << "\":\"";
            for (uint8_t byte : frame.second) output << digits[byte >> 4] << digits[byte & 15];
            output << '"';
        }
        output << '}'; check(bool(output));
    }
    std::cout << "ESP actual B controls=" << checks << " owner=" << sizeof(r::NetworkStampEgress)
              << " continuation=" << sizeof(Adapter::NetworkLinkContinuation) << "\n";
}
