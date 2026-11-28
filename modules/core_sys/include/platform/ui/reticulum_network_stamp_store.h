#pragma once

#include "chat/infra/reticulum/network_stamp_egress.h"
#include "platform/ui/settings_store.h"

namespace platform::ui::reticulum_network_stamp_store
{
// Public proof cache, independently bound to current identity/material/target
// by the egress owner after load. Three fixed64-byte records; no private keys.
inline bool load(void*, uint8_t purpose, chat::reticulum::NetworkStampProofRecord& record)
{
    if (purpose > 2) return false;
    char key[] = "nsp0";
    key[3] = static_cast<char>('0' + purpose);
    size_t size = 0;
    return settings_store::read_blob_into("rt_netproof", key, record.bytes, sizeof(record.bytes), &size) == settings_store::BlobReadResult::Ok &&
           size == sizeof(record.bytes);
}
inline bool save(void*, uint8_t purpose, const chat::reticulum::NetworkStampProofRecord& record)
{
    if (purpose > 2) return false;
    char key[] = "nsp0";
    key[3] = static_cast<char>('0' + purpose);
    return settings_store::put_blob("rt_netproof", key, record.bytes, sizeof(record.bytes));
}
inline chat::reticulum::NetworkStampEgress::Persistence port() { return {load, save, nullptr}; }
} // namespace platform::ui::reticulum_network_stamp_store
