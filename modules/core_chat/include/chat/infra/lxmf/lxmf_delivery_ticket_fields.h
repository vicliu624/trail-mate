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
#include "chat/domain/lxmf_delivery_ticket.h"
#include "chat/infra/lxmf/lxmf_msgpack.h"
#include <cstring>

namespace chat::lxmf
{
enum class DeliveryTicketFieldStatus : uint8_t
{
    Missing,
    Invalid,
    Present
};

// This is a bounded field extractor, not authentication. Call it only after the
// destination, source and canonical first-four signature have been verified.
// The copied expiry still requires a trusted clock check before admission/use.
inline DeliveryTicketFieldStatus extractDeliveryTicketField(ByteSpan payload, const LxmfTicketKey& authenticated_key,
                                                            LxmfDeliveryTicket& output)
{
    output = {};
    if (!authenticated_key.valid() || !payload.data || payload.size > msgpack::kMaxPayloadBytes)
        return DeliveryTicketFieldStatus::Invalid;
    msgpack::Reader reader(payload.data, payload.size);
    uint32_t elements = 0, fields = 0;
    if (!reader.array(elements) || elements < 4 || !reader.skip() || !reader.skip() || !reader.skip() || !reader.map(fields))
        return DeliveryTicketFieldStatus::Invalid;
    DeliveryTicketFieldStatus status = DeliveryTicketFieldStatus::Missing;
    LxmfDeliveryTicket ticket;
    ticket.key = authenticated_key;
    bool found = false;
    for (uint32_t index = 0; index < fields; ++index)
    {
        auto key_reader = reader;
        uint32_t key = 0;
        const bool numeric = key_reader.fieldKey(key);
        if (numeric) reader = key_reader;
        else if (!reader.skip()) return DeliveryTicketFieldStatus::Invalid;
        if (numeric && key == 0x0c)
        {
            // The pinned upstream MessagePack decoder rejects duplicate keys.
            if (found) return DeliveryTicketFieldStatus::Invalid;
            found = true;
            auto value = reader;
            uint32_t count = 0;
            const uint8_t* bytes = nullptr;
            size_t size = 0;
            bool valid = value.array(count) && count >= 2 && value.number(ticket.expires_s) && std::isfinite(ticket.expires_s);
            // Reader::binary accepts both strings and bytes; FIELD_TICKET
            // specifically requires bytes, including sixteen zero bytes.
            const int tag = value.peek();
            valid = valid && tag >= 0xc4 && tag <= 0xc6 && value.binary(bytes, size) && size == ticket.bytes.size();
            if (valid)
            {
                std::memcpy(ticket.bytes.data(), bytes, size);
                for (uint32_t extra = 2; extra < count; ++extra)
                    if (!value.skip()) return DeliveryTicketFieldStatus::Invalid;
            }
            status = valid ? DeliveryTicketFieldStatus::Present : DeliveryTicketFieldStatus::Invalid;
        }
        if (!reader.skip()) return DeliveryTicketFieldStatus::Invalid;
    }
    for (uint32_t index = 4; index < elements; ++index)
        if (!reader.skip()) return DeliveryTicketFieldStatus::Invalid;
    if (!reader.finished()) return DeliveryTicketFieldStatus::Invalid;
    if (status == DeliveryTicketFieldStatus::Present) output = ticket;
    return status;
}
} // namespace chat::lxmf
