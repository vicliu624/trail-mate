#include "chat/linux_reticulum_links.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using Identity = platform::linux_runtime::LinuxReticulumIdentity;
using Links = trailmate::linux_app::LinuxReticulumLinks;

std::vector<uint8_t> unhex(const std::string& input)
{
    if (input.size() % 2) throw std::runtime_error("Odd hex input");
    std::vector<uint8_t> result(input.size() / 2);
    for (size_t i = 0; i < result.size(); ++i)
    {
        const auto byte = input.substr(i * 2, 2);
        size_t consumed = 0;
        const auto value = std::stoul(byte, &consumed, 16);
        if (consumed != 2) throw std::runtime_error("Invalid hex input");
        result[i] = static_cast<uint8_t>(value);
    }
    return result;
}

std::string hex(const uint8_t* data, size_t size)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string result(size * 2, '0');
    for (size_t i = 0; i < size; ++i)
    {
        result[i * 2] = digits[data[i] >> 4];
        result[i * 2 + 1] = digits[data[i] & 15];
    }
    return result;
}

int exercise(const std::filesystem::path& root)
{
    Identity identity(root / "identity.sqlite");
    if (!identity.begin()) throw std::runtime_error(identity.lastError());
    Links links(identity);
    std::array<uint8_t, 64> author{};
    links.setIncomingHooks(
        nullptr,
        [](void* context, const uint8_t*, uint8_t* key, bool* ignored)
        {
            *ignored = false;
            std::memcpy(key, static_cast<std::array<uint8_t, 64>*>(context)->data(), 64);
            return true;
        },
        &author);
    std::cout << "READY " << hex(identity.publicKey().data(), 64) << " "
              << hex(identity.destinationHash().data(), 16) << std::endl;
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream request(line);
        std::string operation, first, second;
        request >> operation >> first >> second;
        const auto public_key = unhex(first);
        if (public_key.size() != 64) throw std::runtime_error("Expected public64");
        if (operation == "IN")
        {
            std::copy(public_key.begin(), public_key.end(), author.begin());
            const auto blob = unhex(second);
            chat::MeshIncomingText incoming;
            incoming.text = "unchanged";
            std::array<uint8_t, 32> message_hash;
            message_hash.fill(0xa5);
            const bool accepted = links.decodePropagatedText(blob.data(), blob.size(), nullptr,
                                                             incoming, message_hash.data());
            const auto& text = incoming.text;
            std::cout << "IN " << accepted << " " << hex(message_hash.data(), 32) << " "
                      << hex(reinterpret_cast<const uint8_t*>(text.data()), text.size()) << " "
                      << incoming.encrypted << " " << incoming.source_unverified << std::endl;
        }
        else if (operation == "OUT")
        {
            const auto destination = unhex(second);
            if (destination.size() != 16) throw std::runtime_error("Expected destination16");
            chat::lxmf::runtime::ResourcePayloadBuffer output;
            std::array<uint8_t, 32> message_hash{}, transient{};
            const bool accepted = links.encodePropagatedText(destination.data(), public_key.data(),
                                                             "Production propagated reference", 1794441600.0, output, message_hash.data(), transient.data());
            std::cout << "OUT " << accepted << " " << hex(output.data(), output.size()) << " "
                      << hex(message_hash.data(), 32) << " " << hex(transient.data(), 32) << std::endl;
        }
        else throw std::runtime_error("Unknown operation");
    }
    return 0;
}

int main()
{
    char temporary[] = "/tmp/trailmate-rns-acceptance-XXXXXX";
    if (!::mkdtemp(temporary)) return 2;
    int result = 1;
    try
    {
        result = exercise(temporary);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << std::endl;
    }
    // Only this process-created test directory is removed, after identity owners close.
    std::filesystem::remove_all(temporary);
    return result;
}
