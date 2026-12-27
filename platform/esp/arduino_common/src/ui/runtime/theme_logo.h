#pragma once

// Eight 243x20 RGB565A8 files present one 243x160 LVGL image. Reads can jump
// between RGB and alpha rows of the same tile without opening another file.
// Only a visible, full-size SD logo retains a cursor.
namespace ui::skin::logo
{
constexpr unsigned width = 243, height = 160, rows = 20, tiles = height / rows;
constexpr unsigned pixels = width * rows, bytes = 12 + 3 * pixels;
constexpr unsigned size = 12 + 3 * width * height;
constexpr uint16_t header[] = {0x1419, 0, width, height, 2 * width, 0};
constexpr uint16_t strip[] = {0x1419, 0, width, rows, 2 * width, 0};

inline bool path(char* out, unsigned capacity, const char* prefix, unsigned tile)
{
    if (!prefix || tile >= tiles) return false;
    int n = tile == 0 ? std::snprintf(out, capacity, "%s/assets/18.bin", prefix)
                      : std::snprintf(out, capacity, "%s/assets/18-%u.bin", prefix, tile);
    return n > 0 && unsigned(n) < capacity;
}

struct Cursor
{
    char filename[160];
    const char* prefix;
    uint32_t session;
    unsigned current = tiles, position = 0;

    bool select(media::File& file, unsigned tile)
    {
        if (tile == current) return true;
        current = tiles;
        uint16_t actual[6];
        if (!path(filename, sizeof(filename), prefix, tile) ||
            !file.openExact(Root::SD, filename, session, bytes) ||
            file.read(actual, sizeof(actual)) != sizeof(actual) ||
            std::memcmp(strip, actual, sizeof(strip))) return false;
        current = tile;
        return true;
    }

    unsigned read(media::File& file, void* dest, unsigned count)
    {
        if (!dest || position >= size || !media::current(session)) return 0;
        if (count > size - position) count = size - position;
        auto* out = static_cast<uint8_t*>(dest);
        unsigned left = count;
        while (left)
        {
            if (position < sizeof(header))
            {
                const unsigned limit = sizeof(header) - position;
                const unsigned n = left < limit ? left : limit;
                std::memcpy(out, reinterpret_cast<const uint8_t*>(header) + position, n);
                out += n;
                position += n;
                left -= n;
                continue;
            }
            const unsigned offset = position - sizeof(header);
            const bool alpha = offset >= 2 * width * height;
            const unsigned plane = alpha ? offset - 2 * width * height : offset;
            const unsigned span = alpha ? pixels : 2 * pixels;
            const unsigned local = plane % span;
            const unsigned n = left < span - local ? left : span - local;
            if (!select(file, plane / span) || !file.seek(sizeof(strip) + (alpha ? 2 * pixels : 0) + local) ||
                file.read(out, n) != n) return 0;
            out += n;
            position += n;
            left -= n;
        }
        return count;
    }
};
} // namespace ui::skin::logo
