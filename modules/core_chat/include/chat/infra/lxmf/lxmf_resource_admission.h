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
#include "chat/infra/lxmf/lxmf_msgpack.h"
#include "chat/infra/lxmf/lxmf_resource_runtime.h"

namespace chat::lxmf::runtime
{
struct ResourceAdvertisementView
{
    struct Span
    {
        const uint8_t* bytes = nullptr;
        std::size_t length = 0;
        const uint8_t* data() const { return bytes; }
        std::size_t size() const { return length; }
        bool empty() const { return length == 0; }
    } request_id, hashmap;
    uint8_t resource_hash[32]{}, random_hash[4]{}, original_hash[32]{};
    uint32_t data_size = 0, transfer_size = 0, part_count = 0, segment_index = 0, total_segments = 0;
    uint8_t flags = 0;
};

// No allocating decoder runs before admission. Require each known field exactly
// once and consume the whole packet; otherwise identity/limits are ambiguous.
inline bool decodeResourceAdvertisementView(const uint8_t* bytes, std::size_t size,
                                            ResourceAdvertisementView* output)
{
    if (!bytes || !output || !size || size > reticulum::kReticulumMdu) return false;
    msgpack::Reader reader(bytes, size);
    uint32_t count = 0, seen = 0;
    if (!reader.map(count) || count != 11) return false;
    ResourceAdvertisementView value;
    constexpr char keys[] = "tdnhroilqfm";
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t* key = nullptr;
        std::size_t key_size = 0;
        if (!reader.binary(key, key_size) || key_size != 1) return false;
        const char* found = std::strchr(keys, *key);
        if (!*key || !found) return false;
        const auto bit = 1U << (found - keys);
        if (seen & bit) return false;
        seen |= bit;
        if (*key == 'q' && reader.peek() == 0xc0)
        {
            if (!reader.skip()) return false;
            continue;
        }
        if (*key == 'h' || *key == 'r' || *key == 'o' || *key == 'q' || *key == 'm')
        {
            const uint8_t* data = nullptr;
            std::size_t length = 0;
            if (!reader.binary(data, length)) return false;
            if (*key == 'q') value.request_id = {data, length};
            else if (*key == 'm') value.hashmap = {data, length};
            else
            {
                if (length != (*key == 'r' ? 4U : 32U)) return false;
                std::memcpy(*key == 'h' ? value.resource_hash : *key == 'r' ? value.random_hash
                                                                            : value.original_hash,
                            data, length);
            }
        }
        else
        {
            uint64_t number = 0;
            if (!reader.nonNegativeInteger(number) || number > UINT32_MAX) return false;
            switch (*key)
            {
            case 't':
                value.transfer_size = number;
                break;
            case 'd':
                value.data_size = number;
                break;
            case 'n':
                value.part_count = number;
                break;
            case 'i':
                value.segment_index = number;
                break;
            case 'l':
                value.total_segments = number;
                break;
            case 'f':
                if (number > UINT8_MAX) return false;
                value.flags = number;
                break;
            }
        }
    }
    if (!reader.finished() || seen != 0x7ff) return false;
    *output = value;
    return true;
}

inline bool sameResourceAdvertisement(const LinkResourceTransfer& resource,
                                      const ResourceAdvertisementView& value)
{
    return resource.data_size == value.data_size && resource.transfer_size == value.transfer_size &&
           resource.part_count == value.part_count && resource.flags == value.flags &&
           resource.segment_index == value.segment_index && resource.total_segments == value.total_segments &&
           std::memcmp(resource.random_hash, value.random_hash, 4) == 0 &&
           std::memcmp(resource.original_hash, value.original_hash, 32) == 0 &&
           resource.request_id.size() == value.request_id.size() &&
           (resource.request_id.empty() || std::memcmp(resource.request_id.data(), value.request_id.data(), value.request_id.size()) == 0) &&
           resource.hashmap.size() == value.hashmap.size() &&
           (resource.hashmap.empty() || std::memcmp(resource.hashmap.data(), value.hashmap.data(), value.hashmap.size()) == 0);
}

struct ResourceResponseView
{
    const uint8_t* request_id = nullptr;
    std::size_t request_size = 0, value_offset = 0, value_size = 0;
};

// Validate exactly one value without allocating canonical map metadata or
// recursing on the task stack. Resource responses support bounded nesting.
inline bool skipResourceResponseValue(msgpack::Reader& reader)
{
    uint32_t remaining[17]{1};
    unsigned depth = 0;
    for (;;)
    {
        if (!remaining[depth])
        {
            if (!depth) return true;
            --depth;
            continue;
        }
        --remaining[depth];
        const int tag = reader.peek();
        if (tag < 0) return false;
        const bool map = (tag & 0xf0) == 0x80 || tag == 0xde || tag == 0xdf;
        const bool array = (tag & 0xf0) == 0x90 || tag == 0xdc || tag == 0xdd;
        if (map || array)
        {
            uint32_t count = 0;
            if (depth == 16 || !(map ? reader.map(count) : reader.array(count)) || count > kEspResourceDataLimit) return false;
            remaining[++depth] = map ? count * 2U : count;
        }
        else if (!reader.skip()) return false;
    }
}

inline bool decodeResourceResponseView(const uint8_t* data, std::size_t size, ResourceResponseView& result)
{
    msgpack::Reader reader(data, size);
    uint32_t count = 0;
    if (!reader.array(count) || count != 2 || !reader.binary(result.request_id, result.request_size) || result.request_size != 16) return false;
    result.value_offset = reader.position();
    const bool nil = reader.peek() == 0xc0;
    if (!skipResourceResponseValue(reader) || !reader.finished()) return false;
    result.value_size = nil ? 0 : reader.position() - result.value_offset;
    return true;
}
} // namespace chat::lxmf::runtime
