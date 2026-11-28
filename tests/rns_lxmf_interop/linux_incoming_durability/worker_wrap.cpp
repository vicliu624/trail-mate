#include "worker_wrap.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "chat/linux_reticulum_links.h"
#include "chat/linux_reticulum_network.h"
#include "platform/linux/runtime_paths.h"
#include "worker_commit_symbol.h"
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <sqlite3.h>
#include <stdexcept>

using Links = trailmate::linux_app::LinuxReticulumLinks;
namespace incoming_worker_test
{
namespace
{
std::mutex mutex;
std::condition_variable changed;
Snapshot observed;
Links* queue_owner = nullptr;
bool armed = false, released = false, fail_proofs = false;
struct SenderPort
{
    Links::Sender send;
    void* context;
    const chat::MeshIncomingText& message;
};
bool persistent(const uint8_t hash[32])
{
    sqlite3* database = nullptr;
    const int opened = sqlite3_open_v2(platform::linux_runtime::sqlite_database_path().c_str(), &database, SQLITE_OPEN_READONLY, nullptr);
    sqlite3_stmt* statement = nullptr;
    bool found = false;
    if (opened == SQLITE_OK && sqlite3_prepare_v2(database, "SELECT 1 FROM chat_reticulum_received_hashes WHERE lxmf_hash=?1", -1, &statement, nullptr) == SQLITE_OK &&
        sqlite3_bind_blob(statement, 1, hash, 32, SQLITE_STATIC) == SQLITE_OK)
        found = sqlite3_step(statement) == SQLITE_ROW;
    sqlite3_finalize(statement);
    if (database) sqlite3_close(database);
    return found;
}
bool send(void* context, const uint8_t* bytes, size_t size)
{
    auto& port = *static_cast<SenderPort*>(context);
    chat::reticulum::ParsedPacket packet;
    if (!chat::reticulum::parsePacket(bytes, size, &packet)) throw std::runtime_error("invalid production proof frame");
    const bool proof = packet.packet_type == chat::reticulum::PacketType::Proof &&
                       (packet.context == uint8_t(chat::reticulum::PacketContext::None) || packet.context == uint8_t(chat::reticulum::PacketContext::ResourcePrf));
    if (proof)
    {
        const bool committed = persistent(port.message.reticulum_lxmf_hash);
        std::lock_guard<std::mutex> lock(mutex);
        if (!committed) ++observed.proof_before_commit;
        if (fail_proofs)
        {
            ++observed.failed_proofs;
            return false;
        }
    }
    return port.send && port.send(port.context, bytes, size);
}
} // namespace
void arm()
{
    std::lock_guard<std::mutex> lock(mutex);
    if (armed || observed.blocked) throw std::runtime_error("commit latch already armed");
    armed = true;
    released = false;
}
void release()
{
    std::lock_guard<std::mutex> lock(mutex);
    released = true;
    changed.notify_all();
}
void waitBlocked()
{
    std::unique_lock<std::mutex> lock(mutex);
    if (!changed.wait_for(lock, std::chrono::seconds(5), []
                          { return observed.blocked; }))
        throw std::runtime_error("actual worker did not reach the commit latch");
}
void failProofs(bool value)
{
    std::lock_guard<std::mutex> lock(mutex);
    fail_proofs = value;
}
Snapshot snapshot()
{
    std::lock_guard<std::mutex> lock(mutex);
    return observed;
}
} // namespace incoming_worker_test

extern "C" void actualIncomingCommit(Links*, const chat::MeshIncomingText&, bool, uint32_t, Links::Sender, void*) asm("__real_" INCOMING_COMMIT_SYMBOL);
extern "C" void observedIncomingCommit(Links*, const chat::MeshIncomingText&, bool, uint32_t, Links::Sender, void*) asm("__wrap_" INCOMING_COMMIT_SYMBOL);
extern "C" void observedIncomingCommit(Links* links, const chat::MeshIncomingText& message, bool durable,
                                       uint32_t now, Links::Sender sender, void* context)
{
    using namespace incoming_worker_test;
    bool first_owner;
    {
        std::unique_lock<std::mutex> lock(mutex);
        // The worker calls the radio Links owner first and the network owner
        // second. Observe only the former as the queue consumption boundary;
        // counting both would falsely double the actual queue length.
        if (!queue_owner) queue_owner = links;
        first_owner = links == queue_owner;
        if (first_owner)
        {
            Commit entry;
            std::memcpy(entry.hash.data(), message.reticulum_lxmf_hash, entry.hash.size());
            entry.durable = durable;
            observed.dequeued.push_back(entry);
            if (armed)
            {
                armed = false;
                observed.blocked = true;
                changed.notify_all();
                if (!changed.wait_for(lock, std::chrono::seconds(10), []
                                      { return released; }))
                    throw std::runtime_error("test did not release the commit latch");
                observed.blocked = false;
            }
        }
    }
    // Sender ownership is synchronous in commitIncoming/acknowledge. This
    // stack port is never retained. All actual arguments pass through intact.
    SenderPort port{sender, context, message};
    actualIncomingCommit(links, message, durable, now, send, &port);
    if (first_owner)
    {
        std::lock_guard<std::mutex> lock(mutex);
        ++observed.returned;
    }
}

using Network = trailmate::linux_app::LinuxReticulumNetwork;
extern "C" void actualNetworkTick(Network*, uint32_t, uint32_t) asm("__real_" INCOMING_NETWORK_TICK_SYMBOL);
extern "C" void observedNetworkTick(Network*, uint32_t, uint32_t) asm("__wrap_" INCOMING_NETWORK_TICK_SYMBOL);
extern "C" void observedNetworkTick(Network* network, uint32_t now, uint32_t utc)
{
    actualNetworkTick(network, now, utc);
    // Snapshot is read on its owning production thread, only after the real
    // tick returns. The test command thread receives a synchronized copy.
    const auto value = network->snapshot();
    std::lock_guard<std::mutex> lock(incoming_worker_test::mutex);
    auto& target = incoming_worker_test::observed;
    ++target.ticks;
    target.received = 0;
    for (size_t index = 0; index < value.tcp.count; ++index) target.received += value.tcp.endpoints[index].received;
    target.pending = value.links.pending_incoming;
}
