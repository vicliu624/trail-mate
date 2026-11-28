#pragma once

#include <climits>
#include <cstddef>
#include <cstdint>
extern "C"
{
#include "chat/infra/meshcore/crypto/ed25519/ed_25519.h"
}
#if defined(TRAIL_MATE_HAS_OPENSSL)
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace trailmate::linux_app
{
inline bool networkStampRandom(void*, uint8_t* output, size_t size)
{
#if defined(TRAIL_MATE_HAS_OPENSSL)
    return output && size <= INT_MAX && RAND_bytes(output, static_cast<int>(size)) == 1;
#else
    return false;
#endif
}
inline bool networkStampCurve(void*, uint8_t public_key[32], uint8_t private_key[32])
{
#if defined(TRAIL_MATE_HAS_OPENSSL)
    EVP_PKEY_CTX* generator = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
    EVP_PKEY* key = nullptr;
    bool ready = generator && EVP_PKEY_keygen_init(generator) == 1 && EVP_PKEY_keygen(generator, &key) == 1;
    size_t public_size = 32, private_size = 32;
    ready = ready && EVP_PKEY_get_raw_public_key(key, public_key, &public_size) == 1 && public_size == 32 &&
            EVP_PKEY_get_raw_private_key(key, private_key, &private_size) == 1 && private_size == 32;
    EVP_PKEY_free(key);
    EVP_PKEY_CTX_free(generator);
    return ready;
#else
    return false;
#endif
}
inline bool networkStampSigning(void*, uint8_t public_key[32], uint8_t private_key[64])
{
#if defined(TRAIL_MATE_HAS_OPENSSL)
    uint8_t seed[32]{};
    const bool ready = networkStampRandom(nullptr, seed, sizeof(seed));
    if (ready) ed25519_create_keypair(public_key, private_key, seed);
    OPENSSL_cleanse(seed, sizeof(seed));
    return ready;
#else
    return false;
#endif
}
} // namespace trailmate::linux_app
