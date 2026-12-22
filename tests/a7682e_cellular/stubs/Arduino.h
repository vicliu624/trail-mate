#pragma once

#include "boards/tdeck_pro/board_profile.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace modem
{
inline uint32_t now = 1000;
inline std::string rx, tx;
inline bool open = false;
inline unsigned uart_starts = 0;
inline unsigned power_requests = 0;
} // namespace modem

constexpr int OUTPUT = 1, HIGH = 1, LOW = 0, SERIAL_8N1 = 0;
inline uint32_t millis() { return modem::now; }
inline void pinMode(int, int) {}
inline void digitalWrite(int pin, int level)
{
    const auto& pins = boards::tdeck_pro::kBoardProfile.optional;
    if (level == HIGH && (pin == pins.a7682e_enable || pin == pins.a7682e_pwrkey))
        ++modem::power_requests;
}

class HardwareSerial
{
  public:
    explicit HardwareSerial(int) {}
    void begin(uint32_t, int, int, int)
    {
        ++modem::uart_starts;
        modem::open = true;
    }
    size_t setRxBufferSize(size_t bytes) { return bytes; }
    void setTimeout(uint32_t) {}
    void end() { modem::open = false; }
    void flush() {}
    int available() const { return modem::open ? static_cast<int>(modem::rx.size()) : 0; }
    int read()
    {
        if (!available()) return -1;
        const auto value = static_cast<unsigned char>(modem::rx.front());
        modem::rx.erase(0, 1);
        return value;
    }
    void print(const char* value) { modem::tx += value; }
    void print(char value) { modem::tx += value; }
    size_t write(uint8_t value)
    {
        modem::tx += static_cast<char>(value);
        return 1;
    }
    size_t write(const uint8_t* data, size_t size)
    {
        modem::tx.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
};
