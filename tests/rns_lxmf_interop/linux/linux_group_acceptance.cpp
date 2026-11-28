#include "chat/linux_reticulum_links.h"
#include <cassert>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>

using Links = trailmate::linux_app::LinuxReticulumLinks;
using Identity = platform::linux_runtime::LinuxReticulumIdentity;
using Bytes = std::vector<uint8_t>;
Bytes unhex(const std::string& text)
{
    if (text == "-") return {};
    assert(text.size() % 2 == 0);
    Bytes bytes(text.size() / 2);
    for (size_t index = 0; index < bytes.size(); ++index)
        bytes[index] = static_cast<uint8_t>(std::stoul(text.substr(index * 2, 2), nullptr, 16));
    return bytes;
}
std::string hex(const uint8_t* bytes, size_t size)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string text(size * 2, '0');
    for (size_t index = 0; index < size; ++index)
    {
        text[index * 2] = digits[bytes[index] >> 4];
        text[index * 2 + 1] = digits[bytes[index] & 15];
    }
    return text.empty() ? "-" : text;
}
struct Context
{
    Bytes author;
    bool ignored = false, accept = true, throws = false;
    unsigned received = 0, requests = 0, sends = 0;
    chat::MeshIncomingText last;
};
int main(int argc, char** argv)
{
    assert(argc == 2);
    Identity identity(std::filesystem::path(argv[1]) / "group.sqlite");
    assert(identity.begin());
    Links links(identity);
    Context context;
    links.setIncomingHooks([](void* pointer, const chat::MeshIncomingText& text)
                           {
        auto& state = *static_cast<Context*>(pointer);
        if (state.throws) throw std::runtime_error("Injected inbox failure");
        if (!state.accept) return false;
        ++state.received; state.last = text; return true; },
                           [](void* pointer, const uint8_t*, uint8_t* key, bool* ignored)
                           {
        auto& state = *static_cast<Context*>(pointer);
        *ignored = state.ignored;
        if (state.author.size() != 64) return false;
        std::memcpy(key, state.author.data(), 64); return true; },
                           &context);
    links.setAuthorRequest([](void* pointer, const uint8_t*)
                           { ++static_cast<Context*>(pointer)->requests; },
                           &context);
    const Links::Sender sender = [](void* pointer, const uint8_t*, size_t)
    { ++static_cast<Context*>(pointer)->sends; return true; };
    std::cout << "READY " << hex(identity.publicKey().data(), 64) << " " << hex(identity.destinationHash().data(), 16) << std::endl;
    uint8_t destination[16]{};
    uint32_t now = 100;
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream command(line);
        std::string operation, first, second;
        command >> operation >> first >> second;
        if (operation == "CONFIG" || operation == "ROTATE")
        {
            if (operation == "CONFIG")
            {
                links.reset();
                context = {};
                now = 100;
            }
            auto address = unhex(first), key = unhex(second);
            assert(address.size() == 16 && key.size() <= 64);
            std::memcpy(destination, address.data(), 16);
            chat::MeshConfig config{};
            config.reticulum_groups[0].enabled = true;
            config.reticulum_groups[0].identity = chat::makeReticulumDestinationIdentity(destination);
            Links::GroupSecrets keys;
            keys[0].size = static_cast<uint8_t>(key.size());
            std::copy(key.begin(), key.end(), keys[0].bytes);
            links.configureGroups(config, keys);
            std::cout << "CONFIG " << links.groupReady(destination) << std::endl;
            continue;
        }
        if (operation == "PEER")
        {
            context.author = unhex(first);
            context.ignored = second == "1";
            std::cout << "PEER" << std::endl;
            continue;
        }
        if (operation == "POLICY")
        {
            context.accept = first != "reject";
            context.throws = first == "throw";
            std::cout << "POLICY" << std::endl;
            continue;
        }
        if (operation == "OUT")
        {
            const auto content = unhex(first);
            chat::lxmf::runtime::ResourcePayloadBuffer packet;
            uint8_t hash[32]{};
            const bool ok = links.buildGroupText(destination, std::string(content.begin(), content.end()), 1794441600.0, packet, hash);
            std::cout << "OUT " << ok << " " << hex(packet.data(), packet.size()) << " " << hex(hash, 32) << std::endl;
            continue;
        }
        bool handled = true;
        if (operation == "RX")
        {
            const auto wire = unhex(first);
            chat::RxMeta meta{};
            meta.rx_timestamp_s = 1794441601;
            handled = links.receive(wire.data(), wire.size(), now, sender, &context, &meta);
        }
        else if (operation == "TICK")
        {
            now = static_cast<uint32_t>(std::stoul(first));
            links.tick(now);
        }
        else if (operation == "COMMIT") links.commitIncoming(context.last, first == "1", now, sender, &context);
        else if (operation == "RESET") links.reset();
        else return 2;
        const auto stats = links.statistics();
        const auto& message = context.last;
        std::cout << "STATE " << handled << " " << context.received << " " << context.requests << " " << context.sends
                  << " " << stats.pending_incoming << " " << stats.rejected
                  << " " << hex(reinterpret_cast<const uint8_t*>(message.text.data()), message.text.size())
                  << " " << hex(message.reticulum_identity.destination_hash, 16)
                  << " " << hex(message.reticulum_lxmf_hash, 32) << " " << message.encrypted
                  << " " << message.source_unverified << " " << message.to << std::endl;
    }
}
