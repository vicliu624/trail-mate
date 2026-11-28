#include "chat/infra/lxmf/lxmf_stamp_work.h"
#include "chat/linux_mesh_worker.h"
#include "chat/ports/i_mesh_peer_directory.h"
#include "platform/linux/mesh/linux_reticulum_identity.h"
#include "platform/linux/packet_radio.h"
#include "platform/linux/runtime_paths.h"
#include "platform/ui/reticulum_directory_runtime.h"
#include "prepared_capture.h"
#include "sys/clock.h"
#include "sys/event_bus.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace n = platform::linux_runtime;
using Worker = trailmate::linux_app::LinuxMeshWorker;
using namespace std::chrono_literals;
static std::vector<uint8_t> unhex(const std::string& text)
{
    assert(text.size() % 2 == 0);
    std::vector<uint8_t> bytes(text.size() / 2);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(std::stoul(text.substr(i * 2, 2), nullptr, 16));
    return bytes;
}
static std::string hex(const uint8_t* bytes, size_t size)
{
    const char* digits = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t i = 0; i < size; ++i)
    {
        result[2 * i] = digits[bytes[i] >> 4];
        result[2 * i + 1] = digits[bytes[i] & 15];
    }
    return result;
}
// The production worker receives and transmits actual wire frames through its
// radio port. This collaborator supplies no protocol parsing or delivery logic.
class Radio final : public n::IPacketRadio
{
  public:
    std::atomic<bool> online{false};
    n::RadioSettings settings{};
    std::mutex mutex;
    std::deque<std::vector<uint8_t>> received;
    std::vector<std::vector<uint8_t>> transmitted;
    const char* name() const override { return "F02 software packet radio"; }
    bool hardwareCandidatePresent() const override { return true; }
    bool acquire() override
    {
        online = true;
        return true;
    }
    void release() override { online = false; }
    bool configureLoRa(const n::RadioSettings& value) override
    {
        settings = value;
        return true;
    }
    bool startReceive() override { return true; }
    bool transmit(const uint8_t* bytes, size_t size) override
    {
        std::lock_guard<std::mutex> lock(mutex);
        transmitted.emplace_back(bytes, bytes + size);
        return true;
    }
    bool pollReceive(n::RadioPacket* packet) override
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (received.empty()) return false;
        assert(received.front().size() <= packet->data.size());
        packet->size = received.front().size();
        std::copy(received.front().begin(), received.front().end(), packet->data.begin());
        packet->rssi_dbm = -75;
        packet->snr_db = 9;
        received.pop_front();
        return true;
    }
    float readRssi() override { return -75; }
    bool isOnline() const override { return online; }
    const char* lastError() const override { return ""; }
    n::RadioSettings appliedLoRaConfig() const override { return settings; }
    n::RadioStatistics stats() const override { return {}; }
};
static std::atomic<uint32_t> epoch{1794441600};
static void drain()
{
    sys::Event* event = nullptr;
    while (sys::EventBus::subscribe(&event, 0)) delete event;
}
int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto root = std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(root / "sd");
    setenv("TRAIL_MATE_SETTINGS_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (root / "sd").c_str(), 1);
    setenv("TRAIL_MATE_GPS_AUTO_SERIAL", "0", 1);
    setenv("TRAIL_MATE_DEMO_WORLD", "0", 1);
    sys::set_epoch_seconds_provider(+[]
                                    { return epoch.load(); });
    sys::EventBus::init(256);
    auto& directory = platform::ui::reticulum_directory::mesh_peer_directory();
    assert(directory.begin().succeeded());
    std::string public_key, local_destination;
    {
        n::LinuxReticulumIdentity identity(n::sqlite_database_path());
        assert(identity.begin());
        public_key = hex(identity.publicKey().data(), 64);
        local_destination = hex(identity.destinationHash().data(), 16);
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
    network.interface_count = 1;
    auto& radio_descriptor = network.interfaces[0];
    std::strcpy(radio_descriptor.id, "ticket-radio");
    radio_descriptor.type = chat::reticulum::NetworkInterfaceType::IntegratedLoRa;
    radio_descriptor.enabled = true;
    worker.applyReticulumNetworkConfig(network);
    assert(worker.initialize());
    const auto until = std::chrono::steady_clock::now() + 10s;
    while (!worker.isReady() || worker.reticulumNetworkConfigPending())
    {
        assert(std::chrono::steady_clock::now() < until);
        drain();
        std::this_thread::sleep_for(5ms);
    }
    std::cout << "READY " << public_key << ' ' << local_destination << std::endl;
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string operation, encoded;
        input >> operation;
        if (operation == "RX")
        {
            input >> encoded;
            auto bytes = unhex(encoded);
            std::lock_guard<std::mutex> lock(radio.mutex);
            radio.received.push_back(std::move(bytes));
            std::cout << "RX 1" << std::endl;
        }
        else if (operation == "STATE")
        {
            input >> encoded;
            const auto destination = unhex(encoded);
            assert(destination.size() == 16);
            chat::MeshPeerRecord peer;
            const auto status = directory.find(chat::makeMeshPeerReticulumIdentity(chat::makeReticulumDestinationIdentity(destination.data())), peer);
            const auto& cost = peer.reticulum.delivery_stamp_cost;
            std::cout << "STATE " << status.succeeded() << ' ' << unsigned(cost.state) << ' ' << cost.q8 << ' ' << cost.seen_s << std::endl;
        }
        else if (operation == "SEND")
        {
            std::string text;
            input >> encoded >> text;
            const auto destination = unhex(encoded), content = unhex(text);
            assert(destination.size() == 16);
            const auto sent = worker.sendTextToReticulumDestination(chat::ChannelId::PRIMARY,
                                                                    std::string(content.begin(), content.end()), 0, chat::makeReticulumDestinationIdentity(destination.data()));
            std::cout << "SEND " << sent.ok << ' ' << sent.msg_id << std::endl;
        }
        else if (operation == "POLL")
        {
            unsigned milliseconds = 0;
            input >> milliseconds;
            assert(milliseconds <= 1000);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
            while (std::chrono::steady_clock::now() < deadline)
            {
                worker.tick();
                drain();
                std::this_thread::sleep_for(5ms);
            }
            std::vector<std::vector<uint8_t>> frames;
            {
                std::lock_guard<std::mutex> lock(radio.mutex);
                frames.swap(radio.transmitted);
            }
            std::cout << "FRAMES " << frames.size();
            for (const auto& frame : frames) std::cout << ' ' << hex(frame.data(), frame.size());
            std::vector<Worker::Outcome> outcomes;
            Worker::Outcome outcome;
            while (worker.takeOutcome(outcome)) outcomes.push_back(outcome);
            std::cout << " OUT " << outcomes.size();
            for (const auto& item : outcomes) std::cout << ' ' << item.message << ':' << unsigned(item.status) << ':' << unsigned(item.failure);
            std::cout << std::endl;
        }
        else if (operation == "CONFIG")
        {
            config.reticulum_anonymous_peer = !config.reticulum_anonymous_peer;
            worker.applyProtocolConfig(chat::MeshProtocol::Reticulum, config);
            std::cout << "CONFIG 1" << std::endl;
        }
        else if (operation == "PN")
        {
            network.propagation.enabled = true;
            network.propagation.delivery = chat::reticulum::LxmfDeliveryPreference::Propagated;
            worker.applyReticulumNetworkConfig(network);
            std::cout << "PN 1" << std::endl;
        }
        else if (operation == "NET")
            std::cout << "NET " << worker.reticulumNetworkConfigPending() << std::endl;
        else if (operation == "TAP") std::cout << preparedCapture() << std::endl;
        else if (operation == "CLEAR")
        {
            clearPreparedCapture();
            std::cout << "CLEAR 1" << std::endl;
        }
        else if (operation == "EPOCH")
        {
            uint32_t value;
            input >> value;
            epoch = value;
            std::cout << "EPOCH " << value << std::endl;
        }
        else if (operation == "STOP") break;
        else assert(false);
    }
    worker.shutdown();
    assert(directory.flush().succeeded());
    drain();
    std::vector<Worker::Outcome> stopped_outcomes;
    Worker::Outcome stopped_outcome;
    while (worker.takeOutcome(stopped_outcome)) stopped_outcomes.push_back(stopped_outcome);
    std::cout << "STOP 0 OUT " << stopped_outcomes.size();
    for (const auto& item : stopped_outcomes) std::cout << ' ' << item.message << ':' << unsigned(item.status) << ':' << unsigned(item.failure);
    std::cout << std::endl;
}
