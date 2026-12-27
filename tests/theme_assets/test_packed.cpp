#include "ui/theme/packed_assets.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
using ui::skin::packed::Image;

std::vector<uint8_t> read_file(const std::string& path)
{
    std::ifstream stream(path, std::ios::binary);
    assert(stream);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(stream), {});
}

struct MemoryFile
{
    std::vector<uint8_t> data;
    unsigned offset = 0;
    unsigned stop = 0xffffffffu;

    unsigned size() const { return unsigned(data.size()); }
    unsigned position() const { return offset; }
    bool seek(unsigned n)
    {
        assert(n <= size());
        offset = n;
        return true;
    }

    unsigned read(void* dest, unsigned bytes)
    {
        assert(bytes <= 32 && bytes <= size() - offset);
        if (offset >= stop) return 0;
        bytes = std::min(bytes, stop - offset);
        std::memcpy(dest, data.data() + offset, bytes);
        offset += bytes;
        return bytes;
    }

    unsigned start(unsigned key) const
    {
        uint32_t begin;
        std::memcpy(&begin, &data[8 + 4 * (key - 1)], sizeof(begin));
        return begin;
    }
};

void check_image(MemoryFile& file, unsigned key)
{
    const auto reference = read_file("raw/" + std::to_string(key) + ".bin");
    const unsigned w = reference[4], h = reference[6];
    Image image;
    assert(!image.open(file, key, w + 1, h) && !image.active());
    assert(image.open(file, key, w, h));
    assert(image.position() == 0 && image.size() == reference.size());
    std::vector<uint8_t> decoded(reference.size());
    assert(image.read(file, decoded.data(), 12) == 12);
    assert(image.read(file, decoded.data() + 12, image.size() - 12) == image.size() - 12);
    assert(decoded == reference);
    assert(!image.seek(image.size() + 1) && image.position() == image.size());
    assert(!image.read(file, decoded.data(), 1));
    if (key == 18)
    {
        // LVGL alternates between the two planes as each row is drawn.
        for (unsigned y = 0; y < h; ++y)
        {
            for (unsigned stride : {2 * w, w})
            {
                const unsigned offset = 12 + (stride == w ? 2 * w * h : 0) + y * stride;
                assert(image.seek(offset));
                assert(image.read(file, decoded.data(), stride) == stride);
                assert(std::memcmp(decoded.data(), reference.data() + offset, stride) == 0);
            }
        }
    }
    for (unsigned pos : {0u, 8u, 13u, image.size() / 2, 10 + 2 * w * h, image.size() - 1})
    {
        assert(image.seek(pos));
        const unsigned n = std::min(257u, image.size() - pos);
        assert(image.read(file, decoded.data(), 257) == n);
        assert(std::memcmp(decoded.data(), reference.data() + pos, n) == 0);
        assert(image.position() == pos + n);
    }

    // Refuse a short final read, including an exact-view read after failure.
    file.stop = file.start(key + 1) - 1;
    assert(image.seek(0));
    assert(!image.read(file, decoded.data(), image.size()) && !image.position());
    file.stop = 0xffffffffu;
    assert(image.read(file, decoded.data(), image.size()) == image.size());
    assert(decoded == reference);

    const unsigned pos = file.start(key) + 12;
    const auto original = file.data[pos];
    file.data[pos] = 0xff; // a match before any pixels or a nonzero first logo row
    assert(image.seek(0));
    assert(!image.read(file, decoded.data(), image.size()) && !image.position());
    file.data[pos] = original;
}
} // namespace

int main()
{
    MemoryFile file{read_file("assets.bin")};
    Image image;
    assert(!image.open(file, 0, 64, 64));
    assert(!image.open(file, 41, 64, 64));
    for (unsigned key = 1; key <= 40; ++key)
        check_image(file, key);
    file.data[8] ^= 1;
    assert(!image.open(file, 1, 64, 64));
    file.data[8] ^= 1;
    file.data.pop_back();
    assert(!image.open(file, 40, 24, 24));
    std::puts("40 factory images matched, including partial reads, row seeks and corruption checks");
}
