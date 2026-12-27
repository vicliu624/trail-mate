#pragma once
#include <string>
namespace input
{
class MorseEngine
{
  public:
    inline static int active = 0;
    enum class CalibPhase
    {
        Dot,
        Dash
    };
    struct Config
    {
        int pin_sck, pin_data, input_gain, min_high, min_low, level_gate, dc_shift;
        int touch_suppress_ms, dash_min_mult, dash_max_mult, release_ms, char_gap_mult, word_gap_mult;
        int log_interval_ms;
        bool log_calib_only;
    };
    struct Snapshot
    {
        int level = 0, calib_index = 0, calib_total = 0;
        CalibPhase phase = CalibPhase::Dot;
        std::string symbol, text;
        bool calibrated = false;
    };
    bool start(const Config&)
    {
        ++active;
        return true;
    }
    void stop() { --active; }
    bool getSnapshot(Snapshot&) { return true; }
    bool consumeSend(std::string&) { return false; }
};
} // namespace input
