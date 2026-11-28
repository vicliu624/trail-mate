#include "chat/domain/chat_model.h"
#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "chat/linux_reticulum_ingress.h"
#include "chat/linux_reticulum_links.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/ports/i_incoming_delivery_commit_port.h"
#include "chat/usecase/chat_service.h"
#include "platform/linux/runtime_paths.h"
#include "sys/clock.h"
#include "sys/event_bus.h"
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sqlite3.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

using Identity = platform::linux_runtime::LinuxReticulumIdentity;
using Links = trailmate::linux_app::LinuxReticulumLinks;
using Ingress = trailmate::linux_app::LinuxReticulumIngress;
using Store = trailmate::linux_app::LinuxSqliteChatStore;
namespace wire = chat::reticulum;
uint32_t fixture_ms = 100, fixture_utc = 1794441600;

std::vector<uint8_t> unhex(const std::string& input)
{
    if (input == "-") return {};
    if (input.size() % 2) throw std::runtime_error("odd hex");
    std::vector<uint8_t> result(input.size() / 2);
    for (size_t index = 0; index < result.size(); ++index)
    {
        size_t used = 0;
        const auto byte = std::stoul(input.substr(index * 2, 2), &used, 16);
        if (used != 2) throw std::runtime_error("invalid hex");
        result[index] = static_cast<uint8_t>(byte);
    }
    return result;
}
std::string hex(const uint8_t* data, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t index = 0; index < size; ++index)
    {
        result[index * 2] = digits[data[index] >> 4];
        result[index * 2 + 1] = digits[data[index] & 15];
    }
    return result;
}
void sql(const std::string& statement)
{
    sqlite3* database = nullptr;
    if (sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &database) != SQLITE_OK)
        throw std::runtime_error("fixture SQL open");
    char* error = nullptr;
    const int status = sqlite3_exec(database, statement.c_str(), nullptr, nullptr, &error);
    const std::string detail = error ? error : "fixture SQL failed";
    sqlite3_free(error);
    const int closed = sqlite3_close(database);
    if (status != SQLITE_OK || closed != SQLITE_OK) throw std::runtime_error(detail);
}
int scalar(const char* query)
{
    sqlite3* database = nullptr;
    if (sqlite3_open_v2(platform::linux_runtime::sqlite_database_path().c_str(), &database, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK)
        throw std::runtime_error("fixture query open");
    sqlite3_stmt* statement = nullptr;
    const int prepared = sqlite3_prepare_v2(database, query, -1, &statement, nullptr);
    int result = -1;
    if (prepared == SQLITE_OK && sqlite3_step(statement) == SQLITE_ROW) result = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    const int closed = sqlite3_close(database);
    if (result < 0 || closed != SQLITE_OK) throw std::runtime_error("fixture query failed");
    return result;
}
std::string storedTextHex(const uint8_t hash[32])
{
    sqlite3* database = nullptr;
    if (sqlite3_open_v2(platform::linux_runtime::sqlite_database_path().c_str(), &database, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK)
        throw std::runtime_error("fixture text query open");
    sqlite3_stmt* statement = nullptr;
    const int prepared = sqlite3_prepare_v2(database, "SELECT text FROM chat_messages WHERE reticulum_lxmf_hash=?1 LIMIT 1", -1, &statement, nullptr);
    std::string result;
    if (prepared == SQLITE_OK && sqlite3_bind_blob(statement, 1, hash, 32, SQLITE_STATIC) == SQLITE_OK && sqlite3_step(statement) == SQLITE_ROW)
    {
        const auto* text = sqlite3_column_text(statement, 0);
        result = hex(text, static_cast<size_t>(sqlite3_column_bytes(statement, 0)));
    }
    sqlite3_finalize(statement);
    const int closed = sqlite3_close(database);
    if (prepared != SQLITE_OK || closed != SQLITE_OK) throw std::runtime_error("fixture text query failed");
    return result;
}
struct DirectoryBlob final : chat::IMeshPeerDirectoryBlobStore
{
    std::vector<uint8_t> saved;
    chat::MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>& output) override
    {
        output = saved;
        return saved.empty() ? chat::MeshPeerDirectoryBlobLoadResult::Missing : chat::MeshPeerDirectoryBlobLoadResult::Loaded;
    }
    bool saveBlob(const uint8_t* data, size_t size) override
    {
        saved.assign(data, data + size);
        return true;
    }
    void clearBlob() override { saved.clear(); }
};
struct Sender
{
    Store& store;
    bool fail_proofs = false;
    unsigned failed_proofs = 0, proof_attempts_without_committed_identity = 0;
    std::array<uint8_t, 32> committed_hash{};
    std::vector<std::vector<uint8_t>> frames;
    static bool send(void* pointer, const uint8_t* data, size_t size)
    {
        auto& self = *static_cast<Sender*>(pointer);
        wire::ParsedPacket packet;
        if (!wire::parsePacket(data, size, &packet)) throw std::runtime_error("production emitted an invalid packet");
        const bool business_proof = packet.packet_type == wire::PacketType::Proof &&
                                    (packet.context == static_cast<uint8_t>(wire::PacketContext::None) || packet.context == static_cast<uint8_t>(wire::PacketContext::ResourcePrf));
        if (business_proof)
        {
            if (!self.store.hasReticulumLxmfMessageHash(self.committed_hash.data())) ++self.proof_attempts_without_committed_identity;
            if (self.fail_proofs)
            {
                ++self.failed_proofs;
                return false;
            }
        }
        self.frames.emplace_back(data, data + size);
        return true;
    }
};
// Borrowed incoming queue and sender are explicit protocol/business ports.
// Proof generation, acceptance decisions, ledger and SQLite transactions are
// actual production. This bridge does not stand in for LinuxMeshWorker.
struct Inbox final : chat::IMeshAdapter, chat::IIncomingDeliveryCommitPort
{
    Links& links;
    Sender& sender;
    std::array<chat::MeshIncomingText, 32> queue{};
    size_t head = 0, count = 0;
    unsigned callbacks = 0, persistent_commits = 0, rejected_commits = 0;
    chat::MeshIncomingText last{};
    Inbox(Links& links, Sender& sender) : links(links), sender(sender) {}
    bool accept(const chat::MeshIncomingText& message)
    {
        ++callbacks;
        if (count == queue.size()) return false;
        queue[(head + count) % queue.size()] = message;
        last = message;
        ++count;
        return true;
    }
    chat::MeshProtocol backendProtocol() const override { return chat::MeshProtocol::Reticulum; }
    bool sendText(chat::ChannelId, const std::string&, chat::MessageId*, chat::NodeId) override { return false; }
    bool pollIncomingText(chat::MeshIncomingText* output) override
    {
        if (!output || !count) return false;
        *output = std::move(queue[head]);
        head = (head + 1) % queue.size();
        --count;
        return true;
    }
    bool sendAppData(chat::ChannelId, uint32_t, const uint8_t*, size_t, chat::NodeId, bool, chat::MessageId, bool) override { return false; }
    bool pollIncomingData(chat::MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    void applyConfig(const chat::MeshConfig&) override {}
    bool isReady() const override { return true; }
    chat::IIncomingDeliveryCommitPort* incomingDeliveryCommitPort() override { return this; }
    void commitIncomingText(const chat::MeshIncomingText& message, bool persistent) override
    {
        if (persistent) ++persistent_commits;
        else ++rejected_commits;
        std::memcpy(sender.committed_hash.data(), message.reticulum_lxmf_hash, 32);
        links.commitIncoming(message, persistent, fixture_ms, Sender::send, &sender);
    }
};
struct Runtime
{
    DirectoryBlob blob;
    chat::MeshPeerDirectoryCore directory{blob};
    Identity identity{platform::linux_runtime::sqlite_database_path()};
    Store store;
    Sender sender{store};
    Ingress ingress{identity, {}, &directory};
    Links links{identity};
    Inbox inbox{links, sender};
    chat::ChatModel model;
    chat::ChatService service{model, inbox, store, chat::MeshProtocol::Reticulum};
    Runtime()
    {
        if (!identity.begin() || !directory.begin().succeeded()) throw std::runtime_error("runtime initialization failed");
        // Open/migrate the actual store without modifying an existing history.
        chat::ChatMessage ignored;
        (void)store.getMessageForProtocol(1, chat::MeshProtocol::Reticulum, &ignored);
        links.setIncomingHooks(
            [](void* context, const chat::MeshIncomingText& message)
            { return static_cast<Runtime*>(context)->inbox.accept(message); },
            [](void* context, const uint8_t* destination, uint8_t* public_key, bool* ignored)
            {
                auto& self = *static_cast<Runtime*>(context);
                *ignored = false;
                const auto* peer = self.ingress.peer(destination);
                if (!peer) return false;
                std::memcpy(public_key, peer->enc_pub, 32);
                std::memcpy(public_key + 32, peer->sig_pub, 32);
                return true;
            },
            this);
    }
    ~Runtime()
    {
        links.setIncomingHooks(nullptr, nullptr, nullptr);
    }
    bool receive(const std::vector<uint8_t>& bytes)
    {
        wire::ParsedPacket packet;
        if (!wire::parsePacket(bytes.data(), bytes.size(), &packet)) return false;
        if (packet.packet_type == wire::PacketType::Announce) return ingress.receive(bytes.data(), bytes.size(), fixture_ms, fixture_utc, 1);
        chat::RxMeta meta{};
        meta.rx_timestamp_s = fixture_utc;
        meta.origin = chat::RxOrigin::External;
        return links.receive(bytes.data(), bytes.size(), fixture_ms, Sender::send, &sender, &meta);
    }
    void fault(const std::string& kind)
    {
        sql("DROP TRIGGER IF EXISTS incoming_fail_message; DROP TRIGGER IF EXISTS incoming_fail_unread; DROP TRIGGER IF EXISTS incoming_fail_hash;");
        if (kind == "none") return;
        if (kind == "message") sql("CREATE TRIGGER incoming_fail_message BEFORE INSERT ON chat_messages BEGIN SELECT RAISE(ABORT,'injected message failure'); END;");
        else if (kind == "unread") sql("CREATE TRIGGER incoming_fail_unread BEFORE INSERT ON chat_unread BEGIN SELECT RAISE(ABORT,'injected unread failure'); END;");
        else if (kind == "hash") sql("CREATE TRIGGER incoming_fail_hash BEFORE INSERT ON chat_reticulum_received_hashes BEGIN SELECT RAISE(ABORT,'injected hash failure'); END;");
        else throw std::runtime_error("unknown fault");
    }
    void report(const std::string& operation, bool ok)
    {
        const auto stats = links.statistics();
        std::cout << "{\"op\":\"" << operation << "\",\"ok\":" << ok
                  << ",\"queued\":" << inbox.count << ",\"callbacks\":" << inbox.callbacks
                  << ",\"pending\":" << stats.pending_incoming << ",\"proofs\":" << stats.delivery_proofs
                  << ",\"rejected\":" << stats.rejected << ",\"active\":" << stats.active
                  << ",\"rows\":" << scalar("SELECT count(*) FROM chat_messages")
                  << ",\"hashes\":" << scalar("SELECT count(*) FROM chat_reticulum_received_hashes")
                  << ",\"unread\":" << scalar("SELECT COALESCE(sum(unread),0) FROM chat_unread")
                  << ",\"persistent_commits\":" << inbox.persistent_commits << ",\"rejected_commits\":" << inbox.rejected_commits
                  << ",\"failed_proofs\":" << sender.failed_proofs
                  << ",\"proof_without_persistent_identity\":" << sender.proof_attempts_without_committed_identity
                  << ",\"last_hash\":\"" << hex(inbox.last.reticulum_lxmf_hash, 32)
                  << "\",\"last_text_hex\":\"" << hex(reinterpret_cast<const uint8_t*>(inbox.last.text.data()), inbox.last.text.size())
                  << "\",\"stored_text_hex\":\"" << storedTextHex(inbox.last.reticulum_lxmf_hash) << "\",\"frames\":[";
        for (size_t index = 0; index < sender.frames.size(); ++index)
        {
            if (index) std::cout << ',';
            std::cout << '"' << hex(sender.frames[index].data(), sender.frames[index].size()) << '"';
        }
        std::cout << "]}" << std::endl;
        sender.frames.clear();
    }
};
int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const auto root = std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(root);
    setenv("TRAIL_MATE_SETTINGS_ROOT", root.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", (root / "cache").c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (root / "sd").c_str(), 1);
    sys::set_epoch_seconds_provider([]
                                    { return fixture_utc; });
    sys::set_millis_provider([]
                             { return fixture_ms; });
    sys::EventBus::init(128);
    int result = 0;
    try
    {
        Runtime runtime;
        std::cout << "READY " << hex(runtime.identity.publicKey().data(), 64) << ' '
                  << hex(runtime.identity.destinationHash().data(), 16) << ' ' << getpid() << std::endl;
        std::string line;
        while (std::getline(std::cin, line))
        {
            std::istringstream input(line);
            std::string operation, value;
            input >> operation >> value;
            bool ok = true;
            if (operation == "RX") ok = runtime.receive(unhex(value));
            else if (operation == "PUMP")
            {
                const unsigned rounds = value.empty() ? 1 : static_cast<unsigned>(std::stoul(value));
                if (!rounds || rounds > 64) throw std::runtime_error("invalid pump budget");
                for (unsigned index = 0; index < rounds; ++index) runtime.service.processIncoming();
            }
            else if (operation == "FAULT") runtime.fault(value);
            else if (operation == "WIRE_FAIL") runtime.sender.fail_proofs = value == "1";
            else if (operation == "TICK")
            {
                fixture_ms += static_cast<uint32_t>(std::stoul(value));
                runtime.links.tick(fixture_ms);
                runtime.links.retryAccepted(fixture_ms, Sender::send, &runtime.sender);
                runtime.links.processOutbound(fixture_ms, Sender::send, &runtime.sender);
            }
            else if (operation == "WRONG_COMMIT")
            {
                auto message = runtime.inbox.last;
                if (value == "hash") message.reticulum_lxmf_hash[0] ^= 1;
                else if (value == "destination") message.reticulum_identity.destination_hash[0] ^= 1;
                else if (value == "identity") message.reticulum_identity.identity_hash[0] ^= 1;
                else throw std::runtime_error("unknown commit mutation");
                runtime.links.commitIncoming(message, true, fixture_ms, Sender::send, &runtime.sender);
            }
            else if (operation == "CLEAR_HISTORY") runtime.store.clearAll();
            else if (operation == "STATUS")
            {
            }
            else if (operation == "QUIT")
            {
                runtime.report(operation, true);
                break;
            }
            else throw std::runtime_error("unknown operation");
            runtime.report(operation, ok);
            sys::Event* event = nullptr;
            while (sys::EventBus::subscribe(&event, 0)) delete event;
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    sys::Event* event = nullptr;
    while (sys::EventBus::subscribe(&event, 0)) delete event;
    sys::set_epoch_seconds_provider(nullptr);
    sys::set_millis_provider(nullptr);
    return result;
}
