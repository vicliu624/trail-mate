#pragma once
#include "weave/position.hpp"
namespace weave::protocol {
enum class MicEError { None, Unsupported, Short, Destination, Coordinates };
enum class MicEStatus { Unknown, Emergency, Priority, Special, Committed, Returning, InService, EnRoute, OffDuty, Custom6, Custom5, Custom4, Custom3, Custom2, Custom1, Custom0 };
struct MicEReport {
    PositionReport position;
    std::string_view destination{}, raw_comment{}, type_signature{}, suffix_signature{};
    std::string_view device{"Unknown"};
    MicEStatus status{MicEStatus::Unknown};
    bool custom_status{};
};
// Destination is the six-character AX.25 callsign without SSID. All views borrow
// the input. Target owners and packet storage must reside in PSRAM.
MicEError parse_mice(std::string_view destination,std::string_view information,MicEReport& output);
}
