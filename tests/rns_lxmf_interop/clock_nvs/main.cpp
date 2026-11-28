#include "platform/ui/reticulum_announce_clock.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using esp_err_t = int;
using nvs_handle_t = unsigned;
constexpr int ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 1, ESP_ERR_NVS_TYPE_MISMATCH = 2;
constexpr int ESP_ERR_NVS_INVALID_LENGTH = 3, NVS_READONLY = 0, NVS_READWRITE = 1;
struct Handle
{
    std::string ns;
    bool write = false;
    std::map<std::string, std::vector<uint8_t>> staged;
};
std::map<std::string, std::map<std::string, std::vector<uint8_t>>> durable;
std::map<nvs_handle_t, Handle> handles;
unsigned handle_sequence = 0, notifications = 0, commits = 0, cases = 0;
int fail_open_read = 0, fail_open_write = 0, fail_measure = 0, fail_read = 0, fail_set = 0, fail_commit = 0;
int fail_after_commit = 0;
int nvs_open(const char* ns, int mode, nvs_handle_t* output)
{
    if (mode == NVS_READONLY && fail_open_read) return fail_open_read;
    if (mode == NVS_READWRITE && fail_open_write) return fail_open_write;
    if (mode == NVS_READONLY && !durable.count(ns)) return ESP_ERR_NVS_NOT_FOUND;
    *output = ++handle_sequence;
    handles[*output] = {ns, mode == NVS_READWRITE, {}};
    return ESP_OK;
}
void nvs_close(nvs_handle_t handle) { assert(handles.erase(handle) == 1); }
int nvs_get_blob(nvs_handle_t handle, const char* key, void* out, size_t* size)
{
    assert(handles.count(handle));
    if (!out && fail_measure) return fail_measure;
    if (out && fail_read) return fail_read;
    const auto& data = durable[handles.at(handle).ns];
    const auto found = data.find(key);
    if (found == data.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (out && *size < found->second.size()) return ESP_ERR_NVS_INVALID_LENGTH;
    if (out) std::memcpy(out, found->second.data(), found->second.size());
    *size = found->second.size();
    return ESP_OK;
}
int nvs_set_blob(nvs_handle_t handle, const char* key, const void* data, size_t size)
{
    assert(handles.at(handle).write && std::strlen(key) <= 15);
    if (fail_set) return fail_set;
    const auto* bytes = static_cast<const uint8_t*>(data);
    handles.at(handle).staged[key] = {bytes, bytes + size};
    return ESP_OK;
}
int nvs_commit(nvs_handle_t handle)
{
    ++commits;
    if (fail_commit) return fail_commit;
    auto& state = handles.at(handle);
    for (const auto& [key, value] : state.staged) durable[state.ns][key] = value;
    if (fail_after_commit) return fail_after_commit;
    return ESP_OK;
}
int nvs_erase_key(nvs_handle_t, const char*) { return ESP_ERR_NVS_NOT_FOUND; }
namespace platform::esp::common::settings_store_detail
{
const char* resolve_storage_key(const char* key) { return key; }
bool validate_storage_key(const char*, const char* ns, const char*, const char* key)
{
    return ns && std::strlen(ns) <= 15 && key && std::strlen(key) <= 15;
}
const char* safe_label(const char* text) { return text ? text : "-"; }
const char* bool_label(bool flag) { return flag ? "true" : "false"; }
template <typename... Args>
void logf(const char*, Args...) {}
template <typename... Args>
void log_open_failure(Args...) {}
void notify_change(const char*, const char*) { ++notifications; }
#include "helpers.inc"
} // namespace platform::esp::common::settings_store_detail
namespace platform::ui::settings_store
{
#include "provider.inc"
}

int main()
{
    namespace clock = platform::ui::reticulum_announce_clock;
    const uint8_t destination[16]{1, 2, 3, 4, 5, 6, 7, 8};
    uint64_t emitted = 99;
    auto expect_success = [&](uint64_t observed, uint64_t expected, clock::BootstrapProof proof = clock::BootstrapProof::None)
    {
        assert(clock::next(destination, observed, 1, emitted, proof) && emitted == expected);
        assert(handles.empty());
        ++cases;
    };
    clock::NextStatus status;
    assert(!clock::next(destination, 1794441600, 1, emitted, clock::BootstrapProof::None, &status) &&
           emitted == 0 && status == clock::NextStatus::AwaitingTime && durable.empty() && commits == 0);
    ++cases;
    expect_success(0, 1, clock::BootstrapProof::FreshIdentity);
    assert(commits == 1 && notifications == 1);
    expect_success(0, 2); // Restart: no clock-owner RAM state survives or is needed.
    expect_success(1794445200, 1794445200, clock::BootstrapProof::ObservedEpoch);
    expect_success(1794441600, 1794445201);
    const auto previous = durable;
    const auto previous_notifications = notifications;
    for (auto* fault : {&fail_open_read, &fail_measure, &fail_read, &fail_open_write, &fail_set, &fail_commit})
    {
        *fault = 9;
        emitted = 77;
        assert(!clock::next(destination, 0, 1, emitted) && emitted == 0);
        assert(handles.empty() && durable == previous && notifications == previous_notifications);
        *fault = 0;
        ++cases;
    }
    expect_success(0, 1794445202);
    auto good = durable;
    auto& record = durable.at(clock::kNamespace).begin()->second;
    assert(record.size() == clock::kRecordBytes && durable.at(clock::kNamespace).begin()->first.size() == 14);
    record.back() ^= 1;
    assert(!clock::next(destination, 0, 1, emitted) && emitted == 0);
    ++cases;
    durable = good;
    fail_measure = ESP_ERR_NVS_TYPE_MISMATCH;
    assert(!clock::next(destination, 0, 1, emitted) && emitted == 0);
    fail_measure = 0;
    ++cases;
    durable.at(clock::kNamespace).begin()->second.resize(30);
    assert(!clock::next(destination, 0, 1, emitted) && emitted == 0 && handles.empty());
    ++cases;
    durable = good;
    uint8_t collision[16];
    std::memcpy(collision, destination, 16);
    collision[15] ^= 1;
    assert(!clock::next(collision, 0, 1, emitted) && emitted == 0 && durable == good);
    ++cases;
    assert(!clock::next(nullptr, 0, 1, emitted) && emitted == 0);
    ++cases;
    const uint8_t zero[16]{};
    assert(!clock::next(zero, 0, 1, emitted) && emitted == 0);
    ++cases;
    assert(!clock::next(destination, clock::kMaximum + 1, 1, emitted) && emitted == 0);
    ++cases;
    durable.clear();
    fail_commit = 9;
    assert(!clock::next(destination, 0, 1, emitted, clock::BootstrapProof::FreshIdentity) && emitted == 0 && durable.empty() && handles.empty());
    fail_commit = 0;
    ++cases;
    expect_success(0, 1, clock::BootstrapProof::FreshIdentity); // No earlier emission.

    auto& legacy_record = durable.at(clock::kNamespace).begin()->second;
    legacy_record.resize(29);
    std::memcpy(legacy_record.data(), "RAC1", 4);
    std::memset(legacy_record.data() + 20, 0, 5);
    legacy_record[24] = 8;
    const auto legacy_checksum = clock::checksum(legacy_record.data(), 25);
    for (unsigned index = 0; index < 4; ++index)
        legacy_record[25 + index] = uint8_t(legacy_checksum >> (8 * (3 - index)));
    const auto legacy = durable;
    const auto before_migration_commits = commits;
    for (auto proof : {clock::BootstrapProof::None, clock::BootstrapProof::FreshIdentity})
    {
        assert(!clock::next(destination, 1794441600, 1, emitted, proof, &status) && emitted == 0 &&
               status == clock::NextStatus::AwaitingTime && durable == legacy && commits == before_migration_commits);
        ++cases;
    }
    assert(!clock::next(destination, 0, 1, emitted, clock::BootstrapProof::ObservedEpoch, &status) && emitted == 0 &&
           status == clock::NextStatus::AwaitingTime && durable == legacy);
    ++cases;
    fail_commit = 9;
    assert(!clock::next(destination, 1794441660, 1, emitted, clock::BootstrapProof::ObservedEpoch, &status) && emitted == 0 &&
           status == clock::NextStatus::StorageUnavailable && durable == legacy && handles.empty());
    fail_commit = 0;
    ++cases;
    expect_success(1794441660, 1794441660, clock::BootstrapProof::ObservedEpoch);
    assert(!std::memcmp(durable.at(clock::kNamespace).begin()->second.data(), "RAC2", 4));
    expect_success(0, 1794441661);
    fail_after_commit = 9;
    assert(!clock::next(destination, 0, 1, emitted, clock::BootstrapProof::None, &status) && emitted == 0 &&
           status == clock::NextStatus::StorageUnavailable && handles.empty());
    fail_after_commit = 0;
    ++cases;
    expect_success(0, 1794441663);          // An uncertain committed value was never emitted.
    expect_success(UINT32_MAX, 1794441664); // Unobserved future wall time is not trusted.
    const auto before_restore = durable;
    for (auto proof : {clock::BootstrapProof::None, clock::BootstrapProof::FreshIdentity})
    {
        assert(!clock::next(destination, 1794441700, 2, emitted, proof, &status) && emitted == 0 &&
               status == clock::NextStatus::AwaitingTime && durable == before_restore);
        ++cases;
    }
    fail_commit = 9;
    assert(!clock::next(destination, 1794441600, 2, emitted, clock::BootstrapProof::ObservedEpoch, &status) && emitted == 0 &&
           status == clock::NextStatus::StorageUnavailable && durable == before_restore);
    fail_commit = 0;
    ++cases;
    assert(clock::next(destination, 1794441600, 2, emitted, clock::BootstrapProof::ObservedEpoch, &status) &&
           emitted == 1794441665 && status == clock::NextStatus::Ready);
    ++cases;
    assert(clock::next(destination, 0, 2, emitted) && emitted == 1794441666);
    ++cases;
    const auto restored = durable;
    assert(!clock::next(destination, 1794441700, 0, emitted, clock::BootstrapProof::ObservedEpoch, &status) &&
           emitted == 0 && status == clock::NextStatus::InvalidInput && durable == restored);
    ++cases;
    const uint8_t new_destination[16]{9};
    assert(clock::next(new_destination, UINT32_MAX, 1, emitted, clock::BootstrapProof::FreshIdentity) && emitted == 1);
    ++cases;
    assert(clock::next(new_destination, UINT32_MAX, 1, emitted) && emitted == 2);
    ++cases;
    durable = legacy;
    durable.at(clock::kNamespace).begin()->second.back() ^= 1;
    const auto damaged = durable;
    assert(!clock::next(destination, 1794441660, 1, emitted, clock::BootstrapProof::ObservedEpoch, &status) &&
           emitted == 0 && status == clock::NextStatus::InvalidHistory && durable == damaged && handles.empty());
    ++cases;
    std::printf("{\"passed\":%u,\"handles_closed\":true,\"scope\":\"actual ESP blob reader/writer/commit helpers and clock; NVS API/durability boundary simulated\"}\n", cases);
}
