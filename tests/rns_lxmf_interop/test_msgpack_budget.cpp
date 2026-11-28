#include "chat/infra/lxmf/lxmf_msgpack.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <new>
#include <openssl/sha.h>
#include <vector>

namespace
{
bool fail_metadata = false;
size_t metadata_calls = 0, largest_metadata_request = 0;
size_t fail_metadata_call = 0;
} // namespace
// The real platform helper uses nothrow-new on hosts. Keep matching ordinary
// new/delete allocation semantics, while injecting only metadata allocation.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    ++metadata_calls;
    largest_metadata_request = std::max(largest_metadata_request, size);
    if (fail_metadata || (fail_metadata_call && metadata_calls == fail_metadata_call)) return nullptr;
    try
    {
        return ::operator new(size);
    }
    catch (...)
    {
        return nullptr;
    }
}
using Bytes = std::vector<uint8_t>;
Bytes mapping(unsigned count)
{
    Bytes bytes{0xde, static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count)};
    for (unsigned key = 0; key < count; ++key)
    {
        bytes.push_back(0xcd);
        bytes.push_back(static_cast<uint8_t>(key >> 8));
        bytes.push_back(static_cast<uint8_t>(key));
        bytes.push_back(0xc0);
    }
    return bytes;
}
bool parse(const Bytes& bytes)
{
    chat::lxmf::msgpack::Reader reader(bytes.data(), bytes.size());
    return reader.skip() && reader.finished();
}
void signedHashAllocationFailures()
{
    // Four fields retain their original encoding; validating this map uses two
    // metadata allocations. Hashing must not parse it a second time, because a
    // later allocation failure used to return success with an all-zero hash.
    const Bytes payload{0x94, 0x01, 0xa0, 0xa1, 'x', 0x81, 0x2a, 0xc0};
    std::array<uint8_t, 16> destination{}, source{};
    destination.fill(0x11);
    source.fill(0x22);
    Bytes material(destination.begin(), destination.end());
    material.insert(material.end(), source.begin(), source.end());
    material.insert(material.end(), payload.begin(), payload.end());
    std::array<uint8_t, 32> expected{}, actual{};
    SHA256(material.data(), material.size(), expected.data());
    std::array<uint8_t, 128> signed_part{};
    for (size_t failure = 1; failure <= 2; ++failure)
    {
        metadata_calls = 0;
        fail_metadata_call = failure;
        size_t size = signed_part.size();
        assert(!chat::lxmf::buildSignedPart(destination.data(), source.data(), payload.data(), payload.size(),
                                            signed_part.data(), &size, actual.data()));
    }
    metadata_calls = 0;
    fail_metadata_call = 3;
    size_t size = signed_part.size();
    assert(chat::lxmf::buildSignedPart(destination.data(), source.data(), payload.data(), payload.size(),
                                       signed_part.data(), &size, actual.data()));
    assert(actual == expected);
    assert(metadata_calls == 2);
    assert(size == material.size() + expected.size());
    assert(std::memcmp(signed_part.data(), material.data(), material.size()) == 0);
    assert(std::memcmp(signed_part.data() + material.size(), expected.data(), expected.size()) == 0);
    fail_metadata_call = 0;
    metadata_calls = 0;
    chat::lxmf::computeMessageHash(destination.data(), source.data(), payload.data(), payload.size(), actual.data());
    assert(actual == expected && metadata_calls == 2);
}
int main()
{
    signedHashAllocationFailures();
    metadata_calls = 0;
    assert(parse(mapping(1021)));
    assert(largest_metadata_request <= 64U * 1024U);
    metadata_calls = 0;
    assert(!parse(mapping(1022)) && metadata_calls == 0);
    // Parent and nested maps share the same live budget; sibling maps release
    // their metadata rather than consuming a cumulative lifetime quota.
    const auto child = mapping(1021);
    Bytes nested{0x81, 0x00};
    nested.insert(nested.end(), child.begin(), child.end());
    metadata_calls = 0;
    assert(!parse(nested) && metadata_calls == 2);
    Bytes siblings{0x92};
    siblings.insert(siblings.end(), child.begin(), child.end());
    siblings.insert(siblings.end(), child.begin(), child.end());
    assert(parse(siblings));
    // Long keys are streamed into a fingerprint and fully compared on a match;
    // they never become a second key-sized allocation.
    constexpr unsigned key_size = 500000;
    Bytes long_key{0x81, 0xdb, static_cast<uint8_t>(key_size >> 24), static_cast<uint8_t>(key_size >> 16), static_cast<uint8_t>(key_size >> 8), static_cast<uint8_t>(key_size)};
    long_key.insert(long_key.end(), key_size, 'a');
    long_key.push_back(0xc0);
    metadata_calls = 0;
    largest_metadata_request = 0;
    assert(parse(long_key) && metadata_calls == 2 && largest_metadata_request <= 192);
    // Allocation failure is a normal parse failure, with no abort or poisoned
    // global state. Empty maps require no metadata allocation.
    fail_metadata = true;
    assert(parse(Bytes{0x80}));
    assert(!parse(mapping(1)));
    fail_metadata = false;
    assert(parse(mapping(1)));
    const auto small = mapping(1);
    for (size_t failure = 1; failure <= 4; ++failure)
    {
        metadata_calls = 0;
        fail_metadata_call = failure;
        chat::lxmf::runtime::RuntimeByteBuffer output;
        chat::lxmf::msgpack::Reader reader(small.data(), small.size());
        assert(!reader.canonical(output));
    }
    fail_metadata_call = 0;
    Bytes depth(32, 0x91);
    depth.push_back(0xc0);
    assert(parse(depth));
    depth.insert(depth.begin(), 0x91);
    assert(!parse(depth));
    Bytes tuple{0x81};
    tuple.insert(tuple.end(), 31, 0x91);
    tuple.push_back(0x00);
    tuple.push_back(0xc0);
    assert(parse(tuple));
    tuple.insert(tuple.begin() + 1, 0x91);
    assert(!parse(tuple));
}
