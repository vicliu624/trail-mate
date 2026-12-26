#pragma once
#include "weave/protocol.hpp"
#include "weave/mice.hpp"
#include "weave/weather.hpp"
namespace weave::protocol {
enum class ReportKind { Unknown, Position, MicE, Weather, Object, Item, Status, Message };
enum class ReportError { None, Unsupported, Malformed, Encapsulation };
struct StatusReport {
    std::string_view raw{},text{};
    PositionTimestamp timestamp;
    ValueState timestamp_state{ValueState::Missing};
    bool text_valid{};
};
struct AprsReport {
    Tnc2 outer{},packet{};
    ReportKind kind{ReportKind::Unknown};
    ReportError error{ReportError::Unsupported};
    std::uint8_t third_party_depth{};
    PositionReport position;
    MicEReport mice;
    WeatherReport weather;
    StatusReport status;
    Message message;
};
// Caller owns the output in PSRAM. Views borrow the complete input packet.
// Unknown/malformed reports retain headers and raw information for inspection.
ReportError parse_report(const Tnc2& packet,AprsReport& output);
}
