#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
extern "C"
{
#include "ed_25519.h"
#include "fe.h"
#include "sc.h"
}

using Bytes = std::vector<unsigned char>;

static Bytes decode(const std::string& text, size_t size = SIZE_MAX)
{
    if (text == "-" && (size == SIZE_MAX || size == 0)) return {};
    if (text.size() % 2 || (size != SIZE_MAX && text.size() != 2 * size))
        throw std::runtime_error("hex length");
    Bytes bytes;
    for (size_t i = 0; i < text.size(); i += 2)
    {
        const auto part = text.substr(i, 2);
        size_t consumed;
        const auto value = std::stoul(part, &consumed, 16);
        if (consumed != 2) throw std::runtime_error("hex digit");
        bytes.push_back(static_cast<unsigned char>(value));
    }
    return bytes;
}

static std::string hex(const unsigned char* data, size_t size)
{
    const char* digits = "0123456789abcdef";
    std::string result;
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
            std::istringstream in(line);
            std::string op, a, b, c;
            in >> op >> a;
            if (op == "sign")
            {
                in >> b;
                auto seed = decode(a, 32), msg = decode(b);
                std::array<unsigned char, 32> pub{}, derived{};
                std::array<unsigned char, 64> priv{}, sig{};
                ed25519_create_keypair(pub.data(), priv.data(), seed.data());
                ed25519_derive_pub(derived.data(), priv.data());
                if (pub != derived) throw std::runtime_error("derive_pub mismatch");
                ed25519_sign(sig.data(), msg.data(), msg.size(), pub.data(), priv.data());
                std::cout << hex(pub.data(), pub.size()) << ' ' << hex(sig.data(), sig.size()) << '\n';
            }
            else if (op == "verify")
            {
                in >> b >> c;
                auto pub = decode(a, 32), sig = decode(b, 64), msg = decode(c);
                std::cout << ed25519_verify(sig.data(), msg.data(), msg.size(), pub.data()) << '\n';
            }
            else if (op == "reduce")
            {
                auto scalar = decode(a, 64);
                sc_reduce(scalar.data());
                std::cout << hex(scalar.data(), 32) << '\n';
            }
            else if (op == "muladd")
            {
                in >> b >> c;
                auto x = decode(a, 32), y = decode(b, 32), z = decode(c, 32);
                std::array<unsigned char, 32> out{};
                sc_muladd(out.data(), x.data(), y.data(), z.data());
                std::cout << hex(out.data(), out.size()) << '\n';
            }
            else if (op == "exchange")
            {
                in >> b;
                auto x = decode(a, 32), y = decode(b, 32);
                std::array<unsigned char, 32> xp{}, yp{}, xy{}, yx{};
                std::array<unsigned char, 64> xs{}, ys{};
                ed25519_create_keypair(xp.data(), xs.data(), x.data());
                ed25519_create_keypair(yp.data(), ys.data(), y.data());
                ed25519_key_exchange(xy.data(), yp.data(), xs.data());
                ed25519_key_exchange(yx.data(), xp.data(), ys.data());
                if (xy != yx) throw std::runtime_error("exchange mismatch");
                std::cout << hex(xy.data(), xy.size()) << '\n';
            }
            else if (op == "field")
            {
                // Restore the stream so decimal signed limbs are parsed as integers.
                in.clear();
                in.str(line.substr(6));
                int mode;
                fe x{}, y{}, z{};
                in >> mode;
                for (auto& limb : x) in >> limb;
                for (auto& limb : y) in >> limb;
                if (!in) throw std::runtime_error("field limbs");
                switch (mode)
                {
                case 0:
                    fe_copy(z, x);
                    break;
                case 1:
                    fe_mul(z, x, y);
                    break;
                case 2:
                    fe_sq(z, x);
                    break;
                case 3:
                    fe_sq2(z, x);
                    break;
                case 4:
                    fe_mul121666(z, x);
                    break;
                default:
                    throw std::runtime_error("field mode");
                }
                std::array<unsigned char, 32> out{};
                fe_tobytes(out.data(), z);
                std::cout << hex(out.data(), out.size()) << '\n';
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
