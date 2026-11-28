#include "chat/infra/reticulum/announce_verifier.h"
#include "chat/infra/reticulum/link_handshake_wire.h"
#include "chat/infra/reticulum/network_stamp_math.h"
#include "chat/infra/reticulum/network_stamps.h"
#include "chat/infra/reticulum/path_request_wire.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <iostream>
#include <openssl/evp.h>
#include <string>
#include <vector>

namespace r = chat::reticulum;
static std::vector<uint8_t> unhex(const std::string& hex)
{
    std::vector<uint8_t> bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2) bytes.push_back(std::stoul(hex.substr(i, 2), nullptr, 16));
    return bytes;
}
static std::string hex(const uint8_t* bytes, std::size_t size)
{
    std::string output;
    for (std::size_t i = 0; i < size; ++i)
    {
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02x", bytes[i]);
        output += pair;
    }
    return output;
}
static bool verify(const uint8_t key[32], const uint8_t signature[64], const uint8_t* bytes, std::size_t size)
{
    auto* public_key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, key, 32);
    auto* context = EVP_MD_CTX_new();
    const bool valid = public_key && context && EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, public_key) == 1 &&
                       EVP_DigestVerify(context, signature, 64, bytes, size) == 1;
    EVP_MD_CTX_free(context);
    EVP_PKEY_free(public_key);
    return valid;
}
int main()
{
    std::string command, input;
    while (std::cin >> command >> input)
    {
        if (command == "cost")
        {
            uint16_t cost = 0;
            const bool valid = r::networkStampCostFromNumber(std::stod(input), cost);
            std::printf("{\"kind\":\"cost\",\"valid\":%s,\"cost_fp\":%u}\n", valid ? "true" : "false", cost);
            continue;
        }
        const auto bytes = unhex(input);
        if (command == "math")
        {
            unsigned cost;
            std::cin >> cost;
            assert(bytes.size() == 32 && cost <= UINT16_MAX);
            uint8_t target[32];
            const bool valid = r::networkStampTarget(static_cast<uint16_t>(cost), target);
            std::printf("{\"kind\":\"math\",\"valid\":%s,\"target\":\"%s\",\"meets\":%s,\"value_fp\":%u}\n",
                        valid ? "true" : "false", hex(target, 32).c_str(),
                        r::networkStampHashMeetsCost(bytes.data(), static_cast<uint16_t>(cost)) ? "true" : "false",
                        r::networkStampHashValueFp(bytes.data()));
        }
        else if (command == "network_path" || command == "network_link")
        {
            unsigned enabled, enforced, fp;
            std::cin >> enabled >> enforced >> fp;
            r::NetworkStampPolicy policy;
            policy.enabled = enabled;
            policy.enforce_path_requests = policy.enforce_link_requests = enforced;
            if (command == "network_path") policy.path_request_cost_fp = static_cast<uint16_t>(fp);
            else policy.link_request_cost_fp = static_cast<uint16_t>(fp);
            uint8_t scratch[r::kNetworkStampMaterialCapacity];
            uint32_t value = 0;
            const char* error = nullptr;
            if (command == "network_path")
            {
                r::NetworkPathRequestView view;
                error = r::parseNetworkPathRequest(bytes.data(), bytes.size(), view)
                            ? r::verifyPathRequestNetworkStamp(view, policy, scratch, sizeof(scratch), &value)
                            : "invalid_path_shape";
            }
            else
            {
                r::ParsedPacket packet;
                error = r::parsePacket(bytes.data(), bytes.size(), &packet)
                            ? r::verifyLinkRequestNetworkStamp(packet.destination_hash, packet.payload, packet.payload_len,
                                                               policy, scratch, sizeof(scratch), &value)
                            : "invalid_link_packet";
            }
            std::printf("{\"accepted\":%s,\"value_fp\":%u}\n", error ? "false" : "true", value);
        }
        else if (command == "announce" || command == "network_announce")
        {
            r::ParsedPacket packet;
            r::ParsedAnnounce announce;
            r::AnnounceVerifier verifier;
            uint8_t identity[16], destination[16];
            assert(r::parsePacket(bytes.data(), bytes.size(), &packet));
            const auto* error = verifier.verify(packet, announce, identity, destination, verify);
            if (command == "network_announce")
            {
                unsigned enabled, enforced, fp;
                std::cin >> enabled >> enforced >> fp;
                r::NetworkStampPolicy policy;
                policy.enabled = enabled;
                policy.enforce_announces = enforced;
                policy.destination_cost_fp = static_cast<uint16_t>(fp);
                r::NetworkStampObservation observation;
                uint8_t scratch[r::kNetworkStampMaterialCapacity];
                const auto* network_error = error ? error : r::verifyAnnounceNetworkStamp(packet, announce, policy, observation, scratch, sizeof(scratch));
                std::printf("{\"accepted\":%s,\"app_data\":\"%s\",\"network_link_cost_fp\":%u,\"trusted\":%s}\n",
                            network_error ? "false" : "true", hex(observation.application_data, observation.application_size).c_str(),
                            observation.network_link_cost_fp, observation.status == r::NetworkStampStatus::Valid ? "true" : "false");
                continue;
            }
            std::printf("{\"kind\":\"announce\",\"signature_and_destination_valid\":%s,\"app_data\":\"%s\",\"app_size\":%zu}\n",
                        error ? "false" : "true", hex(announce.app_data, announce.app_data_len).c_str(), announce.app_data_len);
        }
        else if (command == "path")
        {
            std::string tag_hex;
            std::cin >> tag_hex;
            const auto tag = unhex(tag_hex);
            assert(bytes.size() == 16 && tag.size() == 16);
            std::array<uint8_t, r::kReticulumMtu> frame;
            auto size = frame.size();
            assert(r::buildPathRequest(bytes.data(), tag.data(), frame.data(), &size));
            r::ParsedPacket packet;
            assert(r::parsePacket(frame.data(), size, &packet));
            std::printf("{\"kind\":\"path\",\"payload_size\":%zu,\"frame\":\"%s\"}\n", packet.payload_len, hex(frame.data(), size).c_str());
        }
        else if (command == "link")
        {
            uint8_t id[16];
            assert(r::computeLinkRequestId(bytes.data(), bytes.size(), id));
            std::printf("{\"kind\":\"link\",\"link_id\":\"%s\"}\n", hex(id, sizeof(id)).c_str());
        }
        else assert(false);
    }
}
