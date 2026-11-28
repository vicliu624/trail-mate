#include "chat/infra/mesh_incoming_queue.h"
#include "chat/infra/store/ram_store.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/ports/i_incoming_delivery_commit_port.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/chat_service.h"
#include "platform/linux/runtime_paths.h"

#include <cassert>
#include <iostream>
#include <sqlite3.h>

class AcceptanceAdapter final : public chat::IMeshAdapter, public chat::IIncomingDeliveryCommitPort
{
  public:
    bool sendText(chat::ChannelId, const std::string&, chat::MessageId*, chat::NodeId) override { return false; }
    bool sendAppData(chat::ChannelId, uint32_t, const uint8_t*, size_t, chat::NodeId, bool, chat::MessageId, bool) override { return false; }
    bool pollIncomingText(chat::MeshIncomingText* out) override { return queue.pop(out); }
    bool pollIncomingData(chat::MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    void applyConfig(const chat::MeshConfig&) override {}
    chat::NodeId getNodeId() const override { return 0x5566; }
    bool isReady() const override { return true; }
    chat::IIncomingDeliveryCommitPort* incomingDeliveryCommitPort() override { return this; }
    void commitIncomingText(const chat::MeshIncomingText&, bool accepted) override { legacy.push_back(accepted); }
    void commitIncomingText(const chat::MeshIncomingText&, chat::IncomingDeliveryAcceptance acceptance) override { outcomes.push_back(acceptance); }
    chat::infra::IncomingTextQueue<12> queue;
    std::vector<bool> legacy;
    std::vector<chat::IncomingDeliveryAcceptance> outcomes;
};

class FailingRamStore final : public chat::RamStore
{
  public:
    bool fail = true;
    bool appendIncomingDurably(const chat::ChatMessage& message) override
    {
        if (fail) return false;
        append(message);
        return true;
    }
};

static chat::MeshIncomingText incoming(uint8_t id)
{
    chat::MeshIncomingText message;
    message.from = 0x1122;
    message.to = 0x5566;
    message.msg_id = id;
    message.timestamp = 1794480000;
    message.text = "typed acceptance " + std::to_string(id);
    message.has_reticulum_lxmf_hash = true;
    std::memset(message.reticulum_lxmf_hash, id, 32);
    uint8_t destination[16], identity[16];
    std::memset(destination, 3, 16);
    std::memset(identity, 4, 16);
    message.reticulum_identity = chat::makeReticulumPeerIdentity(destination, identity);
    return message;
}

static void deliver(AcceptanceAdapter& adapter, chat::ChatService& service, const chat::MeshIncomingText& message)
{
    assert(adapter.queue.push(message, chat::infra::IncomingQueuePriority::P0Critical));
    service.processIncoming();
}

int main(int argc, char** argv)
{
    using namespace chat;
    assert(argc == 2);
    const std::filesystem::path state_root(argv[1]);
    assert(state_root.is_absolute());
    assert(platform::linux_runtime::configure_runtime_paths({state_root, state_root / "sd", state_root / "cache", state_root}));
    assert(platform::linux_runtime::sqlite_database_path().parent_path() == state_root);
    RamStore ram;
    assert(ram.persistenceCapability() == ChatStorePersistence::Volatile);
    AcceptanceAdapter volatile_adapter;
    ChatModel volatile_model;
    ChatService volatile_service(volatile_model, volatile_adapter, ram, MeshProtocol::Reticulum);
    deliver(volatile_adapter, volatile_service, incoming(1));
    assert(ram.hasReticulumLxmfMessageHash(incoming(1).reticulum_lxmf_hash));
    assert(volatile_adapter.outcomes == std::vector<IncomingDeliveryAcceptance>{IncomingDeliveryAcceptance::Volatile});
    deliver(volatile_adapter, volatile_service, incoming(1));
    assert(volatile_adapter.outcomes.size() == 2 && volatile_adapter.outcomes.back() == IncomingDeliveryAcceptance::Volatile);
    assert(volatile_adapter.legacy.empty());

    FailingRamStore failing;
    AcceptanceAdapter failed_adapter;
    ChatModel failed_model;
    ChatService failed_service(failed_model, failed_adapter, failing, MeshProtocol::Reticulum);
    for (uint8_t id = 10; id < 20; ++id) deliver(failed_adapter, failed_service, incoming(id));
    assert(failed_adapter.outcomes == std::vector<IncomingDeliveryAcceptance>(2, IncomingDeliveryAcceptance::Rejected));
    failing.fail = false;
    // Deferred entries retain their original protocol across a UI selection.
    failed_service.setActiveProtocol(MeshProtocol::Meshtastic);
    for (unsigned i = 0; i < 8; ++i) failed_service.processIncoming();
    assert(failed_adapter.outcomes.size() == 10 && failed_adapter.legacy.empty());
    for (size_t i = 2; i < 10; ++i) assert(failed_adapter.outcomes[i] == IncomingDeliveryAcceptance::Volatile);

    AcceptanceAdapter other_adapter;
    ChatModel other_model;
    RamStore other_store;
    ChatService other_service(other_model, other_adapter, other_store, MeshProtocol::Meshtastic);
    deliver(other_adapter, other_service, incoming(30));
    assert(other_adapter.outcomes.empty() && other_adapter.legacy == std::vector<bool>{true});

    trailmate::linux_app::LinuxSqliteChatStore disk;
    assert(disk.persistenceCapability() == ChatStorePersistence::Persistent);
    disk.clearAll();
    AcceptanceAdapter disk_adapter;
    ChatModel disk_model;
    ChatService disk_service(disk_model, disk_adapter, disk, MeshProtocol::Reticulum);
    deliver(disk_adapter, disk_service, incoming(100));
    deliver(disk_adapter, disk_service, incoming(100));
    assert(disk_adapter.outcomes == std::vector<IncomingDeliveryAcceptance>(2, IncomingDeliveryAcceptance::Persistent));
    sqlite3* database = nullptr;
    assert(sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &database) == SQLITE_OK);
    assert(sqlite3_exec(database, "CREATE TRIGGER g03_acceptance_failure BEFORE INSERT ON chat_reticulum_received_hashes "
                                  "BEGIN SELECT RAISE(ABORT,'G03 dedup failure'); END;",
                        nullptr, nullptr, nullptr) == SQLITE_OK);
    deliver(disk_adapter, disk_service, incoming(101));
    assert(disk_adapter.outcomes.size() == 2 && !disk.hasReticulumLxmfMessageHash(incoming(101).reticulum_lxmf_hash));
    assert(sqlite3_exec(database, "DROP TRIGGER g03_acceptance_failure;", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(database);
    disk_service.processIncoming();
    assert(disk_adapter.outcomes.size() == 3 && disk_adapter.outcomes.back() == IncomingDeliveryAcceptance::Persistent);
    assert(disk.hasReticulumLxmfMessageHash(incoming(101).reticulum_lxmf_hash));
    std::cout << "actual ChatService volatile, duplicate, rejection, retry, protocol isolation and SQLite persistent acceptance passed\n";
}
