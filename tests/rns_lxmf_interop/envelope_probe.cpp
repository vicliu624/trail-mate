#include "chat/infra/lxmf/lxmf_wire.h"
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <openssl/evp.h>
#include <sstream>
#include <string>
#include <vector>

std::vector<uint8_t> unhex(const std::string& input)
{
    std::vector<uint8_t> bytes;
    if (input.size() % 2) return bytes;
    for (size_t index = 0; index < input.size(); index += 2)
        bytes.push_back(static_cast<uint8_t>(std::stoul(input.substr(index, 2), nullptr, 16)));
    return bytes;
}

bool ed25519_verify(const uint8_t* signature, const uint8_t* data, size_t size, const uint8_t* public_key)
{
    EVP_PKEY* key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, public_key, 32);
    EVP_MD_CTX* context = EVP_MD_CTX_new();
    const bool valid = key && context && EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key) == 1 &&
                       EVP_DigestVerify(context, signature, 64, data, size) == 1;
    EVP_MD_CTX_free(context);
    EVP_PKEY_free(key);
    return valid;
}

int main()
{
    std::string key_hex, wire_hex;
    while (std::cin >> key_hex >> wire_hex)
    {
        const auto key = unhex(key_hex), wire = unhex(wire_hex);
        chat::lxmf::DecodedEnvelope envelope;
        chat::lxmf::DecodedTextPayload payload;
        bool parsed = key.size() == 32 && chat::lxmf::unpackMessageEnvelope(wire.data(), wire.size(), &envelope);
        parsed = parsed && chat::lxmf::unpackTextPayload(envelope.packed_payload.data(), envelope.packed_payload.size(), &payload);
        std::vector<uint8_t> domain(envelope.packed_payload.size() + 64);
        size_t domain_size = domain.size();
        uint8_t hash[32]{};
        bool prepared = parsed && chat::lxmf::buildSignedPart(envelope.destination_hash, envelope.source_hash,
                                                              envelope.packed_payload.data(), envelope.packed_payload.size(), domain.data(), &domain_size, hash);
        if (parsed && !prepared && domain_size > domain.size())
        {
            domain.resize(domain_size);
            prepared = chat::lxmf::buildSignedPart(envelope.destination_hash, envelope.source_hash,
                                                   envelope.packed_payload.data(), envelope.packed_payload.size(), domain.data(), &domain_size, hash);
        }
        const bool verified = prepared && ed25519_verify(envelope.signature, domain.data(), domain_size, key.data());
        std::ostringstream encoded;
        for (uint8_t byte : hash) encoded << std::hex << std::setfill('0') << std::setw(2) << unsigned(byte);
        std::cout << "{\"parsed\":" << (parsed ? "true" : "false")
                  << ",\"signature_valid\":" << (verified ? "true" : "false")
                  << ",\"has_stamp\":" << (payload.has_stamp ? "true" : "false")
                  << ",\"fields_empty\":" << (payload.fields_empty ? "true" : "false")
                  << ",\"hash\":\"" << encoded.str() << "\"}\n";
    }
}
