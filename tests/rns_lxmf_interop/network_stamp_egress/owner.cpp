#include "chat/infra/reticulum/network_stamp_egress.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace r = chat::reticulum;
using State = r::NetworkEgressState;
static unsigned checks = 0;
static void check(bool value)
{
    ++checks;
    assert(value);
}
struct Crypto
{
    unsigned randoms = 0, curves = 0, signing = 0;
};
static bool random(void* context, uint8_t* out, size_t size)
{
    ++static_cast<Crypto*>(context)->randoms;
    return RAND_bytes(out, static_cast<int>(size)) == 1;
}
static bool curve(void* context, uint8_t pub[32], uint8_t priv[32])
{
    ++static_cast<Crypto*>(context)->curves;
    EVP_PKEY_CTX* generator = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
    EVP_PKEY* key = nullptr;
    bool ok = generator && EVP_PKEY_keygen_init(generator) == 1 && EVP_PKEY_keygen(generator, &key) == 1;
    size_t pub_size = 32, priv_size = 32;
    ok = ok && EVP_PKEY_get_raw_public_key(key, pub, &pub_size) == 1 && pub_size == 32 &&
         EVP_PKEY_get_raw_private_key(key, priv, &priv_size) == 1 && priv_size == 32;
    EVP_PKEY_free(key);
    EVP_PKEY_CTX_free(generator);
    return ok;
}
static bool signing(void* context, uint8_t pub[32], uint8_t priv[64])
{
    ++static_cast<Crypto*>(context)->signing;
    EVP_PKEY_CTX* generator = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
    EVP_PKEY* key = nullptr;
    bool ok = generator && EVP_PKEY_keygen_init(generator) == 1 && EVP_PKEY_keygen(generator, &key) == 1;
    size_t pub_size = 32, priv_size = 32;
    ok = ok && EVP_PKEY_get_raw_public_key(key, pub, &pub_size) == 1 && pub_size == 32 &&
         EVP_PKEY_get_raw_private_key(key, priv, &priv_size) == 1 && priv_size == 32;
    if (ok) std::memcpy(priv + 32, pub, 32);
    EVP_PKEY_free(key);
    EVP_PKEY_CTX_free(generator);
    return ok;
}
static uint32_t clock(void*) { return 100; }
static std::filesystem::path store;
static bool load(void*, uint8_t purpose, r::NetworkStampProofRecord& record)
{
    std::ifstream input(store / (std::to_string(purpose) + ".proof"), std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(record.bytes), sizeof(record.bytes))) return false;
    return input.peek() == std::char_traits<char>::eof();
}
static bool save(void*, uint8_t purpose, const r::NetworkStampProofRecord& record)
{
    std::filesystem::create_directories(store);
    const auto path = store / (std::to_string(purpose) + ".proof");
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(record.bytes), sizeof(record.bytes));
    output.close();
    if (!output) return false;
    std::filesystem::rename(temporary, path);
    return true;
}
static r::NetworkStampJobBinding binding()
{
    r::NetworkStampJobBinding value;
    value.identity_generation = 1;
    value.owner_generation = 2;
    value.policy_generation = 3;
    std::memset(value.owner, 0x12, sizeof(value.owner));
    return value;
}
static void populate(uint8_t material[90])
{
    for (unsigned i = 0; i < 90; ++i) material[i] = static_cast<uint8_t>(i + 1);
}
static void cold(bool reading, bool invalid = false)
{
    Crypto crypto;
    r::NetworkStampEgress owner;
    owner.bind(binding());
    owner.setPersistence({load, save, nullptr});
    uint8_t material[90];
    populate(material);
    const uint8_t* proof = nullptr;
    auto state = owner.announce(0, material, 576, 100, proof);
    if (invalid)
    {
        check(state == State::Pending && !proof && owner.occupied() == 1 && crypto.randoms == 0);
        return;
    }
    if (reading)
    {
        check(state == State::Ready && proof && owner.occupied() == 0 && crypto.randoms == 0);
        uint8_t hash[32];
        check(r::fullHashJoined(material, 90, proof, 14, hash) && r::networkStampHashMeetsCost(hash, 576));
    }
    else
    {
        check(state == State::Pending && !proof);
        for (unsigned i = 0; i < 1000 && state == State::Pending; ++i)
        {
            owner.poll(100, random, curve, &crypto, clock);
            state = owner.announce(0, material, 576, 100, proof);
        }
        check(state == State::Ready && proof);
        owner.flushPersistence();
        check(std::filesystem::file_size(store / "0.proof") == 64);
    }
}
static void ownerControls()
{
    Crypto crypto;
    r::NetworkStampEgress owner;
    check(owner.bind(binding()) && !owner.bind(binding()));
    uint8_t material[90];
    populate(material);
    uint8_t a[16], b[16], c[16];
    std::memset(a, 0x11, 16);
    std::memset(b, 0x22, 16);
    std::memset(c, 0x33, 16);
    const uint8_t* proof = nullptr;
    check(owner.announce(0, material, 576, 100, proof) == State::Pending && !proof);
    check(owner.requestPath(a, 1, true, 576, 100, random, &crypto) == State::Pending);
    uint8_t first_tag[16];
    std::memcpy(first_tag, owner.path(0).tag, 16);
    const auto randoms = crypto.randoms;
    check(owner.requestPath(a, 1, true, 576, 101, random, &crypto) == State::Pending && crypto.randoms == randoms);
    check(!std::memcmp(first_tag, owner.path(0).tag, 16));
    check(owner.requestPath(b, 0, true, 576, 100, random, &crypto) == State::Pending);
    check(owner.requestPath(c, 0, true, 576, 100, random, &crypto) == State::Busy);
    check(owner.prepareLink(c, 576, 100, signing, &crypto) == State::Pending && crypto.signing == 1);
    check(owner.occupied() == 4);
    r::NetworkLinkKeyView keys;
    check(!owner.linkKeys(c, 100, keys));
    check(owner.prepareLink(c, 576, 101, signing, &crypto) == State::Pending && crypto.signing == 1);
    bool ready = false;
    for (unsigned i = 0; i < 2000; ++i)
    {
        const auto budget = owner.poll(100, random, curve, &crypto, clock);
        check(budget.detached_attempts <= 32 && budget.curve_attempts <= 1);
        if (owner.linkState(100) == State::Ready && owner.pathReady(0, 100, proof) == State::Ready &&
            owner.pathReady(1, 100, proof) == State::Ready)
        {
            ready = true;
            break;
        }
    }
    check(ready && owner.linkKeys(c, 100, keys));
    uint8_t lr_material[48], hash[32];
    std::memcpy(lr_material, c, 16);
    std::memcpy(lr_material + 16, keys.signing_public, 32);
    check(r::fullHashJoined(lr_material, 48, keys.encryption_public, 32, hash) && r::networkStampHashMeetsCost(hash, 576));
    const uint8_t* retained_private = keys.signing_private;
    owner.releaseLink();
    bool wiped = true;
    for (unsigned i = 0; i < 64; ++i) wiped &= retained_private[i] == 0;
    check(wiped && !owner.linkPendingFor(c));
    for (size_t i = 0; i < 2; ++i)
    {
        check(owner.pathReady(i, 100, proof) == State::Ready && proof);
        uint8_t payload[64], packet[128];
        size_t size = sizeof(packet);
        check(r::buildNetworkPathRequest(owner.path(i).destination, binding().owner, owner.path(i).tag, proof, 0,
                                         payload, sizeof(payload), packet, &size));
        r::ParsedPacket parsed;
        r::NetworkPathRequestView request;
        check(r::parsePacket(packet, size, &parsed) && parsed.payload_len == 64 && r::parseNetworkPathRequest(parsed.payload, parsed.payload_len, request));
        r::NetworkStampPolicy policy;
        policy.enforce_path_requests = true;
        policy.path_request_cost_fp = 576;
        check(!r::verifyPathRequestNetworkStamp(request, policy, payload, sizeof(payload)));
        owner.releasePath(i);
    }
    check(owner.announce(0, material, 576, 100, proof) == State::Ready && owner.occupied() == 0);
    r::NetworkStampProofRecord record;
    uint8_t scratch[32];
    check(r::encodeNetworkStampProofRecord(material, proof, 576, record, scratch));
    check(r::validateNetworkStampProofRecord(record, material, 576, scratch));
    for (size_t i = 0; i < sizeof(record.bytes); ++i)
    {
        record.bytes[i] ^= 0x80;
        check(!r::validateNetworkStampProofRecord(record, material, 576, scratch));
        record.bytes[i] ^= 0x80;
    }
    material[0] ^= 1;
    check(!r::validateNetworkStampProofRecord(record, material, 576, scratch));
    material[0] ^= 1;
    check(!r::validateNetworkStampProofRecord(record, material, 575, scratch));
    check(owner.prepareLink(c, 0, 100, signing, &crypto) == State::Pending);
    owner.poll(100, random, curve, &crypto, clock);
    check(owner.linkState(100) == State::Ready && owner.linkState(15100) == State::Expired && !owner.linkKeys(c, 15100, keys));
    auto changed = binding();
    ++changed.policy_generation;
    check(owner.bind(changed) && owner.occupied() == 0 && !owner.linkPendingFor(c));
    check(owner.requestPath(c, 0, false, 0, 100, random, &crypto) == State::Pending);
    check(owner.pathReady(0, 100, proof) == State::Ready && !proof && owner.pathReady(0, 15100, proof) == State::Expired);
    owner.reset();
    check(owner.occupied() == 0 && !owner.path(0).live);
}
int main(int argc, char** argv)
{
    if (argc == 3)
    {
        store = argv[2];
        const bool invalid = std::strcmp(argv[1], "--read-invalid") == 0;
        cold(std::strcmp(argv[1], "--read") == 0 || invalid, invalid);
    }
    else ownerControls();
    std::printf("{\"checks\":%u,\"egress_owner_bytes\":%zu}\n", checks, sizeof(r::NetworkStampEgress));
}
