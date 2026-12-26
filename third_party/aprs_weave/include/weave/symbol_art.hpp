#pragma once
#include "weave/symbols.hpp"
#include <span>
namespace weave::protocol {
struct SymbolArt {char table{},code{};const std::uint8_t* alpha{};};
// Immutable 24x24 A8 pixels reside in Flash. Null means no dedicated artwork.
const SymbolArt* symbol_art(const AprsSymbol& symbol);
std::span<const SymbolArt> symbol_art_entries();
}
