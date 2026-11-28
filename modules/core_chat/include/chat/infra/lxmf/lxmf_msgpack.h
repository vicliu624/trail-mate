/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 * Any u-msgpack-python-derived portions retain Copyright (c) 2013-2020
 * vsergeev / Ivan (Vanya) A. Sergeev; see LICENSES/u-msgpack-python-MIT.txt.
 */

#pragma once

#include "chat/infra/lxmf/lxmf_memory.h"
#include "platform/memory/psram_ptr.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace chat::lxmf::msgpack
{
// A bounded LXM reader. Canonical output follows the default upstream
// umsgpack representation, including promotion of float32 to float64.
constexpr std::size_t kMaxPayloadBytes = 3U * 1024U * 1024U;
constexpr unsigned kMaxDepth = 32;
class Reader
{
  public:
    struct Output
    {
        BinItemCallback append = nullptr;
        void* context = nullptr;
        std::size_t size = 0;
        bool write(const uint8_t* bytes, std::size_t count)
        {
            if (size > kMaxPayloadBytes || count > kMaxPayloadBytes - size ||
                !append || !append(bytes, count, context)) return false;
            size += count;
            return true;
        }
    };
    struct MemoryPolicy
    {
        bool (*reserve)(std::size_t, void*) = nullptr;
        void (*release)(std::size_t, void*) = nullptr;
        void* context = nullptr;
        void (*allocation_failed)(void*) = nullptr;
    };
    Reader(const uint8_t* bytes, std::size_t size) : bytes_(bytes), size_(size) {}
    Reader(const uint8_t* bytes, std::size_t size, const MemoryPolicy* memory)
        : bytes_(bytes), size_(size), memory_(memory) {}
    std::size_t position() const { return position_; }
    bool finished() const { return position_ == size_; }
    int peek() const { return bytes_ && position_ < size_ ? bytes_[position_] : -1; }
    bool array(uint32_t& count) { return container(false, count); }
    bool map(uint32_t& count) { return container(true, count); }
    bool unsignedInteger(uint64_t& value)
    {
        const int tag = peek();
        if (tag < 0) return false;
        if (tag <= 0x7f)
        {
            ++position_;
            value = static_cast<uint64_t>(tag);
            return true;
        }
        if (tag < 0xcc || tag > 0xcf) return false;
        ++position_;
        return integerBytes(1U << (tag - 0xcc), value);
    }
    bool number(double& value)
    {
        const int tag = peek();
        uint64_t raw = 0;
        if (tag == 0xca || tag == 0xcb)
        {
            ++position_;
            if (!integerBytes(tag == 0xca ? 4 : 8, raw)) return false;
            if (tag == 0xca)
            {
                const uint32_t bits = static_cast<uint32_t>(raw);
                float decoded = 0;
                std::memcpy(&decoded, &bits, sizeof(decoded));
                value = decoded;
            }
            else std::memcpy(&value, &raw, sizeof(value));
            return true;
        }
        int64_t signed_value = 0;
        if (tag >= 0xe0 || (tag >= 0xd0 && tag <= 0xd3))
        {
            if (!signedInteger(signed_value)) return false;
            value = static_cast<double>(signed_value);
            return true;
        }
        if (!unsignedInteger(raw)) return false;
        value = static_cast<double>(raw);
        return true;
    }
    bool nonNegativeInteger(uint64_t& value)
    {
        Reader next = *this;
        uint64_t unsigned_value = 0;
        if (next.unsignedInteger(unsigned_value))
        {
            value = unsigned_value;
            *this = next;
            return true;
        }
        next = *this;
        const int tag = next.peek();
        int64_t signed_value = 0;
        if (tag < 0xd0 || tag > 0xd3 || !next.signedInteger(signed_value) || signed_value < 0)
            return false;
        value = static_cast<uint64_t>(signed_value);
        *this = next;
        return true;
    }
    bool fieldKey(uint32_t& value)
    {
        Reader next = *this;
        uint64_t integer = 0;
        if (next.nonNegativeInteger(integer))
        {
            if (integer > UINT32_MAX) return false;
            value = static_cast<uint32_t>(integer);
        }
        else
        {
            next = *this;
            if (next.peek() != 0xca && next.peek() != 0xcb) return false;
            double number = 0;
            if (!next.number(number) || !std::isfinite(number) || number < 0 || number > UINT32_MAX) return false;
            value = static_cast<uint32_t>(number);
            if (static_cast<double>(value) != number) return false;
        }
        // Upstream Python maps compare integral float and integer keys by value.
        *this = next;
        return true;
    }
    bool binary(const uint8_t*& data, std::size_t& length)
    {
        const int tag = peek();
        if (tag < 0) return false;
        uint64_t count = 0;
        ++position_;
        if ((tag & 0xe0) == 0xa0) count = static_cast<unsigned>(tag & 31);
        else if (tag >= 0xc4 && tag <= 0xc6)
        {
            if (!integerBytes(1U << (tag - 0xc4), count)) return false;
        }
        else if (tag >= 0xd9 && tag <= 0xdb)
        {
            if (!integerBytes(1U << (tag - 0xd9), count)) return false;
        }
        else return false;
        if (count > size_ - position_) return false;
        const bool string = (tag & 0xe0) == 0xa0 || (tag >= 0xd9 && tag <= 0xdb);
        if (string && !validUtf8(bytes_ + position_, static_cast<std::size_t>(count))) return false;
        data = bytes_ + position_;
        length = static_cast<std::size_t>(count);
        position_ += length;
        return true;
    }
    bool skip(unsigned depth = 0) { return object(nullptr, depth); }
    bool canonical(runtime::RuntimeByteBuffer& output)
    {
        Output sink{appendVector, &output, output.size()};
        return canonicalTo(sink);
    }
    bool canonicalTo(Output& output) { return object(&output, 0); }

  private:
    const uint8_t* bytes_ = nullptr;
    std::size_t size_ = 0, position_ = 0;
    const MemoryPolicy* memory_ = nullptr;
    static bool appendVector(const uint8_t* bytes, std::size_t size, void* context)
    {
        auto& output = *static_cast<runtime::RuntimeByteBuffer*>(context);
        output.insert(output.end(), bytes, bytes + size);
        return true;
    }
    // Additional live map metadata is bounded independently of payload/output
    // storage. Logical charging keeps this limit identical on 32/64-bit hosts.
    static constexpr std::size_t kMapMetadataBudget = 64U * 1024U;
    struct Budget
    {
        std::size_t remaining = kMapMetadataBudget;
        const MemoryPolicy* memory = nullptr;
    };
    struct Reservation
    {
        const MemoryPolicy* memory;
        std::size_t size = 0;
        explicit Reservation(const MemoryPolicy* policy) : memory(policy) {}
        bool acquire(std::size_t count)
        {
            if (memory && memory->reserve && !memory->reserve(count, memory->context)) return false;
            size = count;
            return true;
        }
        ~Reservation()
        {
            if (size && memory && memory->release) memory->release(size, memory->context);
        }
    };
    struct MapEntry
    {
        std::size_t key_start = 0, key_size = 0, value_start = 0, value_size = 0;
        uint64_t fingerprint = 0;
    };
    struct MapStorage
    {
        Budget& budget;
        MapEntry* entries = nullptr;
        std::size_t charged = 0;
        bool valid = false;
        MapStorage(Budget& owner, uint32_t count) : budget(owner)
        {
            static_assert(sizeof(MapEntry) <= 64);
            if (budget.remaining / 64U < 3U || count > budget.remaining / 64U - 3U) return;
            if (count)
            {
                entries = static_cast<MapEntry*>(::platform::memory::allocatePsram(count * sizeof(MapEntry)));
                if (!entries)
                {
                    if (budget.memory && budget.memory->allocation_failed)
                        budget.memory->allocation_failed(budget.memory->context);
                    return;
                }
            }
            charged = (std::size_t{count} + 3U) * 64U;
            budget.remaining -= charged;
            valid = true;
        }
        ~MapStorage()
        {
            ::platform::memory::freePsram(entries);
            budget.remaining += charged;
        }
    };
    struct MapFrame
    {
        MapStorage storage;
        ::platform::memory::PsramPtr<Reader> key, value;
        std::size_t key_start = 0, key_size = 0;
        uint64_t fingerprint = 0;
        uint32_t used = 0, index = 0, candidate = 0, selected = 0;
        bool array_key = false;
        MapFrame(Budget& budget, uint32_t count) : storage(budget, count) {}
    };
    enum class KeyKind : uint8_t
    {
        Unsigned,
        Signed,
        Real,
        Nil,
        Binary,
        String,
        Extension,
        Array
    };
    struct KeyAtom
    {
        KeyKind kind = KeyKind::Nil;
        uint64_t number = 0;
        const uint8_t* data = nullptr;
        std::size_t size = 0;
        uint32_t count = 0;
        bool unordered = false;
    };
    static bool validUtf8(const uint8_t* bytes, std::size_t size)
    {
        for (std::size_t at = 0; at < size;)
        {
            const auto first = bytes[at];
            const unsigned width = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2
                                                  : first >= 0xe0 && first <= 0xef   ? 3
                                                  : first >= 0xf0 && first <= 0xf4   ? 4
                                                                                     : 0;
            if (!width || width > size - at) return false;
            for (unsigned index = 1; index < width; ++index)
                if ((bytes[at + index] & 0xc0) != 0x80) return false;
            if ((first == 0xe0 && bytes[at + 1] < 0xa0) || (first == 0xed && bytes[at + 1] >= 0xa0) ||
                (first == 0xf0 && bytes[at + 1] < 0x90) || (first == 0xf4 && bytes[at + 1] >= 0x90)) return false;
            at += width;
        }
        return true;
    }
    bool extension(const uint8_t*& data, std::size_t& size, uint64_t& type)
    {
        const int tag = peek();
        if (!((tag >= 0xc7 && tag <= 0xc9) || (tag >= 0xd4 && tag <= 0xd8))) return false;
        ++position_;
        uint64_t count = 0;
        if (tag >= 0xd4) count = 1U << (tag - 0xd4);
        else if (!integerBytes(1U << (tag - 0xc7), count)) return false;
        if (!integerBytes(1, type) || count > size_ - position_) return false;
        data = bytes_ + position_;
        size = static_cast<std::size_t>(count);
        position_ += size;
        return true;
    }
    bool keyAtom(KeyAtom& atom)
    {
        const int tag = peek();
        if (tag < 0) return false;
        if ((tag & 0xf0) == 0x90 || tag == 0xdc || tag == 0xdd)
        {
            atom.kind = KeyKind::Array;
            return array(atom.count);
        }
        if (tag == 0xc0)
        {
            ++position_;
            return true;
        }
        if (tag == 0xc2 || tag == 0xc3)
        {
            ++position_;
            atom.kind = KeyKind::Unsigned;
            atom.number = tag == 0xc3;
            return true;
        }
        if (tag <= 0x7f || (tag >= 0xcc && tag <= 0xcf))
        {
            atom.kind = KeyKind::Unsigned;
            return unsignedInteger(atom.number);
        }
        if (tag >= 0xe0 || (tag >= 0xd0 && tag <= 0xd3))
        {
            int64_t value = 0;
            if (!signedInteger(value)) return false;
            atom.kind = value < 0 ? KeyKind::Signed : KeyKind::Unsigned;
            atom.number = static_cast<uint64_t>(value);
            return true;
        }
        if (tag == 0xca || tag == 0xcb)
        {
            double value = 0;
            if (!number(value)) return false;
            if (std::isfinite(value) && value >= 0 && value < 18446744073709551616.0)
            {
                const auto integer = static_cast<uint64_t>(value);
                if (static_cast<double>(integer) == value)
                {
                    atom.kind = KeyKind::Unsigned;
                    atom.number = integer;
                    return true;
                }
            }
            if (std::isfinite(value) && value < 0 && value >= -9223372036854775808.0)
            {
                const auto integer = static_cast<int64_t>(value);
                if (static_cast<double>(integer) == value)
                {
                    atom.kind = KeyKind::Signed;
                    atom.number = static_cast<uint64_t>(integer);
                    return true;
                }
            }
            atom.kind = KeyKind::Real;
            atom.unordered = std::isnan(value);
            std::memcpy(&atom.number, &value, sizeof(value));
            return true;
        }
        if ((tag & 0xe0) == 0xa0 || (tag >= 0xc4 && tag <= 0xc6) || (tag >= 0xd9 && tag <= 0xdb))
        {
            atom.kind = ((tag & 0xe0) == 0xa0 || tag >= 0xd9) ? KeyKind::String : KeyKind::Binary;
            return binary(atom.data, atom.size);
        }
        atom.kind = KeyKind::Extension;
        return extension(atom.data, atom.size, atom.number); // Maps, including inside array keys, are unhashable.
    }
    static void hashByte(uint64_t& value, uint8_t byte) { value = (value ^ byte) * UINT64_C(1099511628211); }
    static void hashNumber(uint64_t& value, uint64_t number)
    {
        for (unsigned index = 0; index < 8; ++index)
        {
            hashByte(value, static_cast<uint8_t>(number));
            number >>= 8;
        }
    }
    bool keyFingerprint(uint64_t& value, unsigned depth)
    {
        // Iterative tuple traversal keeps nested keys off recursive task stacks.
        std::array<uint32_t, kMaxDepth + 1> remaining{};
        unsigned level = 0;
        remaining[0] = 1;
        value = UINT64_C(14695981039346656037);
        for (;;)
        {
            if (!remaining[level])
            {
                if (!level) return true;
                --level;
                continue;
            }
            --remaining[level];
            KeyAtom atom;
            if (depth + level > kMaxDepth || !keyAtom(atom)) return false;
            hashByte(value, static_cast<uint8_t>(atom.kind));
            hashNumber(value, atom.number);
            hashNumber(value, atom.size);
            hashNumber(value, atom.count);
            for (std::size_t index = 0; index < atom.size; ++index) hashByte(value, atom.data[index]);
            if (atom.count)
            {
                if (depth + level >= kMaxDepth) return false;
                remaining[++level] = atom.count;
            }
        }
    }
    static bool equalKeys(const uint8_t* left, std::size_t left_size, const uint8_t* right, std::size_t right_size, unsigned depth)
    {
        Reader a(left, left_size), b(right, right_size);
        std::array<uint32_t, kMaxDepth + 1> remaining{};
        unsigned level = 0;
        remaining[0] = 1;
        for (;;)
        {
            if (!remaining[level])
            {
                if (!level) return a.finished() && b.finished();
                --level;
                continue;
            }
            --remaining[level];
            KeyAtom first, second;
            if (depth + level > kMaxDepth || !a.keyAtom(first) || !b.keyAtom(second) ||
                first.unordered || second.unordered || first.kind != second.kind || first.number != second.number ||
                first.size != second.size || first.count != second.count ||
                (first.size && std::memcmp(first.data, second.data, first.size))) return false;
            if (first.count)
            {
                if (depth + level >= kMaxDepth) return false;
                remaining[++level] = first.count;
            }
        }
    }
    bool mapObject(Output* out, unsigned depth, Budget& budget, uint32_t count)
    {
        if (!count) return length(out, 0, 0x80);
        // Map control state, entries and replay cursors share the same bounded
        // PSRAM budget. Deep maps must not retain these on the mesh task stack.
        static_assert(sizeof(MapFrame) + 2U * sizeof(Reader) <= 3U * 64U);
        if (budget.remaining / 64U < 3U || count > budget.remaining / 64U - 3U) return false;
        Reservation reservation(budget.memory);
        if (!reservation.acquire((std::size_t{count} + 3U) * 64U)) return false;
        ::platform::memory::PsramPtr<MapFrame> frame(::platform::memory::createPsram<MapFrame>(budget, count));
        if (!frame)
        {
            if (budget.memory && budget.memory->allocation_failed) budget.memory->allocation_failed(budget.memory->context);
            return false;
        }
        if (!frame->storage.valid) return false;
        for (; frame->index < count; ++frame->index)
        {
            frame->key_start = position_;
            const int tag = peek();
            frame->array_key = (tag & 0xf0) == 0x90 || tag == 0xdc || tag == 0xdd;
            if (!keyFingerprint(frame->fingerprint, depth + 1)) return false;
            frame->key_size = position_ - frame->key_start;
            frame->selected = frame->used;
            for (frame->candidate = 0; frame->candidate < frame->used; ++frame->candidate)
            {
                const auto& entry = frame->storage.entries[frame->candidate];
                // Fingerprints are an accelerator only: full semantic equality
                // resolves collisions, including uint64/float and NaN keys.
                if (entry.fingerprint == frame->fingerprint && equalKeys(bytes_ + frame->key_start, frame->key_size, bytes_ + entry.key_start, entry.key_size, depth + 1))
                {
                    frame->selected = frame->candidate;
                    break;
                }
            }
            if (frame->selected != frame->used && !frame->array_key) return false;
            if (frame->selected == frame->used)
            {
                auto* entry = ::new (frame->storage.entries + frame->used++) MapEntry{};
                entry->key_start = frame->key_start;
                entry->key_size = frame->key_size;
                entry->fingerprint = frame->fingerprint;
            }
            auto& entry = frame->storage.entries[frame->selected];
            entry.value_start = position_;
            if (!object(nullptr, depth + 1, budget)) return false;
            entry.value_size = position_ - entry.value_start;
        }
        if (!length(out, frame->used, 0x80)) return false;
        if (out)
        {
            frame->key.reset(::platform::memory::createPsram<Reader>(nullptr, 0));
            if (!frame->key)
            {
                if (budget.memory && budget.memory->allocation_failed) budget.memory->allocation_failed(budget.memory->context);
                return false;
            }
            frame->value.reset(::platform::memory::createPsram<Reader>(nullptr, 0));
            if (!frame->value)
            {
                if (budget.memory && budget.memory->allocation_failed) budget.memory->allocation_failed(budget.memory->context);
                return false;
            }
            for (frame->index = 0; frame->index < frame->used; ++frame->index)
            {
                const auto& entry = frame->storage.entries[frame->index];
                *frame->key = Reader(bytes_ + entry.key_start, entry.key_size);
                *frame->value = Reader(bytes_ + entry.value_start, entry.value_size);
                if (!frame->key->object(out, depth + 1, budget) || !frame->key->finished() || !frame->value->object(out, depth + 1, budget) || !frame->value->finished()) return false;
            }
        }
        return true;
    }
    bool integerBytes(unsigned count, uint64_t& value)
    {
        if (!bytes_ || position_ > size_ || count > size_ - position_) return false;
        value = 0;
        while (count--) value = (value << 8) | bytes_[position_++];
        return true;
    }
    bool signedInteger(int64_t& value)
    {
        const int tag = peek();
        if (tag < 0) return false;
        ++position_;
        if (tag >= 0xe0)
        {
            value = tag - 256;
            return true;
        }
        if (tag < 0xd0 || tag > 0xd3) return false;
        const unsigned count = 1U << (tag - 0xd0);
        uint64_t bits = 0;
        if (!integerBytes(count, bits)) return false;
        if (count < 8 && (bits & (uint64_t{1} << (count * 8 - 1))))
            bits |= UINT64_MAX << (count * 8);
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }
    bool container(bool is_map, uint32_t& count)
    {
        const int tag = peek();
        if (tag < 0) return false;
        ++position_;
        uint64_t value = 0;
        if ((tag & 0xf0) == (is_map ? 0x80 : 0x90)) value = static_cast<unsigned>(tag & 15);
        else if (tag == (is_map ? 0xde : 0xdc) || tag == (is_map ? 0xdf : 0xdd))
        {
            if (!integerBytes((tag == 0xde || tag == 0xdc) ? 2 : 4, value)) return false;
        }
        else return false;
        if (value > (size_ - position_) / (is_map ? 2U : 1U)) return false;
        count = static_cast<uint32_t>(value);
        return true;
    }
    static bool byte(Output* out, uint8_t value)
    {
        if (!out) return true;
        return out->write(&value, 1);
    }
    static bool big(Output* out, uint64_t value, unsigned size)
    {
        while (size--)
            if (!byte(out, static_cast<uint8_t>(value >> (size * 8)))) return false;
        return true;
    }
    static bool uintValue(Output* out, uint64_t value)
    {
        if (value <= 0x7f) return byte(out, static_cast<uint8_t>(value));
        const unsigned size = value <= UINT8_MAX ? 1 : value <= UINT16_MAX ? 2
                                                   : value <= UINT32_MAX   ? 4
                                                                           : 8;
        return byte(out, size == 1 ? 0xcc : size == 2 ? 0xcd
                                        : size == 4   ? 0xce
                                                      : 0xcf) &&
               big(out, value, size);
    }
    static bool length(Output* out, uint32_t size, uint8_t family)
    {
        if (family == 0x90 || family == 0x80)
        {
            if (size <= 15) return byte(out, static_cast<uint8_t>(family | size));
            return byte(out, family == 0x90 ? (size <= UINT16_MAX ? 0xdc : 0xdd) : (size <= UINT16_MAX ? 0xde : 0xdf)) &&
                   big(out, size, size <= UINT16_MAX ? 2 : 4);
        }
        if (family == 0xa0 && size <= 31) return byte(out, static_cast<uint8_t>(0xa0 | size));
        const uint8_t base = family == 0xa0 ? 0xd9 : 0xc4;
        const unsigned bytes = size <= UINT8_MAX ? 1 : size <= UINT16_MAX ? 2
                                                                          : 4;
        return byte(out, static_cast<uint8_t>(base + (bytes == 1 ? 0 : bytes == 2 ? 1
                                                                                  : 2))) &&
               big(out, size, bytes);
    }
    bool object(Output* out, unsigned depth)
    {
        Budget budget;
        budget.memory = memory_;
        return object(out, depth, budget);
    }
    bool object(Output* out, unsigned depth, Budget& budget)
    {
        if (depth > kMaxDepth) return false;
        const int tag = peek();
        if (tag < 0) return false;
        if (tag <= 0x7f || (tag >= 0xcc && tag <= 0xcf))
        {
            uint64_t value = 0;
            return unsignedInteger(value) && uintValue(out, value);
        }
        if (tag >= 0xe0 || (tag >= 0xd0 && tag <= 0xd3))
        {
            int64_t value = 0;
            if (!signedInteger(value)) return false;
            if (value >= 0) return uintValue(out, static_cast<uint64_t>(value));
            if (value >= -32) return byte(out, static_cast<uint8_t>(value));
            const unsigned size = value >= INT8_MIN ? 1 : value >= INT16_MIN ? 2
                                                      : value >= INT32_MIN   ? 4
                                                                             : 8;
            return byte(out, size == 1 ? 0xd0 : size == 2 ? 0xd1
                                            : size == 4   ? 0xd2
                                                          : 0xd3) &&
                   big(out, static_cast<uint64_t>(value), size);
        }
        if (tag == 0xc0 || tag == 0xc2 || tag == 0xc3)
        {
            ++position_;
            return byte(out, static_cast<uint8_t>(tag));
        }
        if (tag == 0xca || tag == 0xcb)
        {
            double value = 0;
            uint64_t bits = 0;
            if (!number(value)) return false;
            std::memcpy(&bits, &value, sizeof(bits));
            return byte(out, 0xcb) && big(out, bits, 8);
        }
        if ((tag & 0xf0) == 0x80 || (tag & 0xf0) == 0x90 || (tag >= 0xdc && tag <= 0xdf))
        {
            const bool is_map = (tag & 0xf0) == 0x80 || tag == 0xde || tag == 0xdf;
            uint32_t count = 0;
            if (!container(is_map, count)) return false;
            if (is_map) return mapObject(out, depth, budget, count);
            if (!length(out, count, 0x90)) return false;
            for (uint32_t index = 0; index < count; ++index)
                if (!object(out, depth + 1, budget)) return false;
            return true;
        }
        if ((tag & 0xe0) == 0xa0 || (tag >= 0xc4 && tag <= 0xc6) || (tag >= 0xd9 && tag <= 0xdb))
        {
            const uint8_t* data = nullptr;
            std::size_t size = 0;
            if (!binary(data, size) || !length(out, static_cast<uint32_t>(size), (tag & 0xe0) == 0xa0 || tag >= 0xd9 ? 0xa0 : 0xc4)) return false;
            if (out)
            {
                if (!out->write(data, size)) return false;
            }
            return true;
        }
        // Extension payloads are opaque; preserve their type and canonical size.
        if ((tag >= 0xc7 && tag <= 0xc9) || (tag >= 0xd4 && tag <= 0xd8))
        {
            ++position_;
            uint64_t size = 0, type = 0;
            if (tag >= 0xd4) size = 1U << (tag - 0xd4);
            else if (!integerBytes(1U << (tag - 0xc7), size)) return false;
            if (!integerBytes(1, type) || size > size_ - position_) return false;
            const int fixed = size == 1 ? 0xd4 : size == 2 ? 0xd5
                                             : size == 4   ? 0xd6
                                             : size == 8   ? 0xd7
                                             : size == 16  ? 0xd8
                                                           : 0;
            if (fixed)
            {
                if (!byte(out, static_cast<uint8_t>(fixed))) return false;
            }
            else
            {
                const unsigned width = size <= UINT8_MAX ? 1 : size <= UINT16_MAX ? 2
                                                                                  : 4;
                if (!byte(out, width == 1 ? 0xc7 : width == 2 ? 0xc8
                                                              : 0xc9) ||
                    !big(out, size, width)) return false;
            }
            if (!byte(out, static_cast<uint8_t>(type))) return false;
            if (out)
            {
                if (!out->write(bytes_ + position_, static_cast<std::size_t>(size))) return false;
            }
            position_ += static_cast<std::size_t>(size);
            return true;
        }
        return false;
    }
};

// The sink owns its output and reports failure without throwing. Four-field
// messages retain their original bytes; later fields cause upstream repacking
// of the first four, including semantic map keys and float32 promotion.
inline bool signingPayloadTo(const uint8_t* data, std::size_t size,
                             Reader::Output& output,
                             const Reader::MemoryPolicy* memory = nullptr)
{
    if (!data || size > kMaxPayloadBytes) return false;
    Reader validation(data, size, memory);
    if (!validation.skip() || !validation.finished()) return false;
    Reader reader(data, size, memory);
    uint32_t fields = 0;
    if (!reader.array(fields) || fields < 4) return false;
    if (fields == 4) return output.write(data, size);
    const uint8_t header = 0x94;
    if (!output.write(&header, 1)) return false;
    for (unsigned field = 0; field < 4; ++field)
        if (!reader.canonicalTo(output)) return false;
    for (uint32_t field = 4; field < fields; ++field)
        if (!reader.skip()) return false;
    return reader.finished();
}

inline bool signingPayload(const uint8_t* data, std::size_t size,
                           runtime::RuntimeByteBuffer& storage,
                           const uint8_t*& signed_data, std::size_t& signed_size)
{
    if (!data || size > kMaxPayloadBytes) return false;
    Reader validation(data, size);
    if (!validation.skip() || !validation.finished()) return false;
    Reader reader(data, size);
    uint32_t fields = 0;
    if (!reader.array(fields) || fields < 4) return false;
    if (fields == 4)
    {
        signed_data = data; // Upstream retains the original four-field wire.
        signed_size = size;
        return true;
    }
    storage.clear();
    storage.push_back(0x94);
    for (unsigned field = 0; field < 4; ++field)
        if (!reader.canonical(storage)) return false;
    for (uint32_t field = 4; field < fields; ++field)
        if (!reader.skip()) return false;
    if (!reader.finished()) return false;
    signed_data = storage.data();
    signed_size = storage.size();
    return true;
}
} // namespace chat::lxmf::msgpack
