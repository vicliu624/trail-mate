#include <cstdlib>
#include <execinfo.h>
#include <new>
extern "C" void* __real_malloc(size_t);
extern "C" void __real_free(void*);
namespace injection
{
bool active = false;
size_t calls = 0, fail = 0;
size_t live_bytes = 0, peak_bytes = 0;
struct Allocation
{
    void* pointer;
    size_t size;
};
Allocation allocations[2048] = {};
bool rejects()
{
    if (!active) return false;
    return ++calls == fail;
}
void* allocate(size_t size)
{
    void* pointer = __real_malloc(size ? size : 1);
    if (active && pointer)
    {
        for (auto& allocation : allocations)
            if (!allocation.pointer)
            {
                allocation = {pointer, size};
                live_bytes += size;
                if (live_bytes > peak_bytes) peak_bytes = live_bytes;
                return pointer;
            }
        std::_Exit(82);
    }
    return pointer;
}
void free(void* pointer)
{
    for (auto& allocation : allocations)
        if (pointer && allocation.pointer == pointer)
        {
            live_bytes -= allocation.size;
            allocation = {};
            break;
        }
    __real_free(pointer);
}
} // namespace injection
extern "C" void* __wrap_malloc(size_t size)
{
    if (injection::rejects()) return nullptr;
    return injection::allocate(size);
}
extern "C" void __wrap_free(void* pointer) { injection::free(pointer); }
void* operator new(size_t size)
{
    if (injection::rejects())
    {
        // The unchanged consumer reaches an unchecked throwing allocation.
        // Exit is observable even when C++ exceptions are disabled.
        void* trace[24];
        const int frames = backtrace(trace, 24);
        backtrace_symbols_fd(trace, frames, 2);
        std::_Exit(80);
    }
    if (void* result = injection::allocate(size)) return result;
    std::_Exit(81);
}
void* operator new(size_t size, const std::nothrow_t&) noexcept
{
    return injection::rejects() ? nullptr : injection::allocate(size);
}
void operator delete(void* pointer) noexcept { injection::free(pointer); }
void operator delete(void* pointer, size_t) noexcept { injection::free(pointer); }
void operator delete(void* pointer, const std::nothrow_t&) noexcept { injection::free(pointer); }

#include "chat/infra/lxmf/lxmf_consumer_scope.h"
#include "chat/infra/lxmf/lxmf_consumer_storage.h"
#include "chat/infra/lxmf/lxmf_delivery_view.h"
#include "chat/infra/lxmf/lxmf_envelope_view.h"
#include "chat/infra/lxmf/lxmf_payload_view.h"
#include "chat/infra/lxmf/lxmf_signature_view.h"
#include "consumer_environment.inc"

std::vector<uint8_t> decodeHex(const std::string& text)
{
    std::vector<uint8_t> result(text.size() / 2);
    for (size_t index = 0; index < result.size(); ++index)
    {
        char pair[3] = {text[index * 2], text[index * 2 + 1], 0};
        result[index] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
    }
    return result;
}

int payloadLines()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        const auto bytes = decodeHex(line);
        chat::lxmf::TextPayloadView view;
        chat::lxmf::DecodedTextPayload legacy;
        const bool parsed = chat::lxmf::unpackTextPayloadView(bytes.data(), bytes.size(), &view);
        const bool old_parsed = chat::lxmf::unpackTextPayload(bytes.data(), bytes.size(), &legacy);
        chat::lxmf::ByteSpan type, data;
        const auto custom = parsed ? chat::lxmf::extractCustomDataView(view, &type, &data) : chat::lxmf::CustomDataResult::Invalid;
        const bool same = parsed == old_parsed && (!parsed ||
                                                   (view.content.size == legacy.content.size() && view.title.size == legacy.title.size() &&
                                                    view.has_stamp == legacy.has_stamp && view.stamp.size == legacy.stamp.size() &&
                                                    (!view.content.size || !std::memcmp(view.content.data, legacy.content.data(), view.content.size)) &&
                                                    (!view.title.size || !std::memcmp(view.title.data, legacy.title.data(), view.title.size)) &&
                                                    (!view.stamp.size || !std::memcmp(view.stamp.data, legacy.stamp.data(), view.stamp.size)) &&
                                                    custom == chat::lxmf::extractCustomData(legacy, &type, &data)));
        std::cout << parsed << ' ' << same << '\n';
    }
    return 0;
}
void printBytes(const uint8_t* data, size_t size)
{
    if (!size) std::cout << '-';
    for (size_t index = 0; index < size; ++index) std::printf("%02x", data[index]);
}
int envelopeLines()
{
    std::string mode, key_hex, source_hex, destination_hex, wire_hex;
    while (std::cin >> mode >> key_hex >> source_hex >> destination_hex >> wire_hex)
    {
        auto key = decodeHex(key_hex), source = decodeHex(source_hex), destination = decodeHex(destination_hex), wire = decodeHex(wire_hex);
        if (key.size() != 64 || source.size() != 16 || destination.size() != 16) return 2;
        chat::lxmf::LxmfAdapter adapter;
        adapter.known_author = mode != "unknown";
        std::memcpy(adapter.identity_.destination.data(), destination.data(), 16);
        std::memcpy(adapter.author.destination_hash, source.data(), 16);
        std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
        uint8_t identity_hash[32];
        chat::reticulum::fullHash(key.data(), key.size(), identity_hash);
        std::memcpy(adapter.author.identity_hash, identity_hash, 16);
        adapter.author.node_id = chat::reticulum::nodeIdFromDestinationHash(source.data());
        if (adapter.known_author) adapter.destination_registry_.upsertDestination(source.data()) = adapter.author;
        chat::lxmf::runtime::LinkSession session;
        session.destination = chat::lxmf::runtime::LocalDestinationKind::Delivery;
        const auto conversation = mode == "group" ? chat::makeReticulumDestinationIdentity(destination.data()) : chat::ReticulumPeerIdentity{};
        uint8_t hash[32] = {};
        bool awaiting = false;
        const bool accepted = adapter.acceptVerifiedEnvelopeForDestination(destination.data(), conversation, mode == "group", true,
                                                                           wire.data(), wire.size(), nullptr, 0, hash, &awaiting, mode == "link" ? &session : nullptr);
        chat::MeshIncomingText incoming;
        const bool queued = adapter.text_receive_queue_.pop(&incoming);
        std::cout << accepted << ' ' << awaiting << ' ' << queued << ' ' << incoming.source_unverified << ' ' << incoming.encrypted << ' ';
        printBytes(hash, 32);
        std::cout << ' ';
        printBytes(incoming.reticulum_lxmf_hash, 32);
        std::cout << ' ';
        printBytes(incoming.reticulum_identity.destination_hash, 16);
        std::cout << ' ';
        printBytes(reinterpret_cast<const uint8_t*>(incoming.text.data()), incoming.text.size());
        std::cout << ' ' << chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() << '\n';
    }
    return 0;
}
#if !defined(G04_DIRECT_ONLY)
#include "pn_main.inc"
#endif
int main(int argc, char** argv)
{
#if !defined(G04_DIRECT_ONLY)
    if (argc == 3 && std::strcmp(argv[1], "--pn") == 0) return pnMain(std::strtoul(argv[2], nullptr, 10));
#endif
    if (argc != 2) return 2;
    if (std::strcmp(argv[1], "--payload-lines") == 0) return payloadLines();
    if (std::strcmp(argv[1], "--envelope-lines") == 0) return envelopeLines();
    injection::fail = std::strtoul(argv[1], nullptr, 10);
    std::string key_hex, wire_hex, mode;
    if (!(std::cin >> key_hex >> wire_hex >> mode)) return 2;
    const auto key = decodeHex(key_hex), wire = decodeHex(wire_hex);
    if (key.size() != 64 || wire.size() < 96) return 2;
    auto adapter_owner = std::make_unique<chat::lxmf::LxmfAdapter>();
    auto& adapter = *adapter_owner;
    adapter.known_author = mode != "unknown";
    std::memcpy(adapter.identity_.destination.data(), wire.data(), 16);
    std::memcpy(adapter.author.destination_hash, wire.data() + 16, 16);
    std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
    uint8_t identity_hash[32];
    chat::reticulum::fullHash(key.data(), key.size(), identity_hash);
    std::memcpy(adapter.author.identity_hash, identity_hash, 16);
    adapter.author.node_id = chat::reticulum::nodeIdFromDestinationHash(wire.data() + 16);
    if (adapter.known_author) adapter.destination_registry_.upsertDestination(wire.data() + 16) = adapter.author;
    std::vector<uint8_t> raw_packet(wire.size() + 64);
    size_t raw_size = raw_packet.size();
    if (!chat::reticulum::buildHeader1Packet(chat::reticulum::PacketType::Data,
                                             chat::reticulum::DestinationType::Single, chat::reticulum::PacketContext::None,
                                             false, wire.data(), wire.data(), wire.size(), raw_packet.data(), &raw_size)) return 3;
    raw_packet.resize(raw_size);
    uint8_t packet_hash[32];
    chat::reticulum::computePacketHash(raw_packet.data(), raw_packet.size(), packet_hash);
    adapter.path_manager_.rememberPacket(packet_hash, millis(), 96);
    uint8_t hash[32] = {};
    bool awaiting = false;
    injection::active = true;
    const bool accepted = adapter.acceptVerifiedEnvelopeForDestination(wire.data(), {}, false, true,
                                                                       wire.data(), wire.size(), raw_packet.data(), raw_packet.size(), hash, &awaiting, nullptr);
    injection::active = false;
    const auto calls = injection::calls;
    chat::MeshIncomingText incoming;
    const bool queued = adapter.text_receive_queue_.pop(&incoming);
    const bool still_filtered = adapter.path_manager_.isDuplicatePacket(packet_hash);
    adapter_owner.reset();
    std::cout << accepted << ' ' << awaiting << ' ' << queued << ' ' << calls << ' ';
    for (const auto byte : hash) std::printf("%02x", byte);
    std::cout << ' ' << injection::live_bytes << ' ' << injection::peak_bytes << ' '
              << chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() << ' ' << still_filtered << '\n';
    return 0;
}
