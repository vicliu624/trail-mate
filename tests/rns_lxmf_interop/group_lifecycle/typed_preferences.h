#pragma once

#include <map>
#include <string>
#include <variant>
#include <vector>

// Healthy typed scalar/string boundary for the real production Preferences
// owner. GROUP blobs use the separate actual common settings-store provider.
using String = std::string;
using Value = std::variant<bool, uint8_t, int8_t, uint16_t, uint32_t, int32_t, float, String, std::vector<uint8_t>>;
inline std::map<std::string, std::map<std::string, Value>> nvram;
class Preferences
{
  public:
    std::string name;
    bool begin(const char* ns, bool read_only)
    {
        name = ns;
        if (read_only) return nvram.count(name) != 0;
        nvram[name];
        return true;
    }
    void end() { name.clear(); }
    bool isKey(const char* key) { return nvram[name].count(key) != 0; }
    bool remove(const char* key)
    {
        nvram[name].erase(key);
        return true;
    }
    template <typename T>
    T get(const char* key, T fallback)
    {
        const auto it = nvram[name].find(key);
        if (it == nvram[name].end()) return fallback;
        const auto* found = std::get_if<T>(&it->second);
        return found ? *found : fallback;
    }
    template <typename T>
    size_t put(const char* key, T value)
    {
        nvram[name][key] = value;
        return sizeof(T);
    }
    bool getBool(const char* k, bool d) { return get(k, d); }
    uint8_t getUChar(const char* k, uint8_t d) { return get(k, d); }
    int8_t getChar(const char* k, int8_t d) { return get(k, d); }
    uint16_t getUShort(const char* k, uint16_t d) { return get(k, d); }
    uint32_t getUInt(const char* k, uint32_t d) { return get(k, d); }
    int32_t getInt(const char* k, int32_t d) { return get(k, d); }
    float getFloat(const char* k, float d) { return get(k, d); }
    String getString(const char* k, const char* d) { return get(k, String(d)); }
    size_t putBool(const char* k, bool v) { return put(k, v); }
    size_t putUChar(const char* k, uint8_t v) { return put(k, v); }
    size_t putChar(const char* k, int8_t v) { return put(k, v); }
    size_t putUShort(const char* k, uint16_t v) { return put(k, v); }
    size_t putUInt(const char* k, uint32_t v) { return put(k, v); }
    size_t putFloat(const char* k, float v) { return put(k, v); }
    size_t putString(const char* k, const char* v)
    {
        nvram[name][k] = String(v);
        return std::strlen(v);
    }
    size_t putBytes(const char* k, const void* bytes, size_t size)
    {
        const auto* begin = static_cast<const uint8_t*>(bytes);
        nvram[name][k] = std::vector<uint8_t>(begin, begin + size);
        return size;
    }
    size_t getBytes(const char* k, void* bytes, size_t size)
    {
        const auto found = get(k, std::vector<uint8_t>{});
        if (found.size() > size) return 0;
        if (!found.empty()) std::memcpy(bytes, found.data(), found.size());
        return found.size();
    }
};
