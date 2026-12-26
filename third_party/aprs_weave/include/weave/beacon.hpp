#pragma once
#include "weave/own_position.hpp"
#include <span>
namespace weave::protocol {
struct BeaconOptions {char table{'/'},symbol{'['};std::uint8_t ambiguity{};bool messaging{true},motion{true},altitude{true};std::string_view comment{};};
enum class BeaconError { None, Position, Symbol, Ambiguity, Motion, Altitude, Comment, Overflow };
// Encodes only information, no transport/PTT. Caller PSRAM output, no allocation.
BeaconError encode_beacon(const services::OwnPositionSnapshot& own,const BeaconOptions& options,std::span<char> output,std::size_t& size);
}
