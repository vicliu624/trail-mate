#pragma once

#include "platform/ui/reticulum_announce_clock_types.h"
#include "platform/ui/settings_store.h"
#include "sys/epoch_policy.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace platform::ui::reticulum_announce_clock
{
// The random-blob time orders signed announces. It is deliberately separate
// from message, telemetry and propagation timestamps. One runtime owner emits
// each local destination. Persist before emission, including failed sends.
// This identity-bound namespace survives settings reset and config imports,
// just as the signing identity does. It contains no private key material.
inline constexpr const char* kNamespace = "rt_annclock";
inline constexpr uint64_t kMaximum = 0xffffffffffULL;
inline constexpr std::size_t kRecordBytes = 33;

inline uint32_t checksum(const uint8_t* data, std::size_t size)
{
    uint32_t value = 2166136261U;
    for (std::size_t index = 0; index < size; ++index)
        value = (value ^ data[index]) * 16777619U;
    return value;
}

inline bool next(const uint8_t destination[16], uint64_t observed_seconds, uint32_t generation, uint64_t& out,
                 BootstrapProof proof = BootstrapProof::None, NextStatus* status = nullptr)
{
    out = 0;
    if (status) *status = NextStatus::InvalidInput;
    if (!destination || !generation || observed_seconds > kMaximum) return false;
    uint8_t nonzero = 0;
    for (std::size_t index = 0; index < 16; ++index) nonzero |= destination[index];
    if (!nonzero) return false;

    // NVS keys allow at most 15 characters. The full destination in the record
    // rejects a truncated-key collision instead of overwriting another owner.
    constexpr char hex[] = "0123456789abcdef";
    char key[15]{};
    for (std::size_t index = 0; index < 7; ++index)
    {
        key[index * 2] = hex[destination[index] >> 4];
        key[index * 2 + 1] = hex[destination[index] & 15];
    }
    uint8_t record[kRecordBytes]{};
    std::size_t size = 0;
    const auto read = settings_store::read_blob_into(kNamespace, key, record, sizeof(record), &size);
    uint64_t floor = 0;
    bool bootstrap = true;
    if (read == settings_store::BlobReadResult::Ok)
    {
        if (status) *status = NextStatus::InvalidHistory;
        const bool legacy = size == 29 && !std::memcmp(record, "RAC1", 4);
        const bool current = size == sizeof(record) && !std::memcmp(record, "RAC2", 4);
        if ((!legacy && !current) ||
            std::memcmp(record + 4, destination, 16)) return false;
        uint32_t stored_checksum = 0;
        for (std::size_t index = size - 4; index < size; ++index)
            stored_checksum = (stored_checksum << 8) | record[index];
        if (stored_checksum != checksum(record, size - 4)) return false;
        for (std::size_t index = 20; index < 25; ++index) floor = (floor << 8) | record[index];
        if (!floor) return false;
        if (floor == kMaximum)
        {
            if (status) *status = NextStatus::Exhausted;
            return false;
        }
        uint32_t stored_generation = 0;
        if (current)
        {
            for (std::size_t index = 25; index < 29; ++index)
                stored_generation = (stored_generation << 8) | record[index];
            if (!stored_generation) return false;
        }
        bootstrap = legacy || stored_generation != generation;
    }
    else if (read != settings_store::BlobReadResult::Missing)
    {
        if (status) *status = read == settings_store::BlobReadResult::Unavailable
                                  ? NextStatus::StorageUnavailable
                                  : NextStatus::InvalidHistory;
        return false;
    }

    // RAC1 was persisted before the migration policy existed, and may be below
    // an older legacy UTC announce. Keep it until an explicit source observation
    // permits migration. Only a genuinely new identity can bootstrap no history
    // without UTC; its one-boot permit is consumed by the emitter after success.
    const bool observed_proof = proof == BootstrapProof::ObservedEpoch &&
                                observed_seconds >= sys::kMinimumPlausibleEpoch && observed_seconds <= UINT32_MAX;
    if (bootstrap && !observed_proof &&
        !(read == settings_store::BlobReadResult::Missing && proof == BootstrapProof::FreshIdentity))
    {
        if (status) *status = NextStatus::AwaitingTime;
        return false;
    }

    const uint64_t candidate = observed_proof && observed_seconds > floor ? observed_seconds : floor + 1;
    std::memcpy(record, "RAC2", 4);
    std::memcpy(record + 4, destination, 16);
    for (unsigned index = 0; index < 5; ++index)
        record[20 + index] = static_cast<uint8_t>(candidate >> (8U * (4U - index)));
    for (unsigned index = 0; index < 4; ++index)
        record[25 + index] = static_cast<uint8_t>(generation >> (8U * (3U - index)));
    const auto digest = checksum(record, sizeof(record) - 4);
    for (unsigned index = 0; index < 4; ++index)
        record[29 + index] = static_cast<uint8_t>(digest >> (8U * (3U - index)));
    if (!settings_store::put_blob(kNamespace, key, record, sizeof(record)))
    {
        if (status) *status = NextStatus::StorageUnavailable;
        return false;
    }
    out = candidate;
    if (status) *status = NextStatus::Ready;
    return true;
}
} // namespace platform::ui::reticulum_announce_clock
