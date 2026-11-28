#include "chat/infra/lxmf/lxmf_delivery_attempt_ledger.h"
#include "chat/infra/reticulum/reticulum_wire.h"
#include <array>
#include <cstring>
#include <iostream>
#include <openssl/evp.h>
#include <sstream>
#include <string>
#include <vector>

namespace chat::reticulum::interfaces
{
enum class InterfaceKind : uint8_t
{
    LoRa,
    WifiGateway,
    Auto
};
}
namespace screen_runtime
{
bool is_sleeping() { return false; }
bool is_saver_active() { return false; }
} // namespace screen_runtime
namespace chat::lxmf
{
struct QuietSerial
{
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
void formatHashPrefix(const uint8_t*, char* output, size_t size)
{
    if (size) *output = 0;
}
bool hashesEqual(const uint8_t* a, const uint8_t* b, size_t size) { return a && b && !std::memcmp(a, b, size); }
uint32_t millis() { return 2000; }
struct LxmfIdentity
{
    static bool verify(const uint8_t* public_key, const uint8_t* signature, const uint8_t* data, size_t size)
    {
        EVP_PKEY* key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, public_key, 32);
        EVP_MD_CTX* context = EVP_MD_CTX_new();
        const bool valid = key && context && EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key) == 1 &&
                           EVP_DigestVerify(context, signature, 64, data, size) == 1;
        EVP_MD_CTX_free(context);
        EVP_PKEY_free(key);
        return valid;
    }
};
class LxmfAdapter
{
  public:
    enum class LocalDestinationKind
    {
        Delivery
    };
    struct RuntimeBudget
    {
        bool allow_public_discovery = false;
        const char* phase = "sleep";
    };
    struct Paths
    {
        void* findReversePath(const uint8_t*) { return nullptr; }
        void* findPendingPingReceipt(const uint8_t*) { return nullptr; }
        void* findPendingPathRequest(const uint8_t*) { return nullptr; }
    } path_manager_;
    struct Identity
    {
        uint8_t hash[16]{0x44};
        const uint8_t* identityHash() const { return hash; }
    } identity_;
    struct Notifier
    {
        unsigned count = 0;
        MessageId last = 0;
        void delivered(MessageId id)
        {
            ++count;
            last = id;
        }
    } delivery_notifier_;
    runtime::DeliveryAttemptLedger delivery_attempt_ledger_;
    std::vector<int> network_page_client_;
    bool isLocalDestinationHash(const uint8_t*, LocalDestinationKind*) const { return false; }
    void* findConfiguredGroupDestination(const uint8_t*) { return nullptr; }
    void* findLinkSession(const uint8_t*) { return nullptr; }
    void pathRequestDestinationHash(uint8_t* output) { std::memset(output, 0x55, 16); }
    bool handleLocalLinkPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind) { return false; }
    bool maybeForwardLinkPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&) { return false; }
    bool shouldProcessWifiIngressPacket(const reticulum::ParsedPacket&, const RuntimeBudget&);
    bool handleProofPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&, reticulum::interfaces::InterfaceKind);
};
#include "proof_gate_actual.inc"
#include "proof_receipt_actual.inc"
} // namespace chat::lxmf

static std::vector<uint8_t> bytes(const std::string& text)
{
    std::vector<uint8_t> result;
    for (size_t index = 0; index + 1 < text.size(); index += 2)
        result.push_back(static_cast<uint8_t>(std::stoul(text.substr(index, 2), nullptr, 16)));
    return result;
}
int main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream input(line);
        std::string public_hex, hash_hex, first_hex, final_hex;
        unsigned pending = 0, bearer = 0;
        input >> public_hex >> hash_hex >> first_hex >> final_hex >> pending >> bearer;
        const auto public_key = bytes(public_hex), hash = bytes(hash_hex), first = bytes(first_hex), final = bytes(final_hex);
        if (public_key.size() != 32 || hash.size() != 32 || bearer < 1 || bearer > 2) return 2;
        chat::lxmf::LxmfAdapter adapter;
        const uint8_t remote_destination[16]{0x66};
        if (pending) adapter.delivery_attempt_ledger_.noteDirectPacketReceipt(hash.data(), remote_destination, public_key.data(), 99, 1, 4);
        const auto receive = [&](const std::vector<uint8_t>& raw)
        {
            chat::reticulum::ParsedPacket packet;
            if (!chat::reticulum::parsePacket(raw.data(), raw.size(), &packet)) return std::pair<bool, bool>{false, false};
            const bool admitted = adapter.shouldProcessWifiIngressPacket(packet, {});
            const bool handled = admitted && adapter.handleProofPacket(raw.data(), raw.size(), packet,
                                                                       static_cast<chat::reticulum::interfaces::InterfaceKind>(bearer));
            return std::pair<bool, bool>{admitted, handled};
        };
        const auto first_result = receive(first);
        const auto after_first = adapter.delivery_attempt_ledger_.size();
        const auto final_result = receive(final);
        const auto replay = receive(final);
        std::cout << "{\"first_admitted\":" << first_result.first << ",\"first_handled\":" << first_result.second
                  << ",\"pending_after_first\":" << after_first << ",\"final_admitted\":" << final_result.first
                  << ",\"final_handled\":" << final_result.second << ",\"delivered\":" << adapter.delivery_notifier_.count
                  << ",\"message_id\":" << adapter.delivery_notifier_.last << ",\"pending\":" << adapter.delivery_attempt_ledger_.size()
                  << ",\"replay_admitted\":" << replay.first << "}\n";
    }
}
