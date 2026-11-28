#pragma once
#include <cstddef>
#include <cstdint>
#if defined(TRAIL_MATE_HAS_OPENSSL)
#include <openssl/sha.h>

namespace trailmate::linux_app
{
// Fixed native SHA state, with no EVP allocation or retained workblock. This
// backend is Linux-only; ESP must supply and measure its own fixed SHA backend.
struct LinuxPostageSha256
{
    using Context = SHA256_CTX;
    static bool init(Context& context) { return SHA256_Init(&context) == 1; }
    static bool update(Context& context, const uint8_t* data, size_t size) { return SHA256_Update(&context, data, size) == 1; }
    static bool finish(Context& context, uint8_t output[32]) { return SHA256_Final(output, &context) == 1; }
    static bool clone(Context& output, const Context& input)
    {
        output = input;
        return true;
    }
};
} // namespace trailmate::linux_app
#endif
