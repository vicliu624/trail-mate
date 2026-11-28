#include "chat/domain/chat_types.h"
#include "chat/domain/reticulum_network_config.h"
#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include <cassert>
#include <iostream>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#define LWIP_IPV6 1
#include "carrier_types.inc"
using InterfaceKind = chat::reticulum::interfaces::InterfaceKind;
using RxPacket = chat::reticulum::interfaces::RxPacket;
using chat::RxMeta;
using chat::RxOrigin;
void fillTimestamp(RxMeta* out);
bool isPriorityRxFrame(const uint8_t*, size_t);
#include "gateway_fixture.inc"
void fillTimestamp(RxMeta* out)
{
    out->rx_timestamp_ms = ::now;
}
#include "queue_actual.inc"
std::vector<uint8_t> auto_datagram;
bool auto_pending = false;
in6_addr auto_source{};
int lwip_recvfrom(int, void* output, size_t capacity, int, sockaddr* source, socklen_t* source_size)
{
    if (!auto_pending) return -1;
    auto_pending = false;
    const auto size = std::min(capacity, auto_datagram.size());
    std::memcpy(output, auto_datagram.data(), size);
    auto* address = reinterpret_cast<sockaddr_in6*>(source);
    *address = {};
    address->sin6_family = AF_INET6;
    address->sin6_addr = auto_source;
    address->sin6_scope_id = 1;
    *source_size = sizeof(sockaddr_in6);
    return static_cast<int>(size);
}
#include "auto_fixture.inc"
#include "proof_fixture.inc"

int main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string public_hex, hash_hex, first_hex, final_hex, first_wire_hex, final_wire_hex;
        unsigned pending = 0, mode = 0;
        input >> public_hex >> hash_hex >> first_hex >> final_hex >> pending >> mode >> first_wire_hex >> final_wire_hex;
        const auto public_key = bytes(public_hex), hash = bytes(hash_hex), first = bytes(first_hex), final = bytes(final_hex);
        const auto first_wire = bytes(first_wire_hex), final_wire = bytes(final_wire_hex);
        if (public_key.size() != 32 || hash.size() != 32 || mode > 2) return 2;
        ::now = 2000;
        WifiGatewayReticulumInterface sender, receiver;
        chat::reticulum::NetworkInterfaceConfig config;
        config.type = chat::reticulum::NetworkInterfaceType::TcpClient;
        config.enabled = true;
        std::strcpy(config.target_host, "proof.example.invalid");
        if (mode == 1)
        {
            std::strcpy(config.access.network_name, "trail-proof");
            std::strcpy(config.access.passphrase, "reference-ifac-proof");
            config.access.ifac_size_bits = 512;
        }
        sender.applyConfig(&config, true, 32);
        receiver.applyConfig(&config, true, 32);
        sender.selected_ = receiver.selected_ = true;
        sender.markSocketOnline();
        receiver.markSocketOnline();
        AutoReticulumInterface auto_receiver;
        auto_source = {};
        reinterpret_cast<uint8_t*>(&auto_source)[0] = 0xfe;
        reinterpret_cast<uint8_t*>(&auto_source)[1] = 0x80;
        reinterpret_cast<uint8_t*>(&auto_source)[15] = 1;
        auto_receiver.peers_[0].active = true;
        auto_receiver.peers_[0].interface_id = 16;
        auto_receiver.peers_[0].scope_id = 1;
        std::memcpy(auto_receiver.peers_[0].address, &auto_source, 16);
        chat::lxmf::LxmfAdapter adapter;
        const uint8_t remote_destination[16]{0x66};
        if (pending) adapter.delivery_attempt_ledger_.noteDirectPacketReceipt(hash.data(), remote_destination, public_key.data(), 99, 1, 4);
        if (pending > 1)
        {
            std::string second_hash_hex;
            input >> second_hash_hex;
            const auto second_hash = bytes(second_hash_hex);
            assert(second_hash.size() == 32);
            adapter.delivery_attempt_ledger_.noteDirectPacketReceipt(second_hash.data(), remote_destination, public_key.data(), 100, 1, 4);
        }
        const auto receive = [&](const std::vector<uint8_t>& raw, const std::vector<uint8_t>& oracle_wire)
        {
            ::now += 10;
            RxPacket received;
            if (mode == 2)
            {
                assert(raw == oracle_wire);
                auto_datagram = oracle_wire;
                auto_pending = true;
                assert(auto_receiver.pollPacket(&received));
                assert(received.interface_id == 16 && received.interface_kind == InterfaceKind::Auto);
            }
            else
            {
                assert(sender.sendPacket(raw.data(), raw.size()));
                assert(sender.client_.written == oracle_wire);
                receiver.client_.incoming = oracle_wire;
                receiver.client_.read_at = 0;
                assert(receiver.pollPacket(&received));
                assert(received.interface_id == 32 && received.interface_kind == InterfaceKind::WifiGateway);
            }
            assert(received.len == raw.size() && !std::memcmp(received.data, raw.data(), raw.size()));
            chat::reticulum::ParsedPacket packet;
            assert(chat::reticulum::parsePacket(received.data, received.len, &packet));
            const bool admitted = adapter.shouldProcessWifiIngressPacket(packet, {});
            const bool handled = admitted && adapter.handleProofPacket(received.data, received.len, packet, received.interface_kind);
            return std::pair<bool, bool>{admitted, handled};
        };
        const auto first_result = receive(first, first_wire);
        const auto after_first = adapter.delivery_attempt_ledger_.size();
        const auto final_result = receive(final, final_wire);
        const auto replay = receive(final, final_wire);
        std::cout << "{\"first_admitted\":" << first_result.first << ",\"first_handled\":" << first_result.second
                  << ",\"pending_after_first\":" << after_first << ",\"final_admitted\":" << final_result.first
                  << ",\"final_handled\":" << final_result.second << ",\"delivered\":" << adapter.delivery_notifier_.count
                  << ",\"message_id\":" << adapter.delivery_notifier_.last << ",\"pending\":" << adapter.delivery_attempt_ledger_.size()
                  << ",\"replay_admitted\":" << replay.first << "}\n";
    }
}
