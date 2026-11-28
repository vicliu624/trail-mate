#include "boards/tdeck/gps_auto_baud.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

static uint32_t clock_ms = 0;
uint32_t millis() { return clock_ms; }
void delay(uint32_t ms) { clock_ms += ms; }
constexpr int SERIAL_8N1 = 0, GPS_RX = 44, GPS_TX = 43, GPIO_PULLUP_ONLY = 1, ESP_OK = 0;
using gpio_num_t = int;
using esp_err_t = int;
int gpio_set_pull_mode(int, int) { return ESP_OK; }
struct FakeSerial
{
    std::map<uint32_t, std::string> input;
    std::vector<uint32_t> opened;
    uint32_t baud = 0, started = 0, available_after = 0;
    size_t cursor = 0;
    void end() {}
    void begin(uint32_t value, int, int, int)
    {
        baud = value;
        started = clock_ms;
        cursor = 0;
        opened.push_back(value);
    }
    int available() { return uint32_t(clock_ms - started) >= available_after && cursor < input[baud].size(); }
    int read() { return available() ? static_cast<uint8_t>(input[baud][cursor++]) : -1; }
} Serial1;
struct Log
{
    template <typename... Args>
    void printf(const char*, Args...) {}
} Serial;
namespace gps
{
enum class GpsReceiverProtocol
{
    Unknown,
    Nmea,
    Ubx
};
const char* gpsReceiverProtocolName(GpsReceiverProtocol) { return "fixture"; }
} // namespace gps
constexpr uint32_t kGpsDefaultBaud = 9600;
constexpr uint8_t kGpsProfileAuto = 0, kGpsProfileNmeaPassive = 1, kGpsProfileUbxLegacy = 2, kGpsProfileUbxModern = 3;
bool is_supported_gps_baud(uint32_t value)
{
    return value == 9600 || value == 38400 || value == 115200;
}
struct TDeckBoard
{
    struct
    {
        uint32_t baud = 0;
        uint8_t profile = 0;
    } gps_init_config_;
    bool gps_receiver_init_configured_ = true, online = false;
    gps::GpsReceiverProtocol gps_receiver_protocol_ = gps::GpsReceiverProtocol::Unknown;
    struct
    {
        void attach(FakeSerial*) {}
    } gps_;
    void setGPSOnline(bool value) { online = value; }
    bool initGPS();
};
// Complete production function, copied unchanged by CMake at configure time.
#include "tdeck_init_actual.inc"

static std::string nmea()
{
    const std::string body = "GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,";
    uint8_t sum = 0;
    for (uint8_t byte : body) sum ^= byte;
    char suffix[8];
    std::snprintf(suffix, sizeof(suffix), "*%02X\r\n", sum);
    return "$" + body + suffix;
}
static std::string ubx()
{
    std::string bytes("\xb5\x62\x05\x01\x02\x00\x06\x08", 8);
    uint8_t a = 0, b = 0;
    for (size_t index = 2; index < bytes.size(); ++index)
    {
        a += uint8_t(bytes[index]);
        b += a;
    }
    bytes += char(a);
    bytes += char(b);
    return bytes;
}
static void reset(uint32_t now = 0)
{
    Serial1 = {};
    clock_ms = now;
}
int main()
{
    reset();
    Serial1.input[9600] = nmea();
    TDeckBoard board;
    assert(board.initGPS() && board.online);
    assert((Serial1.opened == std::vector<uint32_t>{9600, 9600}));
    assert(clock_ms < 1500);

    reset();
    Serial1.input[38400] = nmea();
    board.gps_receiver_init_configured_ = false;
    assert(board.initGPS() && Serial1.baud == 38400);
    assert((Serial1.opened == std::vector<uint32_t>{9600, 38400, 38400}));
    board.gps_receiver_init_configured_ = true;

    reset();
    Serial1.input[38400] = ubx();
    assert(board.initGPS());
    assert((Serial1.opened == std::vector<uint32_t>{9600, 38400, 38400}));
    assert(clock_ms >= 1500 && clock_ms < 3100);

    reset();
    auto bad_nmea = nmea();
    bad_nmea[bad_nmea.size() - 3] ^= 1;
    auto bad_ubx = ubx();
    bad_ubx.back() ^= 1;
    Serial1.input[9600] = "noise\xff\x00" + bad_nmea + bad_ubx;
    Serial1.input[38400] = "not a frame" + bad_nmea + bad_ubx;
    assert(board.initGPS());
    assert((Serial1.opened == std::vector<uint32_t>{9600, 38400, 9600}));
    assert(clock_ms >= 3000 && clock_ms < 3200);

    // Feed every possible split without retaining any frame payload.
    for (const auto& frame : {nmea(), ubx()})
        for (size_t split = 0; split < frame.size(); ++split)
        {
            boards::tdeck::gps_auto_baud::FrameDetector detector;
            for (size_t index = 0; index < split; ++index) assert(!detector.feed(uint8_t(frame[index])));
            for (size_t index = split; index < frame.size(); ++index)
                assert(detector.feed(uint8_t(frame[index])) == (index + 1 == frame.size()));
        }

    reset(UINT32_MAX - 200);
    Serial1.available_after = 1200;
    Serial1.input[38400] = nmea();
    const auto started = clock_ms;
    assert(board.initGPS() && Serial1.baud == 38400);
    assert(uint32_t(clock_ms - started) < 3200);

    for (uint8_t profile : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{3}})
    {
        reset();
        board.gps_init_config_ = {38400, profile};
        assert(board.initGPS());
        assert((Serial1.opened == std::vector<uint32_t>{38400}));
        assert(clock_ms == 110);
        if (profile)
        {
            reset();
            board.gps_init_config_ = {0, profile};
            assert(board.initGPS());
            assert((Serial1.opened == std::vector<uint32_t>{9600}));
        }
    }
    reset();
    board.gps_init_config_ = {};
    assert(board.initGPS() && Serial1.baud == 9600);
    assert(clock_ms >= 3000 && clock_ms < 3200);
    std::puts("T-Deck actual init: 9600 lock, 38400 fallback, invalid frames, fragmented input, clock wrap, manual/profile and silence passed");
}
