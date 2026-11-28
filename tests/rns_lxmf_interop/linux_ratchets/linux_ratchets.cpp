#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "chat/linux_mesh_worker.h"
#include "chat/linux_reticulum_ingress.h"
#include "chat/linux_reticulum_links.h"
#include "chat/linux_reticulum_ratchet.h"
#include "encoder_symbol.h"
#include "platform/linux/packet_radio.h"
#include "platform/linux/runtime_packet_log.h"
#include "platform/linux/runtime_paths.h"
#include "platform/ui/reticulum_directory_runtime.h"
#include "sys/clock.h"
#include "sys/event_bus.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

using Identity = platform::linux_runtime::LinuxReticulumIdentity;
using Links = trailmate::linux_app::LinuxReticulumLinks;
using Worker = trailmate::linux_app::LinuxMeshWorker;
using Buffer = chat::lxmf::runtime::ResourcePayloadBuffer;
namespace native = platform::linux_runtime;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

std::vector<uint8_t> unhex(const std::string& input)
{
    assert(input.size() % 2 == 0);
    std::vector<uint8_t> out(input.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<uint8_t>(std::stoul(input.substr(i * 2, 2), nullptr, 16));
    return out;
}
std::string hex(const uint8_t* data, size_t size)
{
    if (!size) return "-";
    constexpr char digits[] = "0123456789abcdef";
    std::string out(size * 2, '0');
    for (size_t i = 0; i < size; ++i)
    {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 15];
    }
    return out;
}
struct Capture
{
    unsigned calls = 0;
    unsigned text_calls = 0, prepared_calls = 0;
    bool ok = false;
    std::string ratchet = "-", blob = "-", hash = "-", transient = "-";
    std::string prepared_envelope = "-";
};
std::mutex capture_mutex;
Capture capture;
extern "C" bool actualEncoder(const Links*, const uint8_t*, const uint8_t*, const std::string&, double,
                              Buffer&, uint8_t*, uint8_t*, const uint8_t*) asm("__real_" ENCODER_SYMBOL);
extern "C" bool observedEncoder(const Links*, const uint8_t*, const uint8_t*, const std::string&, double,
                                Buffer&, uint8_t*, uint8_t*, const uint8_t*) asm("__wrap_" ENCODER_SYMBOL);
extern "C" bool observedEncoder(const Links* links, const uint8_t* destination, const uint8_t* key,
                                const std::string& text, double timestamp, Buffer& output,
                                uint8_t* hash, uint8_t* transient, const uint8_t* ratchet)
{
    const bool ok = actualEncoder(links, destination, key, text, timestamp, output, hash, transient, ratchet);
    std::lock_guard<std::mutex> lock(capture_mutex);
    ++capture.calls;
    ++capture.text_calls;
    capture.ok = ok;
    capture.ratchet = ratchet ? hex(ratchet, 32) : "-";
    if (ok)
    {
        capture.blob = hex(output.data(), output.size());
        capture.hash = hex(hash, 32);
        capture.transient = hex(transient, 32);
    }
    return ok;
}

extern "C" bool actualPreparedEncoder(const Links*, const uint8_t*, const uint8_t*, chat::lxmf::ByteSpan,
                                      const uint8_t*, Buffer&, uint8_t*, const uint8_t*) asm("__real_" PREPARED_ENCODER_SYMBOL);
extern "C" bool observedPreparedEncoder(const Links*, const uint8_t*, const uint8_t*, chat::lxmf::ByteSpan,
                                        const uint8_t*, Buffer&, uint8_t*, const uint8_t*) asm("__wrap_" PREPARED_ENCODER_SYMBOL);
extern "C" bool observedPreparedEncoder(const Links* links, const uint8_t* destination, const uint8_t* key,
                                        chat::lxmf::ByteSpan envelope, const uint8_t* expected_hash, Buffer& output,
                                        uint8_t* transient, const uint8_t* ratchet)
{
    const bool ok = actualPreparedEncoder(links, destination, key, envelope, expected_hash, output, transient, ratchet);
    std::lock_guard<std::mutex> lock(capture_mutex);
    ++capture.calls;
    ++capture.prepared_calls;
    capture.ok = ok;
    capture.ratchet = ratchet ? hex(ratchet, 32) : "-";
    capture.prepared_envelope = envelope.data ? hex(envelope.data, envelope.size) : "-";
    if (ok)
    {
        capture.blob = hex(output.data(), output.size());
        capture.hash = hex(expected_hash, 32);
        capture.transient = hex(transient, 32);
    }
    return ok;
}

// No physical RF. The real worker and raw-LoRa adapter see a ready radio port;
// no incoming packet is fabricated by this port. Announce ingress is exercised
// separately against the same production directory before each worker run.
struct Radio final : native::IPacketRadio
{
    std::atomic<bool> online{false};
    native::RadioSettings settings{};
    const char* name() const override { return "G02 software radio port"; }
    bool hardwareCandidatePresent() const override { return true; }
    bool acquire() override
    {
        online = true;
        return true;
    }
    void release() override { online = false; }
    bool configureLoRa(const native::RadioSettings& value) override
    {
        settings = value;
        return true;
    }
    bool startReceive() override { return true; }
    bool transmit(const uint8_t*, size_t) override { return true; }
    bool pollReceive(native::RadioPacket*) override { return false; }
    float readRssi() override { return -90; }
    bool isOnline() const override { return online; }
    const char* lastError() const override { return ""; }
    native::RadioSettings appliedLoRaConfig() const override { return settings; }
    native::RadioStatistics stats() const override { return {}; }
};
std::atomic<uint32_t> epoch{1794441600};
template <class Predicate>
void eventually(Predicate predicate)
{
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (!predicate())
    {
        assert(std::chrono::steady_clock::now() < until);
        std::this_thread::sleep_for(2ms);
    }
}
struct Blob final : chat::IMeshPeerDirectoryBlobStore
{
    std::vector<uint8_t> bytes;
    chat::MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>& out) override
    {
        out = bytes;
        return out.empty() ? chat::MeshPeerDirectoryBlobLoadResult::Missing : chat::MeshPeerDirectoryBlobLoadResult::Loaded;
    }
    bool saveBlob(const uint8_t*, size_t) override
    {
        assert(false);
        return false;
    }
    void clearBlob() override { assert(false); }
};
void drainEvents()
{
    sys::Event* event = nullptr;
    while (sys::EventBus::subscribe(&event, 0)) delete event;
}
void printRecord(const char* operation, bool accepted, const uint8_t* destination, const fs::path& root, size_t paths = 0)
{
    auto& directory = platform::ui::reticulum_directory::mesh_peer_directory();
    assert(directory.flush().succeeded());
    chat::MeshPeerRecord record;
    const auto id = chat::makeMeshPeerReticulumIdentity(chat::makeReticulumDestinationIdentity(destination));
    const bool found = directory.find(id, record).succeeded();
    // Reopen the actual flushed bytes through the production cold codec/core,
    // with an independent owner and no in-memory directory/service shortcut.
    Blob blob;
    std::ifstream file(root / "sd/mesh/peers.bin", std::ios::binary);
    blob.bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    chat::MeshPeerDirectoryCore restored(blob);
    assert(restored.begin().succeeded());
    chat::MeshPeerRecord cold;
    assert(restored.find(id, cold).succeeded() == found);
    if (found)
    {
        assert(cold.reticulum.has_public_keys == record.reticulum.has_public_keys);
        assert(cold.reticulum.has_ratchet == record.reticulum.has_ratchet);
        assert(cold.reticulum.ratchet_seen_s == record.reticulum.ratchet_seen_s);
        assert(!std::memcmp(cold.reticulum.ratchet_pub, record.reticulum.ratchet_pub, 32));
        assert(cold.reticulum.delivery_stamp_cost == record.reticulum.delivery_stamp_cost);
    }
    std::cout << operation << ' ' << accepted << ' ' << found << ' ' << record.reticulum.has_ratchet << ' '
              << record.reticulum.ratchet_seen_s << ' ' << hex(record.reticulum.ratchet_pub, 32) << ' ' << paths << ' '
              << static_cast<unsigned>(record.reticulum.delivery_stamp_cost.state) << ' '
              << record.reticulum.delivery_stamp_cost.q8 << ' ' << record.reticulum.delivery_stamp_cost.seen_s << std::endl;
}
void send(uint32_t now_s, const uint8_t* destination, bool missing = false)
{
    epoch = now_s;
    {
        std::lock_guard<std::mutex> lock(capture_mutex);
        capture = {};
    }
    Radio radio;
    Worker worker(0x1001, &radio, nullptr);
    chat::MeshConfig config;
    config.reticulum_anonymous_peer = false;
    config.reticulum_lora_enabled = true;
    config.reticulum_wifi_gateway_enabled = false;
    config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::LoRaOnly;
    worker.applyProtocolConfig(chat::MeshProtocol::Reticulum, config);
    chat::reticulum::ReticulumNetworkConfig network;
    network.propagation.enabled = true;
    network.propagation.delivery = chat::reticulum::LxmfDeliveryPreference::Propagated;
    worker.applyReticulumNetworkConfig(network);
    assert(worker.initialize());
    eventually([&]
               { return worker.isReady() && !worker.reticulumNetworkConfigPending(); });
    const auto target = chat::makeReticulumDestinationIdentity(destination);
    const auto result = worker.sendTextToReticulumDestination(chat::ChannelId::PRIMARY, "G02 worker propagated text", 0, target);
    assert(result.ok);
    bool failed = false;
    const auto poll = [&]
    {
        worker.tick();
        Worker::Outcome outcome;
        while (worker.takeOutcome(outcome))
            if (outcome.message == result.msg_id) failed = outcome.status == chat::MessageStatus::Failed;
        std::lock_guard<std::mutex> lock(capture_mutex);
        return (capture.calls != 0 && capture.ok) || failed;
    };
    if (missing)
    {
        const auto until = std::chrono::steady_clock::now() + 200ms;
        while (std::chrono::steady_clock::now() < until)
        {
            assert(!poll());
            std::this_thread::sleep_for(2ms);
        }
    }
    else eventually(poll);
    Capture observed;
    {
        std::lock_guard<std::mutex> lock(capture_mutex);
        observed = capture;
    }
    worker.shutdown();
    drainEvents();
    if (missing) assert(observed.calls == 0);
    std::cout << (missing ? "SEND_MISSING " : "SEND ") << result.ok << ' ' << observed.calls << ' ' << observed.ok << ' ' << failed << ' '
              << observed.ratchet << ' ' << observed.blob << ' ' << observed.hash << ' ' << observed.transient << ' '
              << observed.text_calls << ' ' << observed.prepared_calls << ' ' << observed.prepared_envelope << std::endl;
}
int main(int argc, char** argv)
{
    assert(argc == 2);
    const fs::path root = fs::absolute(argv[1]);
    fs::create_directories(root / "sd");
    setenv("TRAIL_MATE_SETTINGS_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (root / "sd").c_str(), 1);
    setenv("TRAIL_MATE_GPS_AUTO_SERIAL", "0", 1);
    setenv("TRAIL_MATE_DEMO_WORLD", "0", 1);
    sys::set_epoch_seconds_provider(+[]
                                    { return epoch.load(); });
    sys::EventBus::init(64);
    assert(platform::ui::reticulum_directory::mesh_peer_directory().begin().succeeded());
    {
        Identity identity(native::sqlite_database_path());
        assert(identity.begin());
        std::cout << "READY " << hex(identity.publicKey().data(), 64) << ' ' << hex(identity.destinationHash().data(), 16) << std::endl;
    }
    Identity ingress_identity(root / "ingress.sqlite");
    assert(ingress_identity.begin());
    auto& directory = platform::ui::reticulum_directory::mesh_peer_directory();
    trailmate::linux_app::LinuxReticulumIngress ingress(ingress_identity, {}, &directory);
    std::string line;
    uint32_t received_ms = 1;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string operation, encoded;
        uint32_t now_s = 0;
        input >> operation >> now_s >> encoded;
        epoch = now_s;
        const auto bytes = unhex(encoded);
        if (operation == "INGEST")
        {
            chat::reticulum::ParsedPacket parsed;
            assert(chat::reticulum::parsePacket(bytes.data(), bytes.size(), &parsed));
            const auto previous_paths = ingress.statistics().paths;
            const auto* previous_entry = ingress.path(parsed.destination_hash, received_ms);
            const bool previous_path = previous_entry != nullptr;
            const auto previous = previous_entry ? *previous_entry : chat::lxmf::runtime::PathEntry{};
            const bool accepted = ingress.receive(bytes.data(), bytes.size(), ++received_ms, now_s);
            const bool current_path = ingress.path(parsed.destination_hash, received_ms) != nullptr;
            if (!accepted)
            {
                assert(ingress.statistics().paths == previous_paths);
                assert(current_path == previous_path);
                if (const auto* current = ingress.path(parsed.destination_hash, received_ms))
                {
                    assert(current->updated_ms == previous.updated_ms && current->last_seen_s == previous.last_seen_s);
                    assert(current->announce_timebase == previous.announce_timebase && current->hops == previous.hops);
                    assert(current->cached_announce_len == previous.cached_announce_len);
                    assert(!std::memcmp(current->cached_announce, previous.cached_announce, previous.cached_announce_len));
                }
            }
            printRecord("INGEST", accepted, parsed.destination_hash, root, current_path);
        }
        else if (operation == "SEND" || operation == "SEND_MISSING")
        {
            assert(bytes.size() == 16);
            send(now_s, bytes.data(), operation == "SEND_MISSING");
        }
        else if (operation == "RECALL")
        {
            assert(bytes.size() == 16);
            printRecord("RECALL", true, bytes.data(), root);
        }
        else if (operation == "LEGACY" || operation == "ZERO")
        {
            assert(bytes.size() == 64);
            Identity identity(native::sqlite_database_path());
            assert(identity.begin());
            Links links(identity);
            uint8_t identity_hash[16], name[10], destination[16], hash[32]{}, transient[32]{}, zero[32]{};
            chat::reticulum::computeIdentityHash(bytes.data(), identity_hash);
            chat::reticulum::computeNameHash("lxmf", "delivery", name);
            chat::reticulum::computeDestinationHash(name, identity_hash, destination);
            Buffer output;
            {
                std::lock_guard<std::mutex> lock(capture_mutex);
                capture = {};
            }
            const bool ok = operation == "LEGACY"
                                ? links.encodePropagatedText(destination, bytes.data(), "Legacy public64 control", now_s, output, hash, transient)
                                : links.encodePropagatedText(destination, bytes.data(), "Invalid current zero", now_s, output, hash, transient, zero);
            std::lock_guard<std::mutex> lock(capture_mutex);
            std::cout << operation << ' ' << ok << ' ' << hex(output.data(), output.size()) << ' ' << hex(hash, 32) << ' '
                      << capture.text_calls << ' ' << capture.prepared_calls << std::endl;
        }
        else assert(false);
    }
    drainEvents();
    // Reset the callback before process teardown; the production directory's
    // storage worker is allowed to finish normally through its destructor.
    sys::set_epoch_seconds_provider(nullptr);
}
