/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace chat
{
struct LxmfTicketKey
{
    std::array<uint8_t, 16> local_source{}, remote_destination{};
    bool valid() const
    {
        uint8_t local = 0, remote = 0;
        for (size_t i = 0; i < 16; ++i)
        {
            local |= local_source[i];
            remote |= remote_destination[i];
        }
        return local && remote;
    }
    bool operator==(const LxmfTicketKey& other) const
    {
        return local_source == other.local_source && remote_destination == other.remote_destination;
    }
};
struct LxmfDeliveryTicket
{
    LxmfTicketKey key;
    std::array<uint8_t, 16> bytes{};
    double expires_s = 0;
    bool live(double now_s) const
    {
        // A ticket of sixteen zero bytes is still a valid bytes value upstream.
        return key.valid() && std::isfinite(now_s) && now_s > 0 && std::isfinite(expires_s) && expires_s > now_s;
    }
};
struct LxmfTicketRequestBinding
{
    uint64_t generation = 0, token = 0;
    bool valid() const { return generation && token; }
};
enum class LxmfTicketOperation : uint8_t
{
    Recall,
    Remember
};
enum class LxmfTicketAdmission : uint8_t
{
    Queued,
    Full,
    Invalid,
    Unavailable,
    Stale,
    Stopped
};
enum class LxmfTicketResultStatus : uint8_t
{
    Found,
    Missing,
    Expired,
    Committed,
    StorageError,
    ClockUnavailable,
    Stale
};
struct LxmfTicketResult
{
    LxmfTicketKey key;
    LxmfTicketRequestBinding binding;
    LxmfDeliveryTicket ticket;
    LxmfTicketOperation operation = LxmfTicketOperation::Recall;
    LxmfTicketResultStatus status = LxmfTicketResultStatus::StorageError;
    int storage_error = 0;
    // A generation can change during SQLite's commit. Stale does not imply
    // rollback: this flag preserves the actual effect without exposing a ticket.
    bool write_committed = false;
};
} // namespace chat
