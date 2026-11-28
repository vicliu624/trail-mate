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
#include "chat/infra/lxmf/lxmf_resource_runtime.h"
#include <bzlib.h>

namespace chat::lxmf::runtime
{
// Decode only into fallible owned storage. The admission lease reserves the
// maximum simultaneous wire/plain/output storage and bzip workspace up front.
inline bool decodeSmallResource(const LinkResourceTransfer& resource, const uint8_t key[64],
                                ResourceStorage<uint8_t>& payload, uint8_t proof[32])
{
    payload.clear();
    if (!key || !proof || !resource.encrypted || resource.split || resource.has_metadata ||
        resource.data_size > kEspResourceDataLimit || resource.transfer_size > kEspResourceWireLimit ||
        resource.received_bytes != resource.transfer_size) return false;
    ResourceStorage<uint8_t> wire, plain;
    if (!wire.reserve(resource.transfer_size)) return false;
    for (const auto& part : resource.parts)
    {
        if (part.empty() || part.size() > resource.transfer_size - wire.size() ||
            !wire.insert(wire.end(), part.begin(), part.end())) return false;
    }
    if (wire.size() != resource.transfer_size || !plain.resize(wire.size())) return false;
    std::size_t length = plain.size();
    if (!reticulum::tokenDecryptWithScratch(key, 64, wire.data(), wire.size(), plain.data(), &length,
                                            plain.data(), plain.size()) ||
        length < 4) return false;
    // Release the joined wire before allocating decoded output.
    wire.clear();
    if (!payload.resize(resource.data_size)) return false;
    if (resource.compressed)
    {
        struct Workspace
        {
            std::size_t allocated = 0;
        } workspace;
        bz_stream stream{};
        stream.opaque = &workspace;
        stream.bzalloc = [](void* context, int items, int size) -> void*
        {
            auto& budget = *static_cast<Workspace*>(context);
            if (items <= 0 || size <= 0 || std::size_t(items) > kEspResourceBzipWorkspace / std::size_t(size)) return nullptr;
            const std::size_t bytes = std::size_t(items) * std::size_t(size);
            if (bytes > kEspResourceBzipWorkspace - budget.allocated) return nullptr;
#if defined(ESP_PLATFORM)
            void* pointer = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
            void* pointer = std::malloc(bytes);
#endif
            if (pointer) budget.allocated += bytes;
            return pointer;
        };
        stream.bzfree = [](void*, void* pointer)
        {
            if (!pointer) return;
#if defined(ESP_PLATFORM)
            heap_caps_free(pointer);
#else
            std::free(pointer);
#endif
        };
        stream.next_in = reinterpret_cast<char*>(plain.data() + 4);
        stream.avail_in = static_cast<unsigned>(length - 4);
        stream.next_out = reinterpret_cast<char*>(payload.data());
        stream.avail_out = static_cast<unsigned>(payload.size());
        if (BZ2_bzDecompressInit(&stream, 0, 1) != BZ_OK) return false;
        int result;
        do
        {
            result = BZ2_bzDecompress(&stream);
        } while (result == BZ_OK && stream.avail_in && stream.avail_out);
        const bool valid = result == BZ_STREAM_END && stream.avail_in == 0 && stream.avail_out == 0;
        BZ2_bzDecompressEnd(&stream);
        if (!valid) return false;
    }
    else
    {
        if (length - 4 != payload.size()) return false;
        std::memcpy(payload.data(), plain.data() + 4, payload.size());
    }
    uint8_t hash[32];
    return reticulum::fullHashJoined(payload.data(), payload.size(), resource.random_hash, 4, hash) &&
           std::memcmp(hash, resource.resource_hash, 32) == 0 &&
           reticulum::fullHashJoined(payload.data(), payload.size(), resource.resource_hash, 32, proof);
}
} // namespace chat::lxmf::runtime
