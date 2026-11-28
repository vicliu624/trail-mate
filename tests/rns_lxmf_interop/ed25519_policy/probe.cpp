#include "chat/infra/meshcore/meshcore_identity_crypto.h"
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
extern "C"
{
#include "ed_25519.h"
}

static std::vector<unsigned char> decode(const std::string& text, size_t size = SIZE_MAX)
{
    if (text == "-" && size == SIZE_MAX) return {};
    if (text.size() % 2 || (size != SIZE_MAX && text.size() != 2 * size)) throw std::runtime_error("hex length");
    std::vector<unsigned char> bytes;
    for (size_t i = 0; i < text.size(); i += 2)
    {
        size_t consumed;
        auto value = std::stoul(text.substr(i, 2), &consumed, 16);
        if (consumed != 2) throw std::runtime_error("hex digit");
        bytes.push_back(static_cast<unsigned char>(value));
    }
    return bytes;
}

static std::string hex(const unsigned char* data, size_t size)
{
    std::string result;
    const char* digits = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i)
    {
        result += digits[data[i] >> 4];
        result += digits[data[i] & 15];
    }
    return result;
}

int main()
{
    try
    {
        for (std::string line; std::getline(std::cin, line);)
        {
            std::istringstream input(line);
            std::string op, a, b, c;
            input >> op >> a >> b;
            if (op == "sign" || op == "mesh_sign")
            {
                auto seed = decode(a, 32), message = decode(b);
                const unsigned char empty = 0;
                const auto* data = message.empty() ? &empty : message.data();
                std::array<unsigned char, 32> pub{};
                std::array<unsigned char, 64> priv{}, signature{};
                ed25519_create_keypair(pub.data(), priv.data(), seed.data());
                if (op == "mesh_sign")
                {
                    if (!chat::meshcore::meshcoreSign(priv.data(), pub.data(), data, message.size(), signature.data())) throw std::runtime_error("MeshCore sign");
                }
                else ed25519_sign(signature.data(), data, message.size(), pub.data(), priv.data());
                std::cout << hex(pub.data(), pub.size()) << ' ' << hex(signature.data(), signature.size()) << '\n';
            }
            else if (op == "verify" || op == "mesh_verify")
            {
                input >> c;
                auto pub = decode(a, 32), signature = decode(b, 64), message = decode(c);
                const unsigned char empty = 0;
                const auto* data = message.empty() ? &empty : message.data();
                const bool accepted = op == "mesh_verify" ? chat::meshcore::meshcoreVerify(pub.data(), signature.data(), data, message.size()) : ed25519_verify(signature.data(), data, message.size(), pub.data()) != 0;
                std::cout << accepted << '\n';
            }
            else throw std::runtime_error("operation");
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
