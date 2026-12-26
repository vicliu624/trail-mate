#pragma once
#include "weave/symbols.hpp"
#include <cstdint>
namespace weave::protocol {
enum class ValueState : std::uint8_t { Missing, Valid, Invalid };
template<class T> struct ReportValue {
    T value{};
    ValueState state{ValueState::Missing};
    bool valid() const {return state==ValueState::Valid;}
};
enum class PositionEncoding { Unknown, Uncompressed, Compressed, MicE };
enum class PositionError { None, Unsupported, Short, Coordinates, Timestamp, Entity };
enum class EntityKind { Station, Object, Item };
enum class TimestampKind { None, DayUtc, DayLocal, HmsUtc };
struct PositionTimestamp {TimestampKind kind{TimestampKind::None}; std::uint8_t day{},hour{},minute{},second{}; std::string_view raw{};};
struct PhgReport {
    ReportValue<double> power_watts, height_haat_meters, gain_db, directivity_degrees;
    bool omnidirectional{};
};
struct PositionReport {
    std::string_view raw{}, comment{}, extension{}, entity_name{};
    EntityKind entity{EntityKind::Station};
    PositionEncoding encoding{PositionEncoding::Unknown};
    ReportValue<double> latitude,longitude,course_degrees,speed_knots,altitude_meters,range_km;
    ReportValue<bool> reported_current_fix;
    PhgReport phg;
    PositionTimestamp timestamp;
    AprsSymbol symbol;
    std::uint8_t ambiguity{};
    bool messaging{}, symbol_supported{}, weather{}, position_valid{}, alive{true};
};
// No allocation. Output and owning input buffer reside in PSRAM on target.
// Views must not outlive the input. Missing/invalid values are never displayable 0s.
PositionError parse_position(std::string_view information,PositionReport& output);
struct RelativePosition {ReportValue<double> distance_km,bearing_degrees;};
RelativePosition relative_position(double own_lat,double own_lon,double peer_lat,double peer_lon);
RelativePosition relative_position(const PositionReport& own,const PositionReport& peer);
}
