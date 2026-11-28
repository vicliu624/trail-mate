#pragma once

#include "chat/linux_sqlite_chat_store.h"
#include "chat/ports/i_incoming_delivery_commit_port.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/chat_service.h"
#include "platform/linux/runtime_paths.h"
#include <sqlite3.h>

// Only the IMeshAdapter surface is forwarded here. The receive queue, commit
// implementation, ChatService, ledger and SQLite transaction remain actual.
class BusinessPort final : public chat::IMeshAdapter, public chat::IIncomingDeliveryCommitPort
{
  public:
    explicit BusinessPort(chat::lxmf::LxmfAdapter& adapter) : adapter_(adapter) {}
    bool sendText(chat::ChannelId, const std::string&, chat::MessageId*, chat::NodeId) override
    {
        throw std::runtime_error("unexpected business outbound text");
    }
    bool sendAppData(chat::ChannelId, uint32_t, const uint8_t*, size_t, chat::NodeId, bool, chat::MessageId, bool) override
    {
        throw std::runtime_error("unexpected business outbound data");
    }
    bool pollIncomingText(chat::MeshIncomingText* out) override { return adapter_.text_receive_queue_.pop(out); }
    bool pollIncomingData(chat::MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    void applyConfig(const chat::MeshConfig&) override {}
    chat::NodeId getNodeId() const override { return adapter_.identity_.nodeId(); }
    bool isReady() const override { return true; }
    chat::IIncomingDeliveryCommitPort* incomingDeliveryCommitPort() override { return this; }
    void commitIncomingText(const chat::MeshIncomingText& message, bool durable) override
    {
        if (durable) ++true_commits;
        else ++false_commits;
        adapter_.commitIncomingText(message, durable);
    }
    void commitIncomingText(const chat::MeshIncomingText& message, chat::IncomingDeliveryAcceptance acceptance) override
    {
        if (acceptance == chat::IncomingDeliveryAcceptance::Persistent) ++true_commits;
        else if (acceptance == chat::IncomingDeliveryAcceptance::Volatile) ++volatile_commits;
        else ++false_commits;
        adapter_.commitIncomingText(message, acceptance);
    }
    unsigned true_commits = 0, false_commits = 0;
    unsigned volatile_commits = 0;

  private:
    chat::lxmf::LxmfAdapter& adapter_;
};

static void executeSql(const char* sql)
{
    sqlite3* database = nullptr;
    if (sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &database) != SQLITE_OK)
        throw std::runtime_error("fault controller database open");
    const int result = sqlite3_exec(database, sql, nullptr, nullptr, nullptr);
    const std::string error = sqlite3_errmsg(database);
    sqlite3_close(database);
    if (result != SQLITE_OK) throw std::runtime_error(error);
}

static int countRows(const char* table)
{
    sqlite3* database = nullptr;
    if (sqlite3_open(platform::linux_runtime::sqlite_database_path().c_str(), &database) != SQLITE_OK)
        throw std::runtime_error("state controller database open");
    sqlite3_stmt* statement = nullptr;
    const std::string sql = std::string("SELECT COUNT(*) FROM ") + table;
    const bool prepared = sqlite3_prepare_v2(database, sql.c_str(), -1, &statement, nullptr) == SQLITE_OK;
    const int result = prepared && sqlite3_step(statement) == SQLITE_ROW ? sqlite3_column_int(statement, 0) : -1;
    sqlite3_finalize(statement);
    sqlite3_close(database);
    if (result < 0) throw std::runtime_error("state controller query");
    return result;
}

static void setStorageFault(const std::string& operation)
{
    executeSql("DROP TRIGGER IF EXISTS g03_message_failure; DROP TRIGGER IF EXISTS g03_hash_failure;");
    if (operation == "BUSINESS_FAIL" || operation == "BUSINESS_PRESSURE")
        executeSql("CREATE TRIGGER g03_message_failure BEFORE INSERT ON chat_messages "
                   "BEGIN SELECT RAISE(ABORT,'G03 message write failure'); END;");
    if (operation == "BUSINESS_HASH_FAIL")
        executeSql("CREATE TRIGGER g03_hash_failure BEFORE INSERT ON chat_reticulum_received_hashes "
                   "BEGIN SELECT RAISE(ABORT,'G03 dedup write failure'); END;");
}
