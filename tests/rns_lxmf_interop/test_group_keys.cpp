#include "platform/ui/reticulum_group_keys.h"
#include <cassert>
#include <map>
#include <string>
#include <vector>

namespace
{
std::map<std::string, std::vector<uint8_t>> storage;
bool unavailable = false, write_failure = false;
std::string storageKey(const char* ns, const char* key) { return std::string(ns) + "/" + key; }
} // namespace

namespace platform::ui::settings_store
{
BlobReadResult read_blob_into(const char* ns, const char* key, void* output, size_t capacity, size_t* length)
{
    *length = 0;
    if (unavailable) return BlobReadResult::Unavailable;
    const auto entry = storage.find(storageKey(ns, key));
    if (entry == storage.end()) return BlobReadResult::Missing;
    if (entry->second.size() > capacity) return BlobReadResult::Invalid;
    std::memcpy(output, entry->second.data(), entry->second.size());
    *length = entry->second.size();
    return BlobReadResult::Ok;
}
bool put_blob(const char* ns, const char* key, const void* data, size_t length)
{
    if (write_failure || unavailable) return false;
    if (!length) storage.erase(storageKey(ns, key));
    else
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        storage[storageKey(ns, key)] = std::vector<uint8_t>(bytes, bytes + length);
    }
    return true;
}
} // namespace platform::ui::settings_store

int main()
{
    namespace keys = platform::ui::reticulum_group_keys;
    using R = keys::Result;
    keys::Secret original, received;
    original.size = 32;
    for (size_t i = 0; i < original.size; ++i) original.bytes[i] = static_cast<uint8_t>(i);
    uint8_t destination[16]{1}, other[16]{2};
    assert(keys::load(destination, received) == R::Missing && !received.valid());
    assert(keys::save(destination, original) == R::Ok);
    assert(keys::load(destination, received) == R::Ok && received.size == 32);
    assert(!std::memcmp(received.bytes, original.bytes, 32));
    assert(keys::load(other, received) == R::Missing && !received.valid());
    const auto durable = storage;
    keys::Secret rotated;
    rotated.size = 64;
    std::memset(rotated.bytes, 0xA7, sizeof(rotated.bytes));
    write_failure = true;
    assert(keys::save(destination, rotated) == R::WriteFailed && storage == durable);
    assert(keys::erase(destination) == R::WriteFailed && storage == durable);
    write_failure = false;
    assert(keys::save(destination, rotated) == R::Ok);
    assert(storage.size() == 1); // Rotation retains ownership instead of consuming a slot.
    received.clear();            // Simulated runtime restart reads only the durable backend.
    assert(keys::load(destination, received) == R::Ok && received.size == 64);
    assert(!std::memcmp(received.bytes, rotated.bytes, 64));
    unavailable = true;
    assert(keys::load(destination, received) == R::Unavailable && !received.valid());
    assert(keys::save(other, original) == R::Unavailable);
    unavailable = false;
    for (uint8_t group = 2; group <= 4; ++group)
    {
        other[0] = group;
        assert(keys::save(other, original) == R::Ok);
    }
    other[0] = 5;
    assert(keys::save(other, original) == R::Full && storage.size() == 4);
    assert(keys::erase(destination) == R::Ok);
    assert(keys::load(destination, received) == R::Missing);
    assert(keys::save(other, original) == R::Ok);
    assert(keys::load(other, received) == R::Ok);
    const auto before_invalid = storage;
    keys::Secret malformed;
    malformed.size = 16;
    assert(keys::save(destination, malformed) == R::Invalid && storage == before_invalid);
    storage["rt_group/group_key0"][4] = 16; // No default key on corruption.
    assert(keys::load(other, received) == R::Invalid && !received.valid());
    assert(keys::save(destination, original) == R::Invalid);
    storage = durable;
    storage["rt_group/group_key1"] = storage["rt_group/group_key0"];
    assert(keys::load(destination, received) == R::Invalid && !received.valid());
    assert(keys::save(destination, rotated) == R::Invalid);
    assert(keys::erase(destination) == R::Invalid);
    const std::string hex(64, 'a');
    assert(keys::parseHex(hex.c_str(), received) && received.size == 32);
    assert(!keys::parseHex("not a key", received));
    assert(keys::parseHex(std::string(128, 'B').c_str(), received) && received.size == 64);
    assert(!keys::parseHex(std::string(129, 'a').c_str(), received));
    received.clear();
    assert(!received.valid());
    for (auto byte : received.bytes) assert(byte == 0);
}
