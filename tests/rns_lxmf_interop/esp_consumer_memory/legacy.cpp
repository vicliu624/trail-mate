#include "chat/infra/lxmf/lxmf_wire.h"
#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

std::vector<uint8_t> unhex(const std::string& text)
{
    std::vector<uint8_t> result(text.size() / 2);
    for (size_t index = 0; index < result.size(); ++index)
    {
        char pair[3] = {text[index * 2], text[index * 2 + 1], 0};
        result[index] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
    }
    return result;
}
int main()
{
    std::string key_hex, wire_hex;
    while (std::cin >> key_hex >> wire_hex)
    {
        const auto key = unhex(key_hex), wire = unhex(wire_hex);
        if (key.size() != 64) return 2;
        chat::lxmf::DecodedEnvelope envelope;
        chat::lxmf::DecodedTextPayload text;
        bool valid = chat::lxmf::unpackMessageEnvelope(wire.data(), wire.size(), &envelope);
        uint8_t hash[32] = {};
        std::vector<uint8_t> signed_part(wire.size() * 2 + 64);
        size_t size = signed_part.size();
        valid = valid && chat::lxmf::buildSignedPart(envelope.destination_hash, envelope.source_hash,
                                                     envelope.packed_payload.data(), envelope.packed_payload.size(), signed_part.data(), &size, hash);
        const bool signed_ok = valid && ed25519_verify(envelope.signature, signed_part.data(), size, key.data() + 32) == 1;
        valid = valid && chat::lxmf::unpackTextPayload(envelope.packed_payload.data(), envelope.packed_payload.size(), &text);
        std::cout << valid << ' ' << signed_ok << ' ';
        for (const auto byte : hash) std::printf("%02x", byte);
        std::cout << ' ';
        if (!text.content.size()) std::cout << '-';
        for (const auto byte : text.content) std::printf("%02x", static_cast<unsigned char>(byte));
        std::cout << '\n';
    }
}
