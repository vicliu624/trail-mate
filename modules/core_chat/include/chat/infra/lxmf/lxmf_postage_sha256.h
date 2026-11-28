#pragma once
#include <SHA256.h>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace chat::lxmf::postage
{
// Pure software SHA from the existing rweather Crypto implementation. Context
// owns its hash words and 16-word rolling schedule; it has no allocator, SDK
// peripheral or hardware-engine handle. Linux may independently use OpenSSL.
struct SoftwareSha256
{
    static constexpr uint64_t kInactive = std::numeric_limits<uint64_t>::max();
    struct Context
    {
        class ::SHA256 hash;
        // Valid SHA byte counts cannot reach this sentinel. Keeping lifecycle
        // in the count avoids a padding word in the fixed PN context budget.
        uint64_t bytes = kInactive;
    };
    static bool init(Context& context)
    {
        context.hash.clear();
        context.bytes = 0;
        return true;
    }
    static bool update(Context& context, const uint8_t* bytes, size_t size)
    {
        constexpr uint64_t max_bytes = std::numeric_limits<uint64_t>::max() / 8U;
        if (context.bytes == kInactive || (!bytes && size) || size > max_bytes - context.bytes) return false;
        if (size) context.hash.update(bytes, size);
        context.bytes += size;
        return true;
    }
    static bool finish(Context& context, uint8_t output[32])
    {
        if (context.bytes == kInactive || !output) return false;
        context.hash.finalize(output, 32);
        context.hash.clear();
        context.bytes = kInactive;
        return true;
    }
    static bool clone(Context& output, const Context& input)
    {
        if (input.bytes == kInactive) return false;
        // SHA256/Hash contain only owned value state; no pointer is borrowed.
        output = input;
        return true;
    }
};
} // namespace chat::lxmf::postage
