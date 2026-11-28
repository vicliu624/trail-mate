/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once

#include "chat/infra/lxmf/lxmf_consumer_storage.h"
#include "chat/infra/lxmf/lxmf_envelope_view.h"
#include "chat/infra/lxmf/lxmf_msgpack.h"

namespace chat::lxmf
{
// Writes destination+source+canonical payload+full32 hash directly into one
// caller-owned buffer. No vector/canonical duplicate or full-envelope copy.
inline bool buildSignedPartView(const EnvelopeView& envelope,
                                runtime::ConsumerBuffer& output,
                                uint8_t message_hash[32],
                                const msgpack::Reader::MemoryPolicy* memory = nullptr)
{
    if (!message_hash) return false;
    std::memset(message_hash, 0, 32);
    output.clear();
    // ESP's declared small-resource decoded body boundary. Canonical output
    // may expand float32 to float64, so measure it rather than rejecting valid
    // non-minimal/optional-field wire merely because repacking is larger.
    if (envelope.packed_payload.size > 64U * 1024U) return false;
    msgpack::Reader::Output measure{
        [](const uint8_t*, size_t, void*)
        { return true; },
        nullptr, 0};
    if (!msgpack::signingPayloadTo(envelope.packed_payload.data, envelope.packed_payload.size, measure, memory) ||
        measure.size > SIZE_MAX - 64 || !output.reserve(measure.size + 64)) return false;
    if (!output.append(envelope.destination_hash, 16) || !output.append(envelope.source_hash, 16)) return false;
    msgpack::Reader::Output sink{runtime::ConsumerBuffer::appendCallback, &output, 0};
    if (!msgpack::signingPayloadTo(envelope.packed_payload.data, envelope.packed_payload.size, sink, memory) ||
        sink.size != measure.size)
    {
        std::memset(message_hash, 0, 32);
        output.clear();
        return false;
    }
    if (!reticulum::fullHashJoined(output.data(), output.size(), nullptr, 0, message_hash))
    {
        output.noteFailure();
        output.clear();
        return false;
    }
    if (!output.append(message_hash, 32))
    {
        std::memset(message_hash, 0, 32);
        output.clear();
        return false;
    }
    return true;
}
} // namespace chat::lxmf
