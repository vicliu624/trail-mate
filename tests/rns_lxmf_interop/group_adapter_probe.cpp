// Compile the actual ESP GROUP send method and receive branch against real
// shared crypto. Platform I/O and the final application callback are bounded
// collaborators; this is not a hardware or complete ESP ingress test.
#include "chat/domain/chat_types.h"
#include "chat/infra/lxmf/lxmf_memory.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include "platform/ui/reticulum_group_keys.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <openssl/evp.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace chat::lxmf
{
struct QuietSerial
{
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
void formatHashPrefix(const uint8_t*, char* out, size_t capacity)
{
    if (capacity) *out = 0;
}
void fillRandomBytes(uint8_t* out, size_t size)
{
    for (size_t index = 0; index < size; ++index) out[index] = static_cast<uint8_t>(0x40 + index);
}
class LxmfAdapter
{
  public:
    struct Identity
    {
        std::array<uint8_t, 16> destination{};
        std::array<uint8_t, 32> private_key{};
        const uint8_t* destinationHash() const { return destination.data(); }
        bool sign(const uint8_t* data, size_t size, uint8_t* signature)
        {
            EVP_PKEY* key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, private_key.data(), private_key.size());
            EVP_MD_CTX* context = EVP_MD_CTX_new();
            size_t signature_size = 64;
            const bool ok = key && context && EVP_DigestSignInit(context, nullptr, nullptr, nullptr, key) == 1 &&
                            EVP_DigestSign(context, signature, &signature_size, data, size) == 1 && signature_size == 64;
            EVP_MD_CTX_free(context);
            EVP_PKEY_free(key);
            return ok;
        }
    } identity_;
    MeshConfig config_{};
    std::array<::platform::ui::reticulum_group_keys::Secret, 4> group_keys_{};
    struct Scratch
    {
        uint8_t encrypted_payload[reticulum::kReticulumMtu]{};
    } scratch_;
    std::vector<uint8_t> accepted;
    bool encrypted = false;
    const ReticulumGroupDestinationConfig* findConfiguredGroupDestination(const uint8_t* destination) const
    {
        for (const auto& group : config_.reticulum_groups)
            if (group.enabled && hasReticulumDestinationIdentity(group.identity) && !std::memcmp(group.identity.destination_hash, destination, 16))
                return &group;
        return nullptr;
    }
    bool acceptVerifiedEnvelopeForDestination(const uint8_t*, const ReticulumPeerIdentity&, bool group,
                                              bool was_encrypted, const uint8_t* plaintext, size_t size,
                                              const uint8_t*, size_t)
    {
        if (!group || !was_encrypted) return false;
        accepted.assign(plaintext, plaintext + size);
        encrypted = was_encrypted;
        return true;
    }
    bool buildGroupMessagePacket(const ReticulumPeerIdentity&, const uint8_t*, size_t,
                                 uint8_t*, size_t*, uint8_t[32]);
    bool handleDataPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&);
};
#include "group_receive_actual.inc"
#include "group_send_actual.inc"
} // namespace chat::lxmf

static std::vector<uint8_t> bytes(const std::string& hex)
{
    if (hex == "-") return {};
    if (hex.size() % 2) throw std::runtime_error("odd hex");
    std::vector<uint8_t> out(hex.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<uint8_t>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
    return out;
}
static void printHex(const uint8_t* data, size_t size)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) std::cout << digits[data[i] >> 4] << digits[data[i] & 15];
}
int main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string operation, key_hex, destination_hex, source_hex, private_hex, data_hex;
        input >> operation >> key_hex >> destination_hex >> source_hex >> private_hex >> data_hex;
        auto key = bytes(key_hex), destination = bytes(destination_hex), source = bytes(source_hex), private_key = bytes(private_hex), data = bytes(data_hex);
        if (destination.size() != 16 || source.size() != 16 || private_key.size() != 32 || key.size() > 64) return 2;
        chat::lxmf::LxmfAdapter adapter;
        adapter.config_.reticulum_groups[0].enabled = operation != "unconfigured";
        adapter.config_.reticulum_groups[0].identity = chat::makeReticulumDestinationIdentity(destination.data());
        adapter.group_keys_[0].size = static_cast<uint8_t>(key.size());
        std::copy(key.begin(), key.end(), adapter.group_keys_[0].bytes);
        std::copy(source.begin(), source.end(), adapter.identity_.destination.begin());
        std::copy(private_key.begin(), private_key.end(), adapter.identity_.private_key.begin());
        bool ok = false;
        std::array<uint8_t, 500> frame{};
        std::array<uint8_t, 32> hash{};
        size_t size = frame.size();
        if (operation == "encrypt")
            ok = adapter.buildGroupMessagePacket(adapter.config_.reticulum_groups[0].identity, data.data(), data.size(), frame.data(), &size, hash.data());
        else
        {
            chat::reticulum::ParsedPacket packet;
            if (chat::reticulum::parsePacket(data.data(), data.size(), &packet))
                ok = adapter.handleDataPacket(data.data(), data.size(), packet);
        }
        std::cout << (ok ? "1 " : "0 ");
        if (ok && operation == "encrypt")
        {
            printHex(frame.data(), size);
            std::cout << ' ';
            printHex(hash.data(), hash.size());
        }
        else if (ok) printHex(adapter.accepted.data(), adapter.accepted.size());
        else std::cout << '-';
        std::cout << '\n';
    }
}
