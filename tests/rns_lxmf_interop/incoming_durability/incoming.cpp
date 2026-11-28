#include "incoming_fixture.inc"

#include "business_ports.h"
#include "chat/infra/store/ram_store.h"
#include <memory>

static std::vector<uint8_t> unhex(const std::string& hex)
{
    if (hex.size() % 2) throw std::runtime_error("odd hex input");
    std::vector<uint8_t> result(hex.size() / 2);
    for (size_t i = 0; i < result.size(); ++i)
        result[i] = static_cast<uint8_t>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
    return result;
}

static void printHex(const uint8_t* data, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    if (!size) std::cout << '-';
    for (size_t i = 0; i < size; ++i) std::cout << digits[data[i] >> 4] << digits[data[i] & 15];
}

int main(int argc, char** argv)
{
    using namespace chat;
    using namespace chat::lxmf;
    try
    {
        if (argc != 2) throw std::runtime_error("expected isolated state root");
        const std::filesystem::path state_root(argv[1]);
        if (!state_root.is_absolute()) throw std::runtime_error("state root must be absolute");
        if (!platform::linux_runtime::configure_runtime_paths({state_root, state_root / "sd", state_root / "cache", state_root}))
            throw std::runtime_error("configure isolated store paths");
        if (platform::linux_runtime::sqlite_database_path().parent_path() != state_root)
            throw std::runtime_error("runtime environment overrides isolated state root");
        LxmfAdapter adapter;
        uint8_t link_id[16];
        for (size_t i = 0; i < 16; ++i) link_id[i] = static_cast<uint8_t>(i);
        runtime::LinkSessionSpec spec;
        spec.link_id = link_id;
        spec.destination = runtime::LocalDestinationKind::Delivery;
        spec.state = runtime::LinkState::Active;
        spec.interface_id = 1;
        spec.now_ms = clock_ms;
        auto* link_session = adapter.link_manager_.openSession(12, spec);
        if (!link_session || !link_session->incarnation) throw std::runtime_error("real Link incarnation creation");
        for (size_t i = 0; i < 64; ++i) link_session->derived_key[i] = static_cast<uint8_t>(i);
        BusinessPort business_port(adapter);
        trailmate::linux_app::LinuxSqliteChatStore store;
        size_t conversations = 0;
        store.loadConversationPage(0, 0, &conversations);
        ChatModel model;
        ChatService service(model, business_port, store, MeshProtocol::Reticulum);
        RamStore ram_store;
        ChatModel ram_model;
        ChatService ram_service(ram_model, business_port, ram_store, MeshProtocol::Reticulum);
        MeshIncomingText held;
        bool has_held = false;
        std::string line;
        while (std::getline(std::cin, line))
        {
            std::istringstream input(line);
            std::string operation, key_hex, source_hex, wire_hex;
            input >> operation;
            if (operation == "RAMSTATE")
            {
                size_t total = 0;
                ram_store.loadConversationPage(0, 0, &total);
                std::cout << "RAM " << business_port.volatile_commits << ' ' << total << ' '
                          << adapter.propagation_client_.syncHaveCount() << std::endl;
                continue;
            }
            if (operation == "WRONG_COMMIT")
            {
                if (!has_held) throw std::runtime_error("no held delivery");
                unsigned field = 0;
                input >> field;
                MeshIncomingText wrong = held;
                if (field == 0) wrong.reticulum_lxmf_hash[0] ^= 1;
                else if (field == 1) wrong.reticulum_identity.destination_hash[0] ^= 1;
                else if (field == 2) wrong.reticulum_identity.identity_hash[0] ^= 1;
                else if (field == 3) wrong.from ^= 1;
                else wrong.to ^= 1;
                adapter.interfaces_.frames.clear();
                adapter.commitIncomingText(wrong, true);
                adapter.pumpIncomingReceipts(true);
                std::cout << "WRONG " << adapter.interfaces_.frames.size() << ' '
                          << adapter.incoming_receipts_.size() << std::endl;
                continue;
            }
            if (operation == "SENDFAIL")
            {
                input >> adapter.interfaces_.fail_send;
                std::cout << "CONTROL " << adapter.interfaces_.fail_send << std::endl;
                continue;
            }
            if (operation == "REUSE")
            {
                const auto old_incarnation = link_session->incarnation;
                adapter.closeLinkSession(*link_session);
                if (!adapter.link_manager_.discardSession(*link_session)) throw std::runtime_error("discard old Link");
                link_session = adapter.link_manager_.openSession(12, spec);
                if (!link_session || link_session->incarnation <= old_incarnation) throw std::runtime_error("Link incarnation reuse");
                for (size_t i = 0; i < 64; ++i) link_session->derived_key[i] = static_cast<uint8_t>(i);
                std::cout << "LINK " << old_incarnation << ' ' << link_session->incarnation << ' '
                          << adapter.incoming_receipts_.size() << std::endl;
                continue;
            }
            if (operation == "TICK" || operation == "FRAMES")
            {
                if (operation == "TICK")
                {
                    uint32_t delta = 0;
                    input >> delta;
                    clock_ms += delta;
                    adapter.interfaces_.frames.clear();
                    adapter.pumpIncomingReceipts();
                }
                std::cout << "FRAMES " << adapter.interfaces_.frames.size();
                for (const auto& frame : adapter.interfaces_.frames)
                {
                    std::cout << ' ';
                    printHex(frame.data(), frame.size());
                }
                std::cout << " OWN " << adapter.incoming_receipts_.size() << ' ' << link_session->incarnation << ' '
                          << runtime::ResourceAdmissionLease::reservedBytes() << std::endl;
                adapter.interfaces_.frames.clear();
                continue;
            }
            if (operation == "RECOVER" || operation == "STATE" || operation == "BUSINESS_DRAIN")
            {
                if (operation != "STATE")
                {
                    setStorageFault("BUSINESS_OK");
                    service.processIncoming();
                    adapter.pumpIncomingReceipts(true);
                }
                std::cout << "STATE " << countRows("chat_messages") << ' '
                          << countRows("chat_reticulum_received_hashes") << ' '
                          << business_port.true_commits << ' ' << business_port.false_commits << ' '
                          << adapter.interfaces_.frames.size() << " OWN " << adapter.incoming_receipts_.size() << ' '
                          << link_session->incarnation << ' ' << runtime::ResourceAdmissionLease::reservedBytes() << std::endl;
                continue;
            }
            if (operation == "INFO")
            {
                uint8_t public_key[64];
                adapter.identity_.combinedPublicKey(public_key);
                std::cout << "INFO ";
                printHex(public_key, 64);
                std::cout << ' ';
                printHex(adapter.identity_.destinationHash(), 16);
                std::cout << std::endl;
                continue;
            }
            input >> key_hex >> source_hex >> wire_hex;
            const auto key = unhex(key_hex), source = unhex(source_hex), wire = unhex(wire_hex);
            if (key.size() != 64 || source.size() != 16) throw std::runtime_error("peer input size");
            std::memcpy(adapter.author.destination_hash, source.data(), 16);
            std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
            uint8_t identity_hash[32];
            reticulum::fullHash(key.data(), key.size(), identity_hash);
            std::memcpy(adapter.author.identity_hash, identity_hash, 16);
            adapter.author.node_id = reticulum::nodeIdFromDestinationHash(source.data());
            adapter.destination_registry_.upsertDestination(source.data()) = adapter.author;
            adapter.interfaces_.frames.clear();
            const bool business = operation.rfind("BUSINESS_", 0) == 0;
            if (business) setStorageFault(operation);
            reticulum::ParsedPacket packet;
            if (!reticulum::parsePacket(wire.data(), wire.size(), &packet)) throw std::runtime_error("packet parse");
            const auto before = adapter.text_receive_queue_.size();
            uint8_t packet_hash[32];
            reticulum::computePacketHash(wire.data(), wire.size(), packet_hash);
            // Seed the same actual packet filter state as radio ingress. This
            // does not claim to run the complete outer radio dispatcher.
            adapter.path_manager_.rememberPacket(packet_hash, millis(), 96);
            const bool handled = packet.destination_type == reticulum::DestinationType::Link
                                     ? adapter.handleLinkDataPacket(*link_session, wire.data(), wire.size(), packet)
                                     : adapter.handleDataPacket(wire.data(), wire.size(), packet);
            // Production runtime also culls completed resource slots. Running
            // the actual cull here proves deferred receipts own no borrowed
            // transfer buffer or admission lease after this point.
            adapter.link_manager_.cullResources(*link_session, millis(), {60000});
            const auto after = adapter.text_receive_queue_.size();
            const auto proofs_before_commit = adapter.interfaces_.frames.size();
            MeshIncomingText message;
            bool popped = false;
            if (operation == "COMMIT_FALSE" || operation == "COMMIT_TRUE" || operation == "STORE_DEFER")
            {
                popped = adapter.text_receive_queue_.pop(&message);
                if (!popped) throw std::runtime_error("missing business message");
                held = message;
                has_held = true;
                if (operation != "STORE_DEFER") adapter.commitIncomingText(message, operation == "COMMIT_TRUE");
            }
            if (business)
            {
                if (operation == "BUSINESS_RAM") ram_service.processIncoming();
                else service.processIncoming();
            }
            // The actual lifecycle callback does no carrier I/O. This is the
            // next explicit mesh-task receipt pump, not a substituted proof.
            adapter.pumpIncomingReceipts(true);
            std::cout << "RX " << handled << ' ' << before << ' ' << after << ' ' << popped << ' '
                      << proofs_before_commit << ' ' << adapter.interfaces_.frames.size();
            for (const auto& frame : adapter.interfaces_.frames)
            {
                std::cout << ' ';
                printHex(frame.data(), frame.size());
            }
            std::cout << " DB " << countRows("chat_messages") << ' '
                      << countRows("chat_reticulum_received_hashes") << ' '
                      << business_port.true_commits << ' ' << business_port.false_commits << ' '
                      << adapter.path_manager_.isDuplicatePacket(packet_hash) << " OWN "
                      << adapter.incoming_receipts_.size() << ' ' << link_session->incarnation << ' '
                      << runtime::ResourceAdmissionLease::reservedBytes();
            std::cout << std::endl;
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 4;
    }
}
