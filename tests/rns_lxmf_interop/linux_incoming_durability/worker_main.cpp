#include "chat/domain/chat_model.h"
#include "chat/linux_mesh_worker.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/usecase/chat_service.h"
#include "platform/linux/mesh/linux_reticulum_identity.h"
#include "platform/linux/packet_radio.h"
#include "platform/linux/runtime_paths.h"
#include "sys/clock.h"
#include "sys/event_bus.h"
#include "worker_wrap.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <netinet/in.h>
#include <poll.h>
#include <sqlite3.h>
#include <sstream>
#include <stdexcept>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using Worker = trailmate::linux_app::LinuxMeshWorker;
using Store = trailmate::linux_app::LinuxSqliteChatStore;
namespace capture = incoming_worker_test;
using namespace std::chrono_literals;
std::atomic<uint32_t> now_ms{100};

std::vector<uint8_t> unhex(const std::string& value)
{
    if (value.empty() || value.size() % 2) throw std::runtime_error("invalid input hex");
    std::vector<uint8_t> bytes(value.size() / 2);
    for (size_t index = 0; index < bytes.size(); ++index)
    {
        size_t used = 0;
        const auto byte = std::stoul(value.substr(index * 2, 2), &used, 16);
        if (used != 2) throw std::runtime_error("invalid hex byte");
        bytes[index] = static_cast<uint8_t>(byte);
    }
    return bytes;
}
std::string hex(const uint8_t* bytes, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t index = 0; index < size; ++index)
    {
        result[2 * index] = digits[bytes[index] >> 4];
        result[2 * index + 1] = digits[bytes[index] & 15];
    }
    return result;
}
struct Database
{
    sqlite3* handle = nullptr;
    Database()
    {
        if (sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &handle) != SQLITE_OK)
            throw std::runtime_error("test SQL open failed");
        sqlite3_busy_timeout(handle, 2000);
    }
    ~Database()
    {
        if (handle) sqlite3_close(handle);
    }
    void exec(const std::string& text)
    {
        char* error = nullptr;
        const int result = sqlite3_exec(handle, text.c_str(), nullptr, nullptr, &error);
        const std::string detail = error ? error : "test SQL failed";
        sqlite3_free(error);
        if (result != SQLITE_OK) throw std::runtime_error(detail);
    }
    int scalar(const char* text)
    {
        sqlite3_stmt* statement = nullptr;
        int value = -1;
        if (sqlite3_prepare_v2(handle, text, -1, &statement, nullptr) == SQLITE_OK && sqlite3_step(statement) == SQLITE_ROW)
            value = sqlite3_column_int(statement, 0);
        sqlite3_finalize(statement);
        if (value < 0) throw std::runtime_error("test SQL query failed");
        return value;
    }
};
// A local TCP peer supplies only HDLC transport. Every byte still crosses the
// actual worker's curl TCP owner, network ingress, Link and delivery callbacks.
struct TcpPeer
{
    int listener = -1, client = -1;
    uint16_t port = 0;
    bool in_frame = false, escaped = false;
    std::vector<uint8_t> partial;
    std::vector<std::vector<uint8_t>> frames;
    TcpPeer()
    {
        listener = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (listener < 0) throw std::runtime_error("test socket failed");
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) || listen(listener, 2))
            throw std::runtime_error("test loopback bind failed");
        socklen_t size = sizeof(address);
        if (getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size)) throw std::runtime_error("test socket name failed");
        port = ntohs(address.sin_port);
    }
    ~TcpPeer()
    {
        if (client >= 0) close(client);
        if (listener >= 0) close(listener);
    }
    void collect()
    {
        if (client < 0) client = accept4(listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client < 0) return;
        uint8_t bytes[4096];
        for (;;)
        {
            const auto size = recv(client, bytes, sizeof(bytes), MSG_DONTWAIT);
            if (size < 0) break;
            if (!size)
            {
                close(client);
                client = -1;
                partial.clear();
                in_frame = escaped = false;
                break;
            }
            for (ssize_t index = 0; index < size; ++index)
            {
                const auto byte = bytes[index];
                if (byte == 0x7e)
                {
                    if (in_frame && !escaped && !partial.empty()) frames.push_back(std::move(partial));
                    partial.clear();
                    in_frame = true;
                    escaped = false;
                }
                else if (in_frame)
                {
                    if (escaped)
                    {
                        partial.push_back(byte ^ 0x20);
                        escaped = false;
                    }
                    else if (byte == 0x7d) escaped = true;
                    else partial.push_back(byte);
                    if (partial.size() > 65536) throw std::runtime_error("test transport frame overflow");
                }
            }
        }
    }
    template <class Predicate>
    void until(Predicate predicate)
    {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!predicate())
        {
            if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("actual worker progress timed out");
            collect();
            std::this_thread::sleep_for(2ms);
        }
        collect();
    }
    void send(const std::vector<uint8_t>& bytes)
    {
        until([&]
              { return client >= 0; });
        std::vector<uint8_t> encoded{0x7e};
        for (const auto byte : bytes)
        {
            if (byte == 0x7e || byte == 0x7d)
            {
                encoded.push_back(0x7d);
                encoded.push_back(byte ^ 0x20);
            }
            else encoded.push_back(byte);
        }
        encoded.push_back(0x7e);
        size_t offset = 0;
        until([&]
              {
                  const auto size = ::send(client, encoded.data() + offset, encoded.size() - offset, MSG_NOSIGNAL | MSG_DONTWAIT);
                  if (size > 0) offset += static_cast<size_t>(size);
                  return offset == encoded.size(); });
    }
};
// Observe polling only. ChatService obtains the actual worker's commit port;
// this adapter has no acceptance queue and makes no durable/volatile decision.
struct Tap final : chat::IMeshAdapter
{
    Worker& worker;
    chat::MeshIncomingText last;
    unsigned polled = 0;
    explicit Tap(Worker& value) : worker(value) {}
    chat::MeshProtocol backendProtocol() const override { return worker.backendProtocol(); }
    bool sendText(chat::ChannelId channel, const std::string& text, chat::MessageId* id, chat::NodeId peer) override { return worker.sendText(channel, text, id, peer); }
    bool pollIncomingText(chat::MeshIncomingText* output) override
    {
        if (!worker.pollIncomingText(output)) return false;
        if (output) last = *output;
        ++polled;
        return true;
    }
    bool sendAppData(chat::ChannelId channel, uint32_t port, const uint8_t* bytes, size_t size, chat::NodeId peer, bool ack, chat::MessageId id, bool response) override
    {
        return worker.sendAppData(channel, port, bytes, size, peer, ack, id, response);
    }
    bool pollIncomingData(chat::MeshIncomingData* output) override { return worker.pollIncomingData(output); }
    bool pollIncomingRawPacket(uint8_t* bytes, size_t& size, size_t capacity) override { return worker.pollIncomingRawPacket(bytes, size, capacity); }
    void applyConfig(const chat::MeshConfig& value) override { worker.applyConfig(value); }
    bool isReady() const override { return worker.isReady(); }
    chat::IIncomingDeliveryCommitPort* incomingDeliveryCommitPort() override { return worker.incomingDeliveryCommitPort(); }
};
chat::MeshIncomingText controlToken(unsigned number)
{
    chat::MeshIncomingText message;
    const uint8_t destination[16]{0x77, 0x11};
    message.reticulum_identity = chat::makeReticulumDestinationIdentity(destination);
    message.has_reticulum_lxmf_hash = true;
    message.reticulum_lxmf_hash[0] = 0xe9;
    std::memcpy(message.reticulum_lxmf_hash + 1, &number, sizeof(number));
    return message;
}
void drain()
{
    sys::Event* event = nullptr;
    while (sys::EventBus::subscribe(&event, 0)) delete event;
}
int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const auto root = std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(root);
    setenv("TRAIL_MATE_SETTINGS_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", (root / "cache").c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (root / "sd").c_str(), 1);
    setenv("TRAIL_MATE_GPS_AUTO_SERIAL", "0", 1);
    setenv("TRAIL_MATE_DEMO_WORLD", "0", 1);
    sys::set_millis_provider([]
                             { return now_ms.load(); });
    sys::set_epoch_seconds_provider([]
                                    { return 1794441600U; });
    sys::EventBus::init(128);
    int result = 0;
    try
    {
        std::array<uint8_t, 64> public_key{};
        std::array<uint8_t, 16> destination{};
        // Close the bootstrap identity before the worker opens the same actual
        // persistent identity. Nothing is fabricated in the protocol path.
        {
            platform::linux_runtime::LinuxReticulumIdentity identity(platform::linux_runtime::sqlite_database_path());
            if (!identity.begin()) throw std::runtime_error("identity bootstrap failed");
            public_key = identity.publicKey();
            destination = identity.destinationHash();
        }
        TcpPeer tcp;
        auto radio = platform::linux_runtime::make_unavailable_packet_radio("incoming fixture forbids physical radio");
        Worker worker(0x170021, radio.get(), nullptr, false);
        struct StopGuard
        {
            Worker& worker;
            ~StopGuard()
            {
                capture::release();
                worker.shutdown();
            }
        } stop{worker};
        chat::MeshConfig config;
        config.reticulum_lora_enabled = false;
        config.reticulum_wifi_gateway_enabled = true;
        config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::WifiGatewayOnly;
        config.reticulum_anonymous_peer = false;
        std::strcpy(config.reticulum_wifi_gateway_host, "127.0.0.1");
        config.reticulum_wifi_gateway_port = tcp.port;
        worker.applyProtocolConfig(chat::MeshProtocol::Reticulum, config);
        if (!worker.initialize()) throw std::runtime_error("worker initialization failed");
        tcp.until([&]
                  { return worker.isReady() && tcp.client >= 0; });
        chat::ReticulumLocalIdentityInfo info;
        if (!worker.getReticulumLocalIdentityInfo(&info) || std::memcmp(info.lxmf_address, destination.data(), 16))
            throw std::runtime_error("worker identity differs from persistent bootstrap");
        Store store;
        chat::ChatMessage ignored;
        (void)store.getMessageForProtocol(1, chat::MeshProtocol::Reticulum, &ignored);
        Tap tap(worker);
        chat::ChatModel model;
        chat::ChatService service(model, tap, store, chat::MeshProtocol::Reticulum);
        std::cout << "READY " << hex(public_key.data(), public_key.size()) << ' ' << hex(destination.data(), destination.size()) << ' ' << getpid() << std::endl;
        unsigned filling = 0;
        size_t gate_count = 0;
        bool fault = false, fail_proofs = false, cleared = false;
        std::string line;
        while (std::getline(std::cin, line))
        {
            std::istringstream input(line);
            std::string op, value;
            input >> op >> value;
            if (op == "RX")
            {
                const auto received = capture::snapshot().received;
                tcp.send(unhex(value));
                tcp.until([&]
                          { return capture::snapshot().received > received; });
                const auto ticks = capture::snapshot().ticks;
                tcp.until([&]
                          { return capture::snapshot().ticks > ticks + 1; });
            }
            else if (op == "PUMP")
            {
                const auto rounds = value.empty() ? 1UL : std::stoul(value);
                if (!rounds || rounds > 64) throw std::runtime_error("invalid pump budget");
                for (unsigned index = 0; index < rounds; ++index) service.processIncoming();
                if (!capture::snapshot().blocked)
                {
                    const auto ticks = capture::snapshot().ticks;
                    tcp.until([&]
                              { const auto state = capture::snapshot(); return state.ticks > ticks + 1 && (fault || fail_proofs || state.pending == 0); });
                }
            }
            else if (op == "FAULT")
            {
                Database database;
                database.exec("DROP TRIGGER IF EXISTS worker_fail;");
                const char* table = value == "message" ? "chat_messages" : value == "unread" ? "chat_unread"
                                                                       : value == "hash"     ? "chat_reticulum_received_hashes"
                                                                                             : nullptr;
                if (value != "none" && !table) throw std::runtime_error("unknown SQLite fault");
                if (table) database.exec(std::string("CREATE TRIGGER worker_fail BEFORE INSERT ON ") + table + " BEGIN SELECT RAISE(ABORT,'worker injected failure'); END;");
                fault = table;
            }
            else if (op == "GATE")
            {
                capture::arm();
                worker.commitIncomingText(controlToken(0), false);
                capture::waitBlocked();
                filling = 0;
                cleared = false;
                gate_count = capture::snapshot().dequeued.size();
            }
            else if (op == "FILL")
            {
                if (!capture::snapshot().blocked) throw std::runtime_error("fill requires actual worker latch");
                const auto count = std::stoul(value);
                if (count > 33) throw std::runtime_error("invalid fill budget");
                for (unsigned index = 0; index < count; ++index) worker.commitIncomingText(controlToken(++filling), false);
            }
            else if (op == "UPGRADE") worker.commitIncomingText(controlToken(1), true);
            else if (op == "WIRE_FAIL")
            {
                if (value != "0" && value != "1") throw std::runtime_error("invalid proof failure control");
                fail_proofs = value == "1";
                capture::failProofs(fail_proofs);
            }
            else if (op == "TICK")
            {
                const auto ticks = capture::snapshot().ticks;
                now_ms += static_cast<uint32_t>(std::stoul(value));
                tcp.until([&]
                          { return capture::snapshot().ticks > ticks + 1; });
            }
            else if (op == "RECONFIGURE")
            {
                config.hop_limit = config.hop_limit == 3 ? 4 : 3;
                worker.applyProtocolConfig(chat::MeshProtocol::Reticulum, config);
                cleared = true;
            }
            else if (op == "RELEASE")
            {
                capture::release();
                const auto ticks = capture::snapshot().ticks;
                const auto expected = gate_count + (cleared ? 0 : std::min(filling, 32U));
                tcp.until([&]
                          { const auto state = capture::snapshot(); return state.ticks > ticks + 1 && state.dequeued.size() == expected && state.returned == expected; });
            }
            else if (op == "WAIT_READY")
            {
                tcp.until([&]
                          { return worker.isReady() && tcp.client >= 0; });
            }
            else if (op == "STATUS")
            {
            }
            else if (op != "QUIT") throw std::runtime_error("unknown worker command");
            tcp.collect();
            const auto state = capture::snapshot();
            Database database;
            std::cout << "{\"op\":\"" << op << "\",\"ok\":true,\"rows\":" << database.scalar("SELECT count(*) FROM chat_messages")
                      << ",\"hashes\":" << database.scalar("SELECT count(*) FROM chat_reticulum_received_hashes")
                      << ",\"unread\":" << database.scalar("SELECT COALESCE(sum(unread),0) FROM chat_unread")
                      << ",\"pending\":" << state.pending << ",\"received\":" << state.received << ",\"polled\":" << tap.polled
                      << ",\"blocked\":" << (state.blocked ? "true" : "false") << ",\"failed_proofs\":" << state.failed_proofs
                      << ",\"proof_before_commit\":" << state.proof_before_commit << ",\"dequeued\":[";
            for (size_t index = 0; index < state.dequeued.size(); ++index)
            {
                if (index) std::cout << ',';
                const auto& entry = state.dequeued[index];
                std::cout << "[\"" << hex(entry.hash.data(), entry.hash.size()) << "\"," << (entry.durable ? "true" : "false") << ']';
            }
            std::cout << "],\"frames\":[";
            for (size_t index = 0; index < tcp.frames.size(); ++index)
            {
                if (index) std::cout << ',';
                std::cout << '"' << hex(tcp.frames[index].data(), tcp.frames[index].size()) << '"';
            }
            std::cout << "]}" << std::endl;
            tcp.frames.clear();
            drain();
            if (op == "QUIT") break;
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    drain();
    sys::set_millis_provider(nullptr);
    sys::set_epoch_seconds_provider(nullptr);
    return result;
}
