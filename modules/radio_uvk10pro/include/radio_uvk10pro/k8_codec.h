#pragma once

#include "radio_aprs/radio_adapter.h"
#include <array>
#include <cstring>

namespace radio_link::k10
{
inline std::uint16_t read16(const std::uint8_t* p) { return p[0] | (std::uint16_t(p[1]) << 8); }
inline void put16(std::uint8_t* p, std::uint16_t n)
{
    p[0] = n & 255;
    p[1] = n >> 8;
}
inline void put32(std::uint8_t* p, std::uint32_t n)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (n >> (8 * i)) & 255;
}
inline std::uint16_t crc(ByteView bytes)
{
    std::uint16_t value = 0xffff;
    for (std::size_t i = 0; i < bytes.size; ++i)
    {
        value ^= bytes.data[i];
        for (unsigned bit = 0; bit < 8; ++bit) value = (value >> 1) ^ ((value & 1) ? 0x8408 : 0);
    }
    return value ^ 0xffff;
}
inline std::size_t encode(std::uint16_t type, ByteView payload, std::uint8_t* out, std::size_t capacity)
{
    if (!out || (payload.size && !payload.data) || payload.size > 500 || capacity < payload.size + 12) return 0;
    out[0] = 0xab;
    out[1] = 0xcd;
    put16(out + 2, static_cast<std::uint16_t>(payload.size + 4));
    put16(out + 4, type);
    put16(out + 6, static_cast<std::uint16_t>(payload.size));
    if (payload.size) std::memcpy(out + 8, payload.data, payload.size);
    put16(out + 8 + payload.size, crc({out + 4, payload.size + 4}));
    out[payload.size + 10] = 0xdc;
    out[payload.size + 11] = 0xba;
    return payload.size + 12;
}
struct Frame
{
    std::uint16_t type = 0;
    ByteView payload;
};
class Stream
{
    std::array<std::uint8_t, 512> bytes_{};
    std::size_t used_ = 0;
    std::uint32_t generation_ = 0;
    void discard(std::size_t n)
    {
        used_ -= n;
        if (used_) std::memmove(bytes_.data(), bytes_.data() + n, used_);
    }

  public:
    std::uint32_t bad_frames = 0;
    void reset()
    {
        used_ = 0;
        ++generation_;
    }
    template <class Receive>
    void feed(ByteView chunk, Receive receive)
    {
        if (chunk.size && !chunk.data) return;
        for (std::size_t i = 0; i < chunk.size; ++i)
        {
            if (used_ == bytes_.size())
            {
                ++bad_frames;
                discard(1);
            }
            bytes_[used_++] = chunk.data[i];
            while (used_ >= 2)
            {
                if (bytes_[0] != 0xab || bytes_[1] != 0xcd)
                {
                    discard(1);
                    continue;
                }
                if (used_ < 4) break;
                const std::size_t body = read16(bytes_.data() + 2), total = body + 8;
                if (body < 4 || total > bytes_.size())
                {
                    ++bad_frames;
                    discard(1);
                    continue;
                }
                if (used_ < 8) break;
                if (static_cast<std::size_t>(read16(bytes_.data() + 6)) + 4 != body)
                {
                    ++bad_frames;
                    discard(1);
                    continue;
                }
                if (used_ < total) break;
                if (bytes_[total - 2] != 0xdc || bytes_[total - 1] != 0xba || crc({bytes_.data() + 4, body}) != read16(bytes_.data() + total - 4))
                {
                    ++bad_frames;
                    discard(1);
                    continue;
                }
                const auto generation = generation_;
                receive(Frame{read16(bytes_.data() + 4), {bytes_.data() + 8, body - 4}});
                if (generation != generation_) return;
                discard(total);
            }
        }
    }
};
} // namespace radio_link::k10
