// Software radio/socket ports surround the actual carrier and IFAC methods.
#include "chat/domain/chat_types.h"
#include "chat/domain/reticulum_network_config.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include "platform/esp/arduino_common/chat/infra/reticulum/interface_access.h"
#include "platform/esp/arduino_common/chat/infra/rnode/rnode_adapter.h"
#include "platform/esp/common/reticulum_runtime_compat.h"
#include "platform/ui/wifi_access_runtime.h"
#include "sys/ringbuf.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <vector>

static uint32_t clock_ms = 1000;
namespace sys
{
uint32_t millis_now() { return clock_ms; }
uint32_t uptime_seconds_now() { return clock_ms / 1000; }
uint32_t epoch_seconds_now() { return 1794441600; }
} // namespace sys
namespace platform::esp::common::reticulum_runtime
{
int Console::printf(const char*, ...) { return 0; }
void Console::println(const char*) {}
Console& console()
{
    static Console instance;
    return instance;
}
uint32_t monotonic_millis() { return clock_ms; }
} // namespace platform::esp::common::reticulum_runtime
namespace platform::ui::wifi_access
{
TrafficBudget traffic_budget(Client, Priority, const uint8_t*, AccessKind)
{
    TrafficBudget result;
    result.allow_write = true;
    result.tx_byte_budget = 65535;
    return result;
}
} // namespace platform::ui::wifi_access
static std::vector<uint8_t> udp_tx, udp_rx;
static unsigned closed_sockets = 0, parser_calls = 0;
static int lwip_close(int)
{
    ++closed_sockets;
    return 0;
}
static int lwip_sendto(int, const void* data, size_t size, int, const sockaddr*, socklen_t)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    udp_tx.assign(bytes, bytes + size);
    return static_cast<int>(size);
}
static int lwip_recvfrom(int, void* data, size_t capacity, int, sockaddr* address, socklen_t*)
{
    if (udp_rx.empty()) return -1;
    auto* source = reinterpret_cast<sockaddr_in6*>(address);
    *source = {};
    source->sin6_family = AF_INET6;
    source->sin6_addr.s6_addr[15] = 1;
    source->sin6_scope_id = 1;
    const size_t size = std::min(capacity, udp_rx.size());
    std::memcpy(data, udp_rx.data(), size);
    udp_rx.clear();
    return static_cast<int>(size);
}
#define TRAIL_MATE_RETICULUM_WIFI_CLIENT_AVAILABLE 1
#define LWIP_IPV6 1
namespace chat::reticulum::interfaces
{
static const char* boolLabel(bool value) { return value ? "yes" : "no"; }
static void copyHost(char* out, size_t size, const char* text)
{
    std::snprintf(out, size, "%s", text ? text : "");
}
static void fillTimestamp(chat::RxMeta* meta) { meta->rx_timestamp_ms = millis(); }
// Only the socket peer/readiness setup below accesses private environment
// state. The owner/codec/packet declarations and all tested methods are real.
#define private public
// The first fragment declares the common packet types used by Auto.
// clang-format off
#include "carrier_lora_decl.inc"
#include "carrier_auto_decl.inc"
// clang-format on
#undef private
#include "carrier_actual.inc"
} // namespace chat::reticulum::interfaces
static std::vector<uint8_t> unhex(const std::string& text)
{
    if (text == "-") return {};
    assert(text.size() % 2 == 0);
    std::vector<uint8_t> bytes;
    for (size_t i = 0; i < text.size(); i += 2) bytes.push_back(static_cast<uint8_t>(std::stoul(text.substr(i, 2), nullptr, 16)));
    return bytes;
}
static void hex(const uint8_t* bytes, size_t size)
{
    if (!size)
    {
        std::cout << '-';
        return;
    }
    const char* digits = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) std::cout << digits[bytes[i] >> 4] << digits[bytes[i] & 15];
}
static void parse(const uint8_t* bytes, size_t size)
{
    ++parser_calls;
    chat::reticulum::ParsedPacket packet;
    (void)chat::reticulum::parsePacket(bytes, size, &packet);
}
int main()
{
    namespace i = chat::reticulum::interfaces;
    namespace r = chat::reticulum;
    std::string line;
    unsigned exchanges = 0;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string carrier, operation, name_hex, pass_hex, payload_hex;
        unsigned bits;
        assert(input >> carrier >> operation >> name_hex >> pass_hex >> bits >> payload_hex);
        const auto name = unhex(name_hex), pass = unhex(pass_hex), payload = unhex(payload_hex);
        r::NetworkInterfaceConfig config;
        config.enabled = true;
        config.type = carrier == "lora" ? r::NetworkInterfaceType::IntegratedLoRa : r::NetworkInterfaceType::Auto;
        assert(name.size() < sizeof(config.access.network_name) && pass.size() < sizeof(config.access.passphrase));
        if (!name.empty()) std::memcpy(config.access.network_name, name.data(), name.size());
        if (!pass.empty()) std::memcpy(config.access.passphrase, pass.data(), pass.size());
        config.access.ifac_size_bits = bits;
        parser_calls = 0;
        std::vector<uint8_t> observed;
        bool accepted = false;
        size_t capacity = 500, air_count = 0;
        if (carrier == "lora")
        {
            LoraBoard board;
            i::LoRaReticulumInterface owner(board);
            owner.applyConfig(chat::MeshConfig{}, true, &config.access);
            capacity = owner.packetCapacity();
            if (operation == "tx")
            {
                accepted = owner.sendPacket(payload.data(), payload.size());
                air_count = board.frames.size();
                chat::rnode::ReassemblyState assembly;
                std::array<uint8_t, 508> wire;
                for (const auto& frame : board.frames)
                {
                    size_t size = wire.size();
                    bool complete = false;
                    assert(chat::rnode::feedAirPacket(&assembly, frame.data(), frame.size(), wire.data(), &size, &complete));
                    if (complete) observed.assign(wire.begin(), wire.begin() + size);
                }
            }
            else
            {
                chat::rnode::EncodedAirPacketSet air;
                if (chat::rnode::encodeAirPacketSet(payload.data(), payload.size(), 3, &air))
                {
                    owner.handleRawPacket(air.first, air.first_len);
                    if (operation == "same_rx") owner.applyConfig(chat::MeshConfig{}, true, &config.access);
                    if (operation == "retire_rx")
                    {
                        auto replacement = config.access;
                        std::strcpy(replacement.passphrase, "retired-test-profile");
                        owner.applyConfig(chat::MeshConfig{}, true, &replacement);
                        owner.applyConfig(chat::MeshConfig{}, true, &config.access);
                    }
                    if (air.count > 1) owner.handleRawPacket(air.second, air.second_len);
                    i::RxPacket packet;
                    accepted = owner.pollPacket(&packet);
                    if (accepted)
                    {
                        observed.assign(packet.data, packet.data + packet.len);
                        parse(packet.data, packet.len);
                    }
                }
            }
        }
        else
        {
            assert(carrier == "auto");
            i::AutoReticulumInterface owner;
            owner.applyConfig(&config, false);
            owner.data_socket_ = 10;
            auto& peer = owner.peers_[0];
            peer.active = true;
            peer.interface_id = i::kAutoInterfaceIdBase;
            peer.scope_id = 1;
            peer.address[15] = 1;
            udp_tx.clear();
            if (operation == "tx")
            {
                accepted = owner.sendPacketOn(peer.interface_id, payload.data(), payload.size());
                observed = udp_tx;
            }
            else
            {
                udp_rx = payload;
                owner.receiveData();
                if (operation == "same_rx") owner.applyConfig(&config, false);
                if (operation == "retire_rx")
                {
                    const auto before = closed_sockets;
                    auto replacement = config;
                    std::strcpy(replacement.access.passphrase, "retired-test-profile");
                    owner.applyConfig(&replacement, false);
                    owner.applyConfig(&config, false);
                    assert(closed_sockets > before);
                    assert(std::none_of(owner.peers_.begin(), owner.peers_.end(), [](const auto& item)
                                        { return item.active; }));
                }
                i::RxPacket packet;
                accepted = owner.rx_queue_.popOldest(&packet);
                if (accepted)
                {
                    observed.assign(packet.data, packet.data + packet.len);
                    parse(packet.data, packet.len);
                }
            }
        }
        std::cout << accepted << ' ' << capacity << ' ' << air_count << ' ' << parser_calls << ' ';
        hex(observed.data(), observed.size());
        std::cout << std::endl;
        ++exchanges;
    }
    assert(exchanges != 0); // An empty invocation is not a passing carrier test.
}
