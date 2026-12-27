#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

namespace ui::skin::packed
{
// TMAP v1 is a single FFat file. All offsets are little-endian. Forty
// logical LVGL files retain their original RGB565A8 header and TMAI digest.
// Small icons decompress directly into the LVGL draw buffer. The large
// logo consists of independent RGB and alpha rows for random access.
class Image
{
  public:
    static constexpr unsigned kPackLimit = 96 * 1024;

    template <class File>
    bool open(File& file, unsigned id, unsigned w, unsigned h)
    {
        constexpr uint8_t prefix[] = {'T', 'M', 'A', 'P', 1, 0, 40, 0};
        constexpr unsigned table_end = sizeof(prefix) + 41 * sizeof(uint32_t);
        *this = {};
        if (!id || id > 40 || !w || !h || file.size() <= table_end || file.size() > kPackLimit ||
            (id == 18 ? (w != 243 || h != 160) : (w > 64 || h > 64)))
            return false;
        uint32_t edges[2];
        if (!at(file, 0, edges, sizeof(edges)) || std::memcmp(edges, prefix, sizeof(prefix)) ||
            !at(file, sizeof(prefix) + (id - 1) * 4, edges, sizeof(edges)))
            return false;
        if (edges[0] < table_end || edges[1] > file.size() || edges[0] >= edges[1] ||
            edges[1] - edges[0] <= kHeader || (id == 1 && edges[0] != table_end) ||
            (id == 40 && edges[1] != file.size()))
            return false;
        const uint16_t expected[] = {0x1419, 0, uint16_t(w), uint16_t(h), uint16_t(2 * w), 0};
        uint16_t header[6];
        if (!at(file, edges[0], header, sizeof(header)) || std::memcmp(header, expected, sizeof(header)))
            return false;
        begin_ = edges[0] + kHeader;
        end_ = edges[1];
        width_ = w;
        height_ = h;
        return true;
    }

    bool active() const { return begin_ != 0; }
    unsigned position() const { return position_; }
    unsigned size() const { return kHeader + 3u * width_ * height_; }
    bool seek(unsigned offset)
    {
        if (!active() || offset > size()) return false;
        position_ = offset;
        return true;
    }

    template <class File>
    unsigned read(File& file, void* dest, unsigned count)
    {
        if (!active() || !dest || !count || position_ >= size()) return 0;
        auto* out = static_cast<uint8_t*>(dest);
        if (count > size() - position_) count = size() - position_;
        unsigned offset = position_;
        unsigned left = count;
        if (offset < kHeader)
        {
            const unsigned n = left < kHeader - offset ? left : kHeader - offset;
            const uint16_t header[] = {0x1419, 0, width_, height_, uint16_t(2 * width_), 0};
            std::memcpy(out, reinterpret_cast<const uint8_t*>(header) + offset, n);
            offset += n;
            out += n;
            left -= n;
        }
        while (left)
        {
            unsigned first = begin_, last = end_, decoded = size() - kHeader;
            unsigned skip = offset - kHeader;
            if (width_ > 64)
            {
                const unsigned plane = 2u * width_ * height_;
                const bool alpha = skip >= plane;
                decoded = alpha ? width_ : 2u * width_;
                if (alpha) skip -= plane;
                const unsigned row = (alpha ? height_ : 0u) + skip / decoded;
                skip %= decoded;
                const unsigned base = begin_ + (2 * height_ + 1) * 2;
                uint16_t edges[2];
                if (base >= end_ || !at(file, begin_ + 2 * row, edges, sizeof(edges)) ||
                    edges[0] >= edges[1] || edges[1] > end_ - base ||
                    (row == 0 && edges[0]) || (row + 1 == 2u * height_ && edges[1] != end_ - base))
                    return 0;
                first = base + edges[0];
                last = base + edges[1];
            }
            const unsigned n = left < decoded - skip ? left : decoded - skip;
            if (!decode(file, first, last, decoded, skip, out, n)) return 0;
            offset += n;
            out += n;
            left -= n;
        }
        position_ = offset;
        return count;
    }

  private:
    static constexpr unsigned kHeader = 12;
    unsigned begin_ = 0, end_ = 0, position_ = 0;
    uint16_t width_ = 0, height_ = 0;

    template <class File>
    static bool at(File& file, unsigned offset, void* out, unsigned bytes)
    {
        return file.seek(offset) && file.read(out, bytes) == bytes;
    }

    template <class File>
    static bool decode(File& file, unsigned start, unsigned end, unsigned size,
                       unsigned skip, uint8_t* out, unsigned count)
    {
        if (!file.seek(start)) return false;
        // A caller requesting a clipped rectangle may omit the preceding
        // pixels needed by a match. Only that path borrows a 256-byte ring.
        std::unique_ptr<uint8_t[]> ring;
        if (skip || count != size)
        {
            ring.reset(new (std::nothrow) uint8_t[256]);
            if (!ring) return false;
        }
        uint8_t input[32];
        unsigned next = 0, available = 0;
        const auto take = [&]() -> int
        {
            if (next == available)
            {
                unsigned bytes = end - file.position();
                if (!bytes) return -1;
                if (bytes > sizeof(input)) bytes = sizeof(input);
                if (file.read(input, bytes) != bytes) return -1;
                next = 0;
                available = bytes;
            }
            return input[next++];
        };
        unsigned written = 0;
        while (written < size)
        {
            const int tag = take();
            if (tag < 0) return false;
            unsigned length = unsigned(tag) + 1;
            unsigned distance = 0;
            if (tag >= 128)
            {
                length = unsigned(tag) - 128 + 3;
                distance = unsigned(take() + 1);
                if (!distance || distance > written) return false;
                if (tag == 255)
                {
                    const int extra = take();
                    if (extra < 0) return false;
                    length += unsigned(extra);
                }
            }
            if (length > size - written) return false;
            for (unsigned i = 0; i < length; ++i)
            {
                int value;
                if (distance)
                    value = ring ? ring[(written - distance) & 255] : out[written - distance];
                else
                {
                    value = take();
                    if (value < 0) return false;
                }
                if (ring) ring[written & 255] = uint8_t(value);
                if (written >= skip && written - skip < count) out[written - skip] = uint8_t(value);
                ++written;
            }
        }
        return next == available && file.position() == end;
    }
};
static_assert(sizeof(Image) == 16);
} // namespace ui::skin::packed
