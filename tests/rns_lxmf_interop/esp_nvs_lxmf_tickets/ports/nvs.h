#pragma once
#include "freertos/FreeRTOS.h"
#include <functional>
#include <map>
#include <string>

using nvs_handle_t = uint32_t;
constexpr int ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 0x1102;
constexpr int ESP_ERR_NVS_INVALID_LENGTH = 0x110c;
constexpr int NVS_READONLY = 0, NVS_READWRITE = 1;
namespace nvs_port
{
inline std::mutex mutex;
inline std::map<std::string, std::vector<uint8_t>> durable, staged;
inline bool exists = false;
inline unsigned handles = 0, calls = 0, writes = 0, commits = 0;
inline int open_error = 0, read_error = 0, write_error = 0, commit_error = 0;
inline std::function<void()> commit_hook;
inline std::thread::id forbidden_thread{};
inline void reset()
{
    std::lock_guard<std::mutex> lock(mutex);
    assert(handles == 0);
    durable.clear();
    staged.clear();
    exists = false;
    calls = writes = commits = 0;
    open_error = read_error = write_error = commit_error = 0;
    commit_hook = {};
}
inline unsigned callCount()
{
    std::lock_guard<std::mutex> lock(mutex);
    return calls;
}
inline unsigned handleCount()
{
    std::lock_guard<std::mutex> lock(mutex);
    return handles;
}
inline void check() { assert(critical_depth == 0 && std::this_thread::get_id() != forbidden_thread); }
} // namespace nvs_port
inline int nvs_open(const char* ns, int mode, nvs_handle_t* output)
{
    nvs_port::check();
    std::lock_guard<std::mutex> lock(nvs_port::mutex);
    ++nvs_port::calls;
    assert(std::string(ns) == "lxmf_tickets");
    if (nvs_port::open_error) return nvs_port::open_error;
    if (!nvs_port::exists && mode == NVS_READONLY) return ESP_ERR_NVS_NOT_FOUND;
    nvs_port::exists = true;
    assert(!nvs_port::handles);
    ++nvs_port::handles;
    *output = 1;
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t handle)
{
    nvs_port::check();
    std::lock_guard<std::mutex> lock(nvs_port::mutex);
    ++nvs_port::calls;
    assert(handle == 1 && nvs_port::handles == 1);
    --nvs_port::handles;
    nvs_port::staged.clear();
}
inline int nvs_get_blob(nvs_handle_t handle, const char* key, void* output, size_t* size)
{
    nvs_port::check();
    std::lock_guard<std::mutex> lock(nvs_port::mutex);
    ++nvs_port::calls;
    assert(handle == 1 && nvs_port::handles == 1);
    if (nvs_port::read_error) return nvs_port::read_error;
    const auto it = nvs_port::durable.find(key);
    if (it == nvs_port::durable.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (*size < it->second.size())
    {
        *size = it->second.size();
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    *size = it->second.size();
    std::memcpy(output, it->second.data(), *size);
    return ESP_OK;
}
inline int nvs_set_blob(nvs_handle_t handle, const char* key, const void* input, size_t size)
{
    nvs_port::check();
    std::lock_guard<std::mutex> lock(nvs_port::mutex);
    ++nvs_port::calls;
    ++nvs_port::writes;
    assert(handle == 1 && nvs_port::handles == 1 && size == 64);
    assert(key[0] == 't' && std::strlen(key) == 3);
    if (nvs_port::write_error) return nvs_port::write_error;
    const auto* bytes = static_cast<const uint8_t*>(input);
    nvs_port::staged[key] = {bytes, bytes + size};
    return ESP_OK;
}
inline int nvs_commit(nvs_handle_t handle)
{
    nvs_port::check();
    std::function<void()> hook;
    {
        std::lock_guard<std::mutex> lock(nvs_port::mutex);
        ++nvs_port::calls;
        ++nvs_port::commits;
        assert(handle == 1 && nvs_port::handles == 1);
        hook = nvs_port::commit_hook;
    }
    if (hook) hook();
    std::lock_guard<std::mutex> lock(nvs_port::mutex);
    if (nvs_port::commit_error) return nvs_port::commit_error;
    for (const auto& item : nvs_port::staged) nvs_port::durable[item.first] = item.second;
    nvs_port::staged.clear();
    return ESP_OK;
}
