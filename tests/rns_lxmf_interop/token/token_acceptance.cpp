#include "chat/infra/reticulum/reticulum_wire.h"
#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

std::vector<uint8_t> unhex(const std::string& input)
{
    if (input == "-") return {};
    if (input.size() % 2) throw std::runtime_error("Odd hex input");
    std::vector<uint8_t> result(input.size() / 2);
    for (size_t i = 0; i < result.size(); ++i)
    {
        size_t used = 0;
        const auto byte = std::stoul(input.substr(i * 2, 2), &used, 16);
        if (used != 2) throw std::runtime_error("Invalid hex input");
        result[i] = static_cast<uint8_t>(byte);
    }
    return result;
}

int main()
{
    std::string operation, key_hex, iv_hex, input_hex;
    size_t capacity;
    while (std::cin >> operation >> key_hex >> iv_hex >> input_hex >> capacity)
    {
        if (capacity > 65536) throw std::runtime_error("Probe capacity limit");
        const auto key = unhex(key_hex), iv = unhex(iv_hex), input = unhex(input_hex);
        std::vector<uint8_t> output(capacity + 32, 0xa5);
        size_t length = capacity;
        bool accepted = false;
        if (operation == "E" && iv.size() == 16)
            accepted = chat::reticulum::tokenEncrypt(key.data(), key.size(), iv.data(), input.data(), input.size(), output.data(), &length);
        else if (operation == "D")
            accepted = chat::reticulum::tokenDecrypt(key.data(), key.size(), input.data(), input.size(), output.data(), &length);
        else if (operation == "E64" && key.size() == 64 && iv.size() == 16)
            accepted = chat::reticulum::tokenEncrypt(key.data(), iv.data(), input.data(), input.size(), output.data(), &length);
        else if (operation == "D64" && key.size() == 64)
            accepted = chat::reticulum::tokenDecrypt(key.data(), input.data(), input.size(), output.data(), &length);
        else throw std::runtime_error("Unknown operation or malformed input");
        if (accepted && length > capacity) throw std::runtime_error("Invalid output size");
        const bool untouched = std::all_of(output.begin(), output.end(), [](uint8_t b)
                                           { return b == 0xa5; });
        const bool guard = std::all_of(output.begin() + capacity, output.end(), [](uint8_t b)
                                       { return b == 0xa5; });
        std::ostringstream hex;
        if (accepted)
            for (size_t i = 0; i < length; ++i) hex << std::hex << std::setfill('0') << std::setw(2) << unsigned(output[i]);
        std::cout << "{\"accepted\":" << (accepted ? "true" : "false") << ",\"length\":" << length
                  << ",\"untouched\":" << (untouched ? "true" : "false")
                  << ",\"guard_intact\":" << (guard ? "true" : "false") << ",\"output\":\"" << hex.str() << "\"}" << std::endl;
    }
}
