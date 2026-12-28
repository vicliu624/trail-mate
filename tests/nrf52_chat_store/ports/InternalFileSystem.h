#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// Minimal, byte-preserving LittleFS boundary for the production chat store.
struct MemoryFs;
namespace Adafruit_LittleFS_Namespace
{
using Bytes = std::vector<uint8_t>;
constexpr int FILE_O_READ = 0;
struct File
{
    explicit File(MemoryFs&) {}
    explicit File(Bytes& bytes) : data(&bytes) {}
    explicit operator bool() const { return data != nullptr; }
    size_t read(void* out, size_t n)
    {
        n = std::min(n, data->size() - pos);
        if (n) std::memcpy(out, data->data() + pos, n);
        pos += n;
        return n;
    }
    size_t write(const uint8_t* in, size_t n)
    {
        data->insert(data->end(), in, in + n);
        return n;
    }
    void flush() {}
    void close() { data = nullptr; }
    Bytes* data = nullptr;
    size_t pos = 0;
};
} // namespace Adafruit_LittleFS_Namespace

struct MemoryFs
{
    using File = Adafruit_LittleFS_Namespace::File;
    bool begin() const { return true; }
    bool exists(const char* path) const { return files.count(path) != 0; }
    File open(const char* path, int) { return File(files.at(path)); }
    bool remove(const char* path) { return files.erase(path) != 0; }
    bool rename(const char* from, const char* to)
    {
        if (fail_replace) return false;
        files[to] = files.at(from);
        return remove(from);
    }
    bool fail_replace = false;
    std::map<std::string, Adafruit_LittleFS_Namespace::Bytes> files;
};
inline MemoryFs InternalFS;
