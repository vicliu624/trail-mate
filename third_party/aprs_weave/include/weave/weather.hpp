#pragma once
#include "weave/position.hpp"
namespace weave::protocol {
struct WeatherValue : ReportValue<double> {bool present{}; std::string_view raw{};};
enum class WeatherError { None, Unsupported, Short, Timestamp, Position };
struct WeatherTimestamp {ValueState state{ValueState::Missing}; std::uint8_t month{},day{},hour{},minute{}; std::string_view raw{};};
struct WeatherReport {
    std::string_view raw{}, suffix{};
    PositionReport position;
    WeatherTimestamp timestamp;
    WeatherValue wind_degrees, wind_mps, gust_mps, temperature_c, rain_hour_mm, rain_24h_mm,
        rain_midnight_mm, humidity_percent, pressure_hpa, luminosity_w_m2;
    bool positionless{}, duplicate_fields{};
};
// Caller owns PSRAM output and input. Raw/suffix/token views share input lifetime.
WeatherError parse_weather(std::string_view information,WeatherReport& output);
}
