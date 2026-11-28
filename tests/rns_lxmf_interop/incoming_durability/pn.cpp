#include "incoming_fixture.inc"

#include "business_ports.h"
#include "chat/infra/store/ram_store.h"

static std::vector<uint8_t> unhex(const std::string& hex)
{
    if (hex.size() % 2) throw std::runtime_error("odd hex input");
    std::vector<uint8_t> bytes(hex.size() / 2);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<uint8_t>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
    return bytes;
}

static void printHex(const uint8_t* bytes, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) std::cout << digits[bytes[i] >> 4] << digits[bytes[i] & 15];
}

int main(int argc, char** argv)
{
    using namespace chat;
    using namespace chat::lxmf;
    try
    {
        if (argc != 2) throw std::runtime_error("expected isolated state root");
        const std::filesystem::path state_root(argv[1]);
        if (!state_root.is_absolute() ||
            !platform::linux_runtime::configure_runtime_paths({state_root, state_root / "sd", state_root / "cache", state_root}) ||
            platform::linux_runtime::sqlite_database_path().parent_path() != state_root)
            throw std::runtime_error("isolated store paths");
        LxmfAdapter adapter;
        uint8_t link_id[16];
        for (size_t i = 0; i < 16; ++i) link_id[i] = static_cast<uint8_t>(i);
        runtime::LinkSessionSpec spec;
        spec.link_id = link_id;
        spec.destination = runtime::LocalDestinationKind::Propagation;
        spec.state = runtime::LinkState::Active;
        spec.interface_id = 1;
        spec.now_ms = clock_ms;
        auto* session = adapter.link_manager_.openSession(12, spec);
        const auto configure_session = [&]()
        {
            if (!session || !session->incarnation) throw std::runtime_error("real Link incarnation");
            session->remote_identity_known = true;
            for (size_t i = 0; i < 16; ++i) session->remote_identity_hash[i] = static_cast<uint8_t>(0x80 + i);
            for (size_t i = 0; i < 64; ++i) session->derived_key[i] = static_cast<uint8_t>(i);
        };
        configure_session();
        BusinessPort port(adapter);
        trailmate::linux_app::LinuxSqliteChatStore store;
        size_t conversations = 0;
        store.loadConversationPage(0, 0, &conversations);
        ChatModel model, ram_model;
        ChatService service(model, port, store, MeshProtocol::Reticulum);
        RamStore ram_store;
        ChatService ram_service(ram_model, port, ram_store, MeshProtocol::Reticulum);
        MeshIncomingText held;
        bool has_held = false;
        uint32_t request_sequence = 0;
        const auto print_state = [&]()
        {
            const auto& state = adapter.propagation_client_.state();
            size_t ram_conversations = 0;
            ram_store.loadConversationPage(0, 0, &ram_conversations);
            std::cout << "STATE " << adapter.text_receive_queue_.size() << ' '
                      << adapter.incoming_receipts_.size() << ' ' << state.pending_deliveries.size() << ' '
                      << state.sync_haves.size() << ' ' << static_cast<unsigned>(state.sync_stage) << ' '
                      << countRows("chat_messages") << ' ' << countRows("chat_reticulum_received_hashes") << ' '
                      << port.true_commits << ' ' << port.false_commits << ' ' << port.volatile_commits << ' '
                      << ram_conversations << ' ' << session->incarnation << ' '
                      << session->pending_requests.size() << ' ' << runtime::ResourceAdmissionLease::reservedBytes() << ' '
                      << adapter.interfaces_.frames.size();
            for (const auto& frame : adapter.interfaces_.frames)
            {
                std::cout << ' ';
                printHex(frame.data(), frame.size());
            }
            std::cout << std::endl;
            adapter.interfaces_.frames.clear();
        };
        std::string line;
        while (std::getline(std::cin, line))
        {
            std::istringstream input(line);
            std::string operation;
            input >> operation;
            if (operation == "INFO")
            {
                uint8_t key[64];
                adapter.identity_.combinedPublicKey(key);
                std::cout << "INFO ";
                printHex(key, sizeof(key));
                std::cout << ' ';
                printHex(adapter.identity_.destinationHash(), 16);
                std::cout << std::endl;
                continue;
            }
            if (operation == "DOWNLOAD")
            {
                std::string key_hex, source_hex, response_hex;
                input >> key_hex >> source_hex >> response_hex;
                const auto key = unhex(key_hex), source = unhex(source_hex), response = unhex(response_hex);
                if (key.size() != 64 || source.size() != 16) throw std::runtime_error("author size");
                adapter.propagation_client_.finishSyncFailed(adapter.currentTimestampSeconds());
                adapter.pumpIncomingReceipts(true);
                std::memcpy(adapter.author.destination_hash, source.data(), 16);
                std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
                uint8_t identity_hash[32];
                reticulum::fullHash(key.data(), key.size(), identity_hash);
                std::memcpy(adapter.author.identity_hash, identity_hash, 16);
                adapter.author.node_id = reticulum::nodeIdFromDestinationHash(source.data());
                adapter.destination_registry_.upsertDestination(source.data()) = adapter.author;
                auto& state = adapter.propagation_client_.state();
                state.has_active_node = true;
                for (size_t i = 0; i < 16; ++i) state.active_node_hash[i] = static_cast<uint8_t>(0x20 + i);
                uint8_t request_id[16] = {1};
                request_id[1] = static_cast<uint8_t>(++request_sequence);
                auto* pending = adapter.link_manager_.queuePendingRequest(*session, request_id, 16, millis(), true);
                runtime::ResourceStorage<uint8_t> storage;
                runtime::ResourceAdmissionLease owner;
                if (!pending || !storage.assign(response.data(), response.data() + response.size()) ||
                    !owner.acquire(session->link_id, response.size() + 1, 0) ||
                    !adapter.link_manager_.markPendingResourceResponseReady(*session, request_id, 16,
                                                                            std::move(storage), 0, response.size(), std::move(owner)))
                    throw std::runtime_error("actual pending resource response");
                adapter.propagation_client_.markSyncRequestSent(request_id, runtime::PropagationSyncStage::Downloading);
                adapter.processPropagationSyncResponse(*session);
            }
            else if (operation.rfind("BUSINESS_", 0) == 0 || operation == "RECOVER")
            {
                setStorageFault(operation == "RECOVER" ? "BUSINESS_OK" : operation);
                if (operation == "BUSINESS_RAM") ram_service.processIncoming();
                else service.processIncoming();
                adapter.pumpIncomingReceipts(true);
                adapter.processPropagationSyncResponse(*session);
            }
            else if (operation == "HOLD" || operation == "COMMIT_FALSE" || operation == "COMMIT_TRUE")
            {
                if (operation != "COMMIT_TRUE" || !has_held)
                {
                    if (!adapter.text_receive_queue_.pop(&held)) throw std::runtime_error("no queued message");
                    has_held = true;
                }
                if (operation != "HOLD") adapter.commitIncomingText(held, operation == "COMMIT_TRUE");
                adapter.pumpIncomingReceipts(true);
                adapter.processPropagationSyncResponse(*session);
            }
            else if (operation == "WRONG_COMMIT")
            {
                if (!has_held) throw std::runtime_error("no held message");
                unsigned field = 0;
                input >> field;
                MeshIncomingText wrong = held;
                if (field == 0) wrong.reticulum_lxmf_hash[0] ^= 1;
                else if (field == 1) wrong.reticulum_identity.destination_hash[0] ^= 1;
                else if (field == 2) wrong.reticulum_identity.identity_hash[0] ^= 1;
                else if (field == 3) wrong.from ^= 1;
                else if (field == 4) wrong.to ^= 1;
                else wrong.source_unverified = !wrong.source_unverified;
                adapter.commitIncomingText(wrong, true);
                adapter.pumpIncomingReceipts(true);
            }
            else if (operation == "WRONG_CONTEXT")
            {
                unsigned field = 0;
                input >> field;
                auto& state = adapter.propagation_client_.state();
                if (field == 0) state.active_node_hash[0] ^= 1;
                else if (field == 1) state.sync_request_id[0] ^= 1;
                else session->remote_identity_hash[0] ^= 1;
                adapter.pumpIncomingReceipts(true);
            }
            else if (operation == "REUSE")
            {
                adapter.closeLinkSession(*session);
                if (!adapter.link_manager_.discardSession(*session)) throw std::runtime_error("discard old Link");
                session = adapter.link_manager_.openSession(12, spec);
                configure_session();
                adapter.pumpIncomingReceipts(true);
            }
            else if (operation == "TICK")
            {
                uint32_t delta = 0;
                input >> delta;
                clock_ms += delta;
                adapter.pumpIncomingReceipts(true);
                adapter.processPropagationSyncResponse(*session);
            }
            else if (operation == "SENDFAIL") input >> adapter.interfaces_.fail_send;
            else if (operation != "STATE") throw std::runtime_error("unknown PN control");
            print_state();
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 4;
    }
}
