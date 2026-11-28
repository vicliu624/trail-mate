#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "guards.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

namespace chat::lxmf
{
#include "identity.inc"
}
namespace r = chat::reticulum;
namespace state = chat::lxmf::runtime;
using Identity = platform::linux_runtime::LinuxReticulumIdentity;
using Ingress = trailmate::linux_app::LinuxReticulumIngress;

static unsigned checks = 0;
static void check(bool condition)
{
    ++checks;
    assert(condition);
}
static std::vector<uint8_t> frame(r::PacketType type, r::DestinationType dest_type, const uint8_t* dest,
                                  const std::vector<uint8_t>& payload, r::PacketContext context = r::PacketContext::None)
{
    std::vector<uint8_t> raw(r::kReticulumMtu);
    size_t size = raw.size();
    assert(r::buildHeader1Packet(type, dest_type, context, false, dest, payload.data(), payload.size(), raw.data(), &size));
    raw.resize(size);
    return raw;
}
static r::ParsedPacket parsed(const std::vector<uint8_t>& raw)
{
    r::ParsedPacket packet;
    assert(r::parsePacket(raw.data(), raw.size(), &packet));
    return packet;
}
static r::NetworkStampIngressOptions policy(bool enforce = true, uint16_t cost = 0)
{
    r::NetworkStampIngressOptions options;
    options.policy.enforce_announces = options.policy.enforce_path_requests = options.policy.enforce_link_requests = enforce;
    options.policy.destination_cost_fp = options.policy.path_request_cost_fp = options.policy.link_request_cost_fp = cost;
    return options;
}
static std::vector<uint8_t> announce(Identity& identity, uint8_t nonce, const char* aspect, const std::vector<uint8_t>& application,
                                     int tail = 1, const char* application_name = "lxmf")
{
    uint8_t name[10], destination[16];
    r::computeNameHash(application_name, aspect, name);
    r::computeDestinationHash(name, identity.identityHash().data(), destination);
    std::vector<uint8_t> prefix(identity.publicKey().begin(), identity.publicKey().end());
    prefix.insert(prefix.end(), name, name + 10);
    prefix.insert(prefix.end(), 10, 0);
    prefix.back() = nonce;
    auto app = application;
    if (tail)
    {
        app.insert(app.end(), 18, 0);
        app[app.size() - 18] = 0xc1;
        app[app.size() - 17] = 0x7f;
        app.back() = tail == 2 ? 0x80 : 12;
        app[app.size() - 2] = 128;
    }
    std::vector<uint8_t> signed_data(destination, destination + 16);
    signed_data.insert(signed_data.end(), prefix.begin(), prefix.end());
    signed_data.insert(signed_data.end(), app.begin(), app.end());
    uint8_t signature[64];
    assert(identity.sign(signed_data.data(), signed_data.size(), signature));
    prefix.insert(prefix.end(), signature, signature + 64);
    prefix.insert(prefix.end(), app.begin(), app.end());
    return frame(r::PacketType::Announce, r::DestinationType::Single, destination, prefix);
}
static void transactions()
{
    r::NetworkStampState stamps;
    std::array<uint8_t, 16> destination{}, tag{};
    r::NetworkPathRequestView request{destination.data(), nullptr, tag.data(), nullptr};
    unsigned gates = 0;
    auto allow = [&]() noexcept
    { ++gates; return true; };
    auto deny = [&]() noexcept
    { ++gates; return false; };
    const uint32_t now = 0xfffffff0U;
    check(stamps.admitPathWhen(request, now, deny) == r::NetworkPathAdmission::Invalid && gates == 1);
    check(stamps.admitPathWhen(request, now, allow) == r::NetworkPathAdmission::Accepted && gates == 2);
    check(stamps.admitPathWhen(request, now + 1, allow) == r::NetworkPathAdmission::Duplicate && gates == 2);
    for (unsigned i = 1; i < 32; ++i)
    {
        tag[0] = i;
        check(stamps.admitPathWhen(request, now, allow) == r::NetworkPathAdmission::Accepted);
    }
    tag[0] = 32;
    check(stamps.admitPathWhen(request, now + 1, allow) == r::NetworkPathAdmission::Full && gates == 33);
    check(stamps.admitPathWhen(request, now + 60000U, allow) == r::NetworkPathAdmission::Accepted && gates == 34);
    check(stamps.admitPath(request, now + 60001U) == r::NetworkPathAdmission::Duplicate);
    stamps.clear();
    check(stamps.admitPath(request, 1) == r::NetworkPathAdmission::Accepted);
}
static void ingress(Identity& local, Identity& remote)
{
    Ingress receiver(local);
    chat::lxmf::runtime::AnnounceIngestor esp;
    chat::lxmf::LxmfIdentity esp_identity;
    state::DestinationRegistry peers;
    state::PathManager paths;
    state::AnnounceIngestOptions options;
    options.max_paths = 8;
    options.max_transport_hops = 16;
    options.path_ttl_ms = 1000000;
    options.now_ms = 100;
    options.now_s = 100;
    options.ingress_interface_id = 2;
    state::AnnounceIngestResult result;
    auto enforced = policy();
    receiver.networkStampIngress().configure(enforced);
    esp.networkStampIngress().configure(enforced);
    uint8_t app_bytes[64];
    size_t app_size = sizeof(app_bytes);
    assert(chat::lxmf::packPeerAnnounceAppData("Alice", true, 7, app_bytes, &app_size));
    const std::vector<uint8_t> app(app_bytes, app_bytes + app_size);
    auto receive_esp = [&](const std::vector<uint8_t>& raw)
    { return esp.ingest(raw.data(), raw.size(), parsed(raw), esp_identity, peers, paths, options, &result); };
    auto raw = announce(remote, 1, "delivery", app);
    auto bad = raw;
    bad.back() ^= 1;
    check(!receiver.receive(bad.data(), bad.size(), 99, 100));
    check(!receive_esp(bad) && !paths.findAnyPath(remote.destinationHash().data()) && peers.size() == 0);
    auto missing = announce(remote, 1, "delivery", app, 0);
    check(!receiver.receive(missing.data(), missing.size(), 99, 100));
    check(!receive_esp(missing) && !paths.findAnyPath(remote.destinationHash().data()));
    check(receiver.receive(raw.data(), raw.size(), 100, 100));
    check(receive_esp(raw) && result.status == state::AnnounceIngestResult::Status::Accepted);
    check(result.announce.app_data_len == app.size() + 18 && result.application.size == app.size());
    check(!std::memcmp(result.application.data, app.data(), app.size()));
    check(result.learned_peer && !std::strcmp(result.learned_peer->display_name, "Alice"));
    check(result.learned_peer->delivery_stamp_cost.q8 == 7 * 256 && result.learned_peer->delivery_stamp_cost.known());
    check(result.path->cached_announce_len == raw.size() && !std::memcmp(result.path->cached_announce, raw.data(), raw.size()));
    const auto* linux_peer = receiver.peer(remote.destinationHash().data());
    check(linux_peer && !std::strcmp(linux_peer->display_name, "Alice") && linux_peer->delivery_stamp_cost.q8 == 7 * 256);
    const auto* route = receiver.path(remote.destinationHash().data(), 101);
    check(route && route->cached_announce_len == raw.size() && !std::memcmp(route->cached_announce, raw.data(), raw.size()));
    r::ParsedAnnounce announce_view;
    assert(r::parseAnnounce(parsed(raw), &announce_view));
    uint8_t material[90], hash[32];
    std::memcpy(material, remote.destinationHash().data(), 16);
    std::memcpy(material + 16, remote.publicKey().data(), 64);
    std::memcpy(material + 80, announce_view.name_hash, 10);
    assert(r::fullHashJoined(material, 90, nullptr, 0, hash));
    r::NetworkDestinationCost cost;
    check(receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 101, cost) && cost.link_request_cost_fp == 12 * 256 + 128);
    check(!receiver.receive(raw.data(), raw.size(), 200, 100));
    check(!receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 600100, cost));
    raw = announce(remote, 2, "delivery", app, 2);
    check(!receive_esp(raw));
    check(!receiver.receive(raw.data(), raw.size(), 201, 100));
    auto relaxed = policy(false);
    esp.networkStampIngress().configure(relaxed);
    check(receive_esp(raw) && result.application.size == app.size() + 18);
    auto high = policy(true, 100 * 256);
    high.policy.link_request_cost_fp = 40 * 256;
    receiver.networkStampIngress().configure(high);
    raw = announce(remote, 3, "delivery", app);
    check(!receiver.receive(raw.data(), raw.size(), 202, 100));
    check(!receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 203, cost));
    receiver.networkStampIngress().configure(enforced);
    raw = announce(remote, 4, "delivery", app);
    check(receiver.receive(raw.data(), raw.size(), 204, 100));
    hash[0] ^= 1;
    check(!receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 205, cost));
    hash[0] ^= 1;
    receiver.networkStampIngress().bind(local.identityHash().data(), local.generation() + 1);
    check(!receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 205, cost));
    raw = announce(remote, 5, "delivery", app);
    check(receiver.receive(raw.data(), raw.size(), 206, 100));
    receiver.retireInterface(1);
    receiver.networkStampIngress().bind(local.identityHash().data());
    check(!receiver.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 205, cost));
    uint8_t changed[16] = {1};
    esp.networkStampIngress().bind(changed);
    check(!esp.networkStampIngress().recallCost(remote.destinationHash().data(), hash, 206, cost));
    unsigned track_calls = 0;
    receiver.setTrackDirectoryObserver([](void* context, const chat::lxmf::TrackDirectoryAnnouncementView& view)
                                       { ++*static_cast<unsigned*>(context); check(view.app_data.size == 1 && view.app_data.data[0] == 'T'); return true; },
                                       &track_calls);
    raw = announce(remote, 6, "track.directory", {'T'}, 1, "trailmate");
    check(receiver.receive(raw.data(), raw.size(), 207, 100) && track_calls == 1);
    unsigned pn_calls = 0;
    receiver.setPropagationObserver([](void* context, const Ingress::PropagationAnnounce& event)
                                    { if (event.data.valid) ++*static_cast<unsigned*>(context); },
                                    &pn_calls);
    // Seven fields; strict decoder rejects a trailing RNS network extension.
    const std::vector<uint8_t> pn{0x97, 0xc2, 1, 0xc3, 64, 64, 0x93, 1, 0, 0, 0x80};
    raw = announce(remote, 7, "propagation", pn);
    check(receiver.receive(raw.data(), raw.size(), 208, 100) && pn_calls == 1);
}
static void guards(Identity& local)
{
    chat::lxmf::LxmfAdapter esp;
    std::memcpy(esp.destination.data(), local.destinationHash().data(), 16);
    esp.announce_ingestor_.networkStampIngress().configure(policy(false));
    trailmate::linux_app::NetworkProbe receiver(local);
    receiver.ingress.networkStampIngress().configure(policy(false));
    uint8_t control[16];
    r::computePathRequestDestinationHash(control);
    const auto network_receive = [&](const std::vector<uint8_t>& raw)
    {
        trailmate::linux_app::LinuxReticulumTcp::Frame frame;
        std::copy(raw.begin(), raw.end(), frame.data.begin());
        frame.size = raw.size();
        receiver.receive(frame);
    };
    for (size_t size : {16, 17, 31, 33, 47, 49, 63, 65})
    {
        std::vector<uint8_t> data(size);
        std::copy(esp.destination.begin(), esp.destination.end(), data.begin());
        auto raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data);
        check(!esp.handlePathRequestPacket(parsed(raw)));
        network_receive(raw);
        check(esp.responses == 0 && receiver.responses == 0);
    }
    std::vector<uint8_t> data(32);
    std::copy(esp.destination.begin(), esp.destination.end(), data.begin());
    data[16] = 1;
    auto raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data, r::PacketContext::PathResponse);
    check(!esp.handlePathRequestPacket(parsed(raw)));
    network_receive(raw);
    check(receiver.responses == 0);
    raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data);
    check(esp.handlePathRequestPacket(parsed(raw)) && esp.responses == 1);
    network_receive(raw);
    check(receiver.responses == 1);
    test_now = 2001;
    receiver.now = 2001;
    check(esp.handlePathRequestPacket(parsed(raw)) && esp.responses == 1);
    network_receive(raw);
    check(receiver.responses == 1);
    data[16] = 2;
    raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data);
    check(esp.handlePathRequestPacket(parsed(raw)) && esp.responses == 2);
    network_receive(raw);
    check(receiver.responses == 2);
    data[16] = 3;
    raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data);
    check(esp.handlePathRequestPacket(parsed(raw)) && esp.responses == 2);
    network_receive(raw);
    check(receiver.responses == 2);
    test_now = 4001;
    receiver.now = 4001;
    check(esp.handlePathRequestPacket(parsed(raw)) && esp.responses == 3);
    network_receive(raw);
    check(receiver.responses == 3);
    // Required stamp is checked before the real PR response budget and LR bind.
    esp.announce_ingestor_.networkStampIngress().configure(policy());
    receiver.ingress.networkStampIngress().configure(policy());
    data[16] = 4;
    raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, data);
    check(!esp.handlePathRequestPacket(parsed(raw)));
    network_receive(raw);
    check(receiver.responses == 3);
    std::vector<uint8_t> link(64, 0x42);
    raw = frame(r::PacketType::LinkRequest, r::DestinationType::Single, esp.destination.data(), link);
    auto high = policy(true);
    high.policy.link_request_cost_fp = 40 * 256;
    esp.announce_ingestor_.networkStampIngress().configure(high);
    receiver.ingress.networkStampIngress().configure(high);
    check(!esp.handleLinkRequestPacket(raw.data(), raw.size(), parsed(raw), r::interfaces::InterfaceKind::LoRa));
    network_receive(raw);
    check(receiver.bindings == 0 && receiver.links.guard_passed == 0);
    trailmate::linux_app::LinuxReticulumLinks direct(local);
    direct.network_stamp_options_ = high;
    check(!direct.request(raw.data(), raw.size(), parsed(raw), 1, nullptr, nullptr) && direct.guard_passed == 0);
    high.policy.enabled = false;
    esp.announce_ingestor_.networkStampIngress().configure(high);
    receiver.ingress.networkStampIngress().configure(high);
    direct.network_stamp_options_ = high;
    check(!esp.handleLinkRequestPacket(raw.data(), raw.size(), parsed(raw), r::interfaces::InterfaceKind::LoRa) && esp.guard_passed == 0);
    network_receive(raw);
    check(receiver.bindings == 0 && receiver.links.guard_passed == 0);
    check(!direct.request(raw.data(), raw.size(), parsed(raw), 1, nullptr, nullptr) && direct.guard_passed == 0);
    direct.network_stamp_options_ = policy();
    check(direct.request(raw.data(), raw.size(), parsed(raw), 1, nullptr, nullptr) && direct.guard_passed == 1);
    esp.announce_ingestor_.networkStampIngress().configure(policy());
    receiver.ingress.networkStampIngress().configure(policy());
    check(esp.handleLinkRequestPacket(raw.data(), raw.size(), parsed(raw), r::interfaces::InterfaceKind::LoRa) && esp.guard_passed == 1);
    network_receive(raw);
    check(receiver.bindings == 1 && receiver.links.guard_passed == 1);
    raw = frame(r::PacketType::LinkRequest, r::DestinationType::Single, esp.destination.data(), link, r::PacketContext::PathResponse);
    check(!esp.handleLinkRequestPacket(raw.data(), raw.size(), parsed(raw), r::interfaces::InterfaceKind::LoRa));
    network_receive(raw);
    check(receiver.bindings == 1 && receiver.links.guard_passed == 1);
    for (size_t size : {32, 48, 64})
    {
        chat::lxmf::LxmfAdapter fresh;
        fresh.destination = esp.destination;
        auto settings = policy(size == 64);
        fresh.announce_ingestor_.networkStampIngress().configure(settings);
        trailmate::linux_app::NetworkProbe network(local);
        network.ingress.networkStampIngress().configure(settings);
        std::vector<uint8_t> payload(size);
        std::copy(esp.destination.begin(), esp.destination.end(), payload.begin());
        payload[size >= 48 ? 32 : 16] = 9;
        if (size == 64) payload[48] = 0xc1;
        raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, payload);
        check(fresh.handlePathRequestPacket(parsed(raw)) && fresh.responses == 1);
        trailmate::linux_app::LinuxReticulumTcp::Frame incoming;
        std::copy(raw.begin(), raw.end(), incoming.data.begin());
        incoming.size = raw.size();
        network.receive(incoming);
        check(network.responses == 1);
        if (size >= 48)
        {
            payload[16] ^= 1; // Forwarding transport ID is not replay identity.
            raw = frame(r::PacketType::Data, r::DestinationType::Plain, control, payload);
            test_now += 2000;
            network.now += 2000;
            check(fresh.handlePathRequestPacket(parsed(raw)) && fresh.responses == 1);
            std::copy(raw.begin(), raw.end(), incoming.data.begin());
            incoming.size = raw.size();
            network.receive(incoming);
            check(network.responses == 1);
        }
    }
    link.insert(link.end(), {0x20, 1, 0xf4});
    raw = frame(r::PacketType::LinkRequest, r::DestinationType::Single, esp.destination.data(), link);
    check(direct.request(raw.data(), raw.size(), parsed(raw), 1, nullptr, nullptr) && direct.guard_passed == 2);
    check(esp.handleLinkRequestPacket(raw.data(), raw.size(), parsed(raw), r::interfaces::InterfaceKind::LoRa) && esp.guard_passed == 2);
}
static std::string hex(const uint8_t* bytes, size_t size)
{
    std::string out;
    for (size_t i = 0; i < size; ++i)
    {
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02x", bytes[i]);
        out += pair;
    }
    return out;
}
static void wire(Identity& local)
{
    std::string command, input;
    unsigned enabled, enforced, cost_fp;
    while (std::cin >> command >> input >> enabled >> enforced >> cost_fp)
    {
        assert(command == "announce");
        std::vector<uint8_t> raw;
        for (size_t i = 0; i < input.size(); i += 2) raw.push_back(std::stoul(input.substr(i, 2), nullptr, 16));
        Ingress receiver(local);
        state::AnnounceIngestor esp;
        chat::lxmf::LxmfIdentity identity;
        state::DestinationRegistry peers;
        state::PathManager paths;
        state::AnnounceIngestOptions options;
        options.max_paths = 8;
        options.max_transport_hops = 128;
        options.path_ttl_ms = 1000000;
        options.now_ms = 1;
        state::AnnounceIngestResult result;
        auto settings = policy(enforced, static_cast<uint16_t>(cost_fp));
        settings.policy.enabled = enabled;
        settings.policy.link_request_cost_fp = 12 * 256 + 128;
        receiver.networkStampIngress().configure(settings);
        esp.networkStampIngress().configure(settings);
        const bool linux_accepted = receiver.receive(raw.data(), raw.size(), 1, 1);
        const auto packet = parsed(raw);
        const bool esp_accepted = esp.ingest(raw.data(), raw.size(), packet, identity, peers, paths, options, &result) &&
                                  result.status == state::AnnounceIngestResult::Status::Accepted;
        r::NetworkDestinationCost esp_cost, linux_cost;
        bool esp_trusted = false, linux_trusted = false;
        if (esp_accepted)
        {
            uint8_t material[90], material_hash[32];
            std::memcpy(material, packet.destination_hash, 16);
            std::memcpy(material + 16, result.announce.public_key, 64);
            std::memcpy(material + 80, result.announce.name_hash, 10);
            assert(r::fullHashJoined(material, 90, nullptr, 0, material_hash));
            esp_trusted = esp.networkStampIngress().recallCost(packet.destination_hash, material_hash, 1, esp_cost);
            linux_trusted = receiver.networkStampIngress().recallCost(packet.destination_hash, material_hash, 1, linux_cost);
        }
        std::printf("{\"accepted\":%s,\"linux_accepted\":%s,\"app_data\":\"%s\",\"trusted\":%s,\"linux_trusted\":%s,\"network_link_cost_fp\":%u,\"linux_cost_fp\":%u}\n",
                    esp_accepted ? "true" : "false", linux_accepted ? "true" : "false",
                    esp_accepted ? hex(result.application.data, result.application.size).c_str() : "", esp_trusted ? "true" : "false",
                    linux_trusted ? "true" : "false", esp_cost.link_request_cost_fp, linux_cost.link_request_cost_fp);
    }
}
int main(int argc, char** argv)
{
    const auto directory = std::filesystem::temp_directory_path() / ("trail-mate-network-ingress-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    {
        Identity local(directory / "local.db"), remote(directory / "remote.db");
        assert(local.begin() && remote.begin());
        if (argc == 2 && std::string(argv[1]) == "--wire") wire(local);
        else
        {
            transactions();
            ingress(local, remote);
            guards(local);
        }
    }
    std::filesystem::remove_all(directory);
    std::printf("{\"checks\":%u,\"ingress_owner_bytes\":%zu,\"jobs_bytes\":%zu,\"typed_view_bytes\":%zu}\n",
                checks, sizeof(r::NetworkStampIngress), sizeof(r::NetworkStampJobs), sizeof(r::VerifiedAnnounceApplicationView));
}
