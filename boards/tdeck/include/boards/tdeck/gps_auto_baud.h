#pragma once

#include <cstddef>
#include <cstdint>

namespace boards::tdeck::gps_auto_baud
{
// Passive framing only: no receiver configuration or retained payload buffer.
class FrameDetector
{
  public:
    bool feed(uint8_t byte)
    {
        bool valid = false;
        if (byte == '$')
        {
            nmea_state_ = 1;
            nmea_count_ = nmea_checksum_ = 0;
            nmea_header_ = true;
        }
        else if (nmea_state_ == 1)
        {
            if (byte == '*') nmea_state_ = nmea_count_ >= 6 && nmea_header_ ? 2 : 0;
            else if (byte < 32 || byte > 126 || nmea_count_ >= 128) nmea_state_ = 0;
            else
            {
                if (nmea_count_ < 5 && (byte < 'A' || byte > 'Z')) nmea_header_ = false;
                if (nmea_count_ == 5 && byte != ',') nmea_header_ = false;
                ++nmea_count_;
                nmea_checksum_ ^= byte;
            }
        }
        else if (nmea_state_ == 2 || nmea_state_ == 3)
        {
            const int digit = hex(byte);
            if (digit < 0) nmea_state_ = 0;
            else if (nmea_state_++ == 2) nmea_expected_ = static_cast<uint8_t>(digit << 4);
            else nmea_expected_ |= static_cast<uint8_t>(digit);
        }
        else if (nmea_state_ == 4)
        {
            if (byte == '\n')
            {
                valid = nmea_expected_ == nmea_checksum_;
                nmea_state_ = 0;
            }
            else if (byte != '\r') nmea_state_ = 0;
        }

        switch (ubx_state_)
        {
        case 0:
            if (byte == 0xb5) ubx_state_ = 1;
            break;
        case 1:
            ubx_state_ = byte == 0x62 ? 2 : byte == 0xb5 ? 1
                                                         : 0;
            ubx_a_ = ubx_b_ = 0;
            break;
        case 2:
            sum(byte);
            ubx_state_ = 3;
            break; // class
        case 3:
            sum(byte);
            ubx_state_ = 4;
            break; // id
        case 4:
            sum(byte);
            ubx_length_ = byte;
            ubx_state_ = 5;
            break;
        case 5:
            sum(byte);
            ubx_length_ |= static_cast<uint16_t>(byte) << 8;
            ubx_state_ = ubx_length_ > 1024 ? 0 : ubx_length_ ? 6
                                                              : 7;
            break;
        case 6:
            sum(byte);
            if (--ubx_length_ == 0) ubx_state_ = 7;
            break;
        case 7:
            ubx_state_ = byte == ubx_a_ ? 8 : 0;
            break;
        case 8:
            valid |= byte == ubx_b_;
            ubx_state_ = 0;
            break;
        }
        return valid;
    }

  private:
    static int hex(uint8_t byte)
    {
        if (byte >= '0' && byte <= '9') return byte - '0';
        if (byte >= 'A' && byte <= 'F') return byte - 'A' + 10;
        if (byte >= 'a' && byte <= 'f') return byte - 'a' + 10;
        return -1;
    }
    void sum(uint8_t byte)
    {
        ubx_a_ += byte;
        ubx_b_ += ubx_a_;
    }
    uint16_t ubx_length_ = 0;
    uint8_t nmea_state_ = 0, nmea_count_ = 0, nmea_checksum_ = 0, nmea_expected_ = 0;
    uint8_t ubx_state_ = 0, ubx_a_ = 0, ubx_b_ = 0;
    bool nmea_header_ = false;
};

struct Port
{
    void* context;
    void (*set_baud)(void*, uint32_t);
    int (*read_byte)(void*);
    uint32_t (*now_ms)(void*);
    void (*pause_ms)(void*, uint32_t);
};
struct Result
{
    uint32_t baud = 9600;
    bool detected = false;
};
inline Result probe(const Port& port)
{
    constexpr uint32_t bauds[] = {9600, 38400};
    for (uint32_t baud : bauds)
    {
        port.set_baud(port.context, baud);
        FrameDetector detector;
        const uint32_t started = port.now_ms(port.context);
        while (static_cast<uint32_t>(port.now_ms(port.context) - started) < 1500)
        {
            for (size_t count = 0; count < 64; ++count)
            {
                const int byte = port.read_byte(port.context);
                if (byte < 0) break;
                if (detector.feed(static_cast<uint8_t>(byte))) return {baud, true};
            }
            port.pause_ms(port.context, 1);
        }
    }
    return {};
}
} // namespace boards::tdeck::gps_auto_baud
