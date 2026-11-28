#include "chat/domain/chat_model.h"
#include "chat/linux_mesh_worker.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/usecase/chat_service.h"
#include "local_tcp_relay_fixture.h"
#include "platform/linux/packet_radio.h"
#include "platform/ui/reticulum_group_keys.h"
#include "sys/event_bus.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <sys/mman.h>

namespace fs = std::filesystem;
using Worker = trailmate::linux_app::LinuxMeshWorker;
namespace keys = platform::ui::reticulum_group_keys;
using namespace std::chrono_literals;
struct SharedGroup
{
    std::atomic<bool> ready[2]{false, false};
    std::atomic<bool> complete[2]{false, false};
};
int endpoint(const fs::path& root, unsigned side, uint16_t port, unsigned key_size, SharedGroup& shared)
{
    const auto own = root / std::to_string(side);
    fs::create_directories(own);
    setenv("TRAIL_MATE_SETTINGS_ROOT", own.c_str(), 1);
    setenv("TRAIL_MATE_CACHE_ROOT", own.c_str(), 1);
    setenv("TRAIL_MATE_SD_ROOT", (own / "sd").c_str(), 1);
    setenv("TRAIL_MATE_GPS_AUTO_SERIAL", "0", 1);
    setenv("TRAIL_MATE_DEMO_WORLD", "0", 1);
    sys::EventBus::init(64);
    auto radio = platform::linux_runtime::make_unavailable_packet_radio("GROUP integration has no physical radio");
    Worker worker(0x1001 + side, radio.get(), nullptr, false);
    chat::MeshConfig config;
    config.reticulum_lora_enabled = false;
    config.reticulum_wifi_gateway_enabled = true;
    config.reticulum_interface_policy = chat::ReticulumInterfacePolicy::WifiGatewayOnly;
    config.reticulum_anonymous_peer = false;
    std::snprintf(config.reticulum_wifi_gateway_host, sizeof(config.reticulum_wifi_gateway_host), "127.0.0.1");
    config.reticulum_wifi_gateway_port = port;
    const uint8_t address[16]{0x51, 0x72, 0x93};
    const auto group = chat::makeReticulumDestinationIdentity(address);
    config.reticulum_groups[0].enabled = true;
    config.reticulum_groups[0].identity = group;
    std::strcpy(config.reticulum_groups[0].name, "Native GROUP");
    worker.applyProtocolConfig(chat::MeshProtocol::Reticulum, config);
    worker.setUserInfo(side ? "GROUP Bob" : "GROUP Alice", side ? "GB" : "GA");
    assert(worker.initialize());
    const auto deadline = std::chrono::steady_clock::now() + 12s;
    const auto wait_ready = [&]
    {
        while (!worker.isReady() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(2ms);
        assert(worker.isReady());
    };
    wait_ready();
    const auto missing = worker.sendTextToReticulumDestination(chat::ChannelId::PRIMARY, "must not send", 0, group);
    assert(!missing.ok && missing.failure == chat::MeshOperationFailure::ChannelKeyMissing && missing.msg_id == 0);
    keys::Secret key;
    key.size = static_cast<uint8_t>(key_size);
    for (size_t index = 0; index < key_size; ++index) key.bytes[index] = static_cast<uint8_t>(index + 17);
    assert(keys::save(address, key) == keys::Result::Ok);
    worker.applyConfig(config);
    wait_ready();
    shared.ready[side] = true;
    while ((!shared.ready[0] || !shared.ready[1]) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(2ms);
    assert(shared.ready[0] && shared.ready[1]);
    trailmate::linux_app::LinuxSqliteChatStore store;
    chat::ChatModel model;
    chat::ChatService service(model, worker, store, chat::MeshProtocol::Reticulum);
    chat::ConversationId conversation;
    conversation.protocol = chat::MeshProtocol::Reticulum;
    conversation.channel = chat::ChannelId::PRIMARY;
    conversation.reticulum_identity = group;
    const std::string own_text = side ? "GROUP Bob text" : "GROUP Alice text";
    const std::string peer_text = side ? "GROUP Alice text" : "GROUP Bob text";
    const auto sent = service.sendTextToConversationDetailed(conversation, own_text);
    assert(sent.ok && sent.msg_id && chat::sameReticulumDestinationHash(sent.reticulum_identity, group));
    bool sent_outcome = false, stored_incoming = false;
    while (std::chrono::steady_clock::now() < deadline)
    {
        worker.tick();
        service.processIncoming();
        Worker::Outcome outcome;
        while (worker.takeOutcome(outcome))
        {
            assert(outcome.status != chat::MessageStatus::Delivered);
            if (outcome.message == sent.msg_id)
            {
                assert(outcome.status == chat::MessageStatus::Sent && outcome.failure == chat::delivery::SendFailureKind::None);
                sent_outcome = true;
            }
        }
        const auto messages = store.loadRecent(conversation, 10);
        for (const auto& message : messages)
            if (message.text == peer_text)
            {
                assert(message.from && message.peer == 0 && message.status == chat::MessageStatus::Incoming &&
                       message.has_reticulum_lxmf_hash && !message.source_unverified &&
                       chat::sameReticulumDestinationHash(message.reticulum_identity, group));
                assert(store.hasReticulumLxmfMessageHash(message.reticulum_lxmf_hash));
                stored_incoming = true;
            }
        if (sent_outcome && stored_incoming) shared.complete[side] = true;
        sys::Event* event = nullptr;
        while (sys::EventBus::subscribe(&event, 0)) delete event;
        if (shared.complete[0] && shared.complete[1]) break;
        std::this_thread::sleep_for(2ms);
    }
    if (!sent_outcome || !stored_incoming || !shared.complete[0] || !shared.complete[1])
    {
        std::fprintf(stderr, "GROUP side=%u sent=%u incoming=%u shared=%u/%u id=%u root=%s\n", side, sent_outcome, stored_incoming,
                     shared.complete[0].load(), shared.complete[1].load(), sent.msg_id, own.c_str());
        for (const auto& line : worker.diagnosticLines()) std::fprintf(stderr, "%s\n", line.c_str());
        for (const auto& message : store.loadRecent(conversation, 10))
            std::fprintf(stderr, "row from=%u peer=%u status=%u text=%s\n", message.from, message.peer, unsigned(message.status), message.text.c_str());
    }
    assert(sent_outcome && stored_incoming && shared.complete[0] && shared.complete[1]);
    assert(keys::erase(address) == keys::Result::Ok);
    worker.applyConfig(config);
    wait_ready();
    const auto deleted = worker.sendTextToReticulumDestination(chat::ChannelId::PRIMARY, "must not send after delete", 0, group);
    assert(!deleted.ok && deleted.failure == chat::MeshOperationFailure::ChannelKeyMissing);
    const auto retained = store.loadRecent(conversation, 10);
    assert(retained.size() == 2);
    worker.shutdown();
    return 0;
}
int main(int argc, char** argv)
{
    assert(argc == 2);
    const unsigned key_size = static_cast<unsigned>(std::stoul(argv[1]));
    assert(key_size == 32 || key_size == 64);
    const auto root = fs::temp_directory_path() / ("trailmate-group-worker-" + std::to_string(getpid()));
    fs::create_directories(root);
    void* memory = mmap(nullptr, sizeof(SharedGroup), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    assert(memory != MAP_FAILED);
    auto* shared = new (memory) SharedGroup;
    const bool passed = tcp_test::pair([&](bool first, uint16_t port)
                                       { return endpoint(root, first ? 0U : 1U, port, key_size, *shared); },
                                       true);
    shared->~SharedGroup();
    munmap(memory, sizeof(SharedGroup));
    assert(root.parent_path() == fs::temp_directory_path());
    if (passed) fs::remove_all(root);
    assert(passed);
    std::puts("GROUP worker/TCP/SQLite key import, bilateral authenticated text, no delivery proof, deletion and retained history passed");
}
