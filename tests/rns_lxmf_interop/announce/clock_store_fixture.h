#pragma once
#include "platform/ui/reticulum_announce_clock.h"
#include <map>
#include <string>
#include <vector>

// Scheduling probes use a bounded synchronous storage collaborator. The clock
// acceptance target links the real SQLite provider and restarts the process.
namespace platform::ui::settings_store
{
inline std::map<std::string, std::vector<uint8_t>> announce_records;
inline BlobReadResult read_blob_into(const char* ns, const char* key, void* out,
                                     size_t capacity, size_t* size)
{
    *size = 0;
    const auto found = announce_records.find(std::string(ns) + "/" + key);
    if (found == announce_records.end()) return BlobReadResult::Missing;
    if (found->second.size() > capacity) return BlobReadResult::Invalid;
    std::memcpy(out, found->second.data(), found->second.size());
    *size = found->second.size();
    return BlobReadResult::Ok;
}
inline bool put_blob(const char* ns, const char* key, const void* data, size_t size)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    announce_records[std::string(ns) + "/" + key] = {bytes, bytes + size};
    return true;
}
} // namespace platform::ui::settings_store
