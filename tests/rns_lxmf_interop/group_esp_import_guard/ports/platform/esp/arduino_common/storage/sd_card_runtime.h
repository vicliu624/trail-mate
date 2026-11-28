#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

namespace platform::esp::arduino_common::storage
{
inline std::map<std::string, std::string> files;
inline bool ready = true;
inline bool fail_rename = false;
inline std::string fail_read_path;
inline unsigned mutations = 0;
inline bool sd_card_ready() { return ready; }
inline bool sd_exists(const char* path) { return ready && files.count(path); }
inline bool sd_is_directory(const char* path) { return sd_exists(path); }
inline bool sd_mkdir(const char* path)
{
    ++mutations;
    files[path];
    return true;
}
inline bool sd_remove(const char* path)
{
    ++mutations;
    return ready && files.erase(path) != 0;
}
inline bool sd_rename(const char* from, const char* to)
{
    if (!ready || fail_rename || !files.count(from) || files.count(to)) return false;
    ++mutations;
    files[to] = std::move(files[from]);
    files.erase(from);
    return true;
}
class SdRuntimeFile
{
  public:
    bool open(const char* path, const char* mode)
    {
        if (!ready || (mode[0] != 'w' && !sd_exists(path))) return false;
        path_ = path;
        at_ = 0;
        if (mode[0] == 'w')
        {
            files[path_].clear();
            ++mutations;
        }
        return true;
    }
    void close() {}
    uint64_t size() const { return files.at(path_).size(); }
    int read_byte()
    {
        if (path_ == fail_read_path && at_ >= 20U) return -1;
        const auto& text = files.at(path_);
        return at_ < text.size() ? static_cast<uint8_t>(text[at_++]) : -1;
    }
    size_t write(const void* bytes, size_t size)
    {
        ++mutations;
        files[path_].append(static_cast<const char*>(bytes), size);
        return size;
    }
    bool flush() { return ready; }

  private:
    std::string path_;
    size_t at_ = 0;
};
} // namespace platform::esp::arduino_common::storage
