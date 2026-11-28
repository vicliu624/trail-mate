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

#include "chat/infra/lxmf/lxmf_wire.h"
#include <cstring>

namespace chat::lxmf
{
// The caller retains the input until all synchronous consumers have finished.
// Identity/signature bytes are copied; only the potentially large body borrows.
struct EnvelopeView
{
    uint8_t destination_hash[reticulum::kTruncatedHashSize] = {};
    uint8_t source_hash[reticulum::kTruncatedHashSize] = {};
    uint8_t signature[reticulum::kSignatureSize] = {};
    ByteSpan packed_payload;
    bool embedded_destination = false;
};

inline bool unpackEnvelopeViewForDestination(const uint8_t expected[16],
                                             const uint8_t* input, size_t size,
                                             EnvelopeView* output)
{
    if (!output) return false;
    *output = {};
    if (!expected || !input || size < 80) return false;
    EnvelopeView view;
    view.embedded_destination = size >= 96 && std::memcmp(input, expected, 16) == 0;
    const size_t prefix = view.embedded_destination ? 16 : 0;
    std::memcpy(view.destination_hash, expected, 16);
    std::memcpy(view.source_hash, input + prefix, 16);
    std::memcpy(view.signature, input + prefix + 16, 64);
    view.packed_payload = {input + prefix + 80, size - prefix - 80};
    *output = view;
    return true;
}
} // namespace chat::lxmf
