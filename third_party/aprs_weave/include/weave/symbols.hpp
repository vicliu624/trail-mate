#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace weave::protocol {
enum class SymbolTable { Unknown, Primary, Alternate };
struct AprsSymbol {char table_id{}, code{}, overlay{}; SymbolTable table{SymbolTable::Unknown};};
// Preserve raw bytes even when an unsupported table/code is returned.
bool decode_symbol(char table_id,char code,AprsSymbol& output,bool compressed=false);
std::string_view symbol_name(const AprsSymbol& symbol);
bool symbol_assigned(const AprsSymbol& symbol);
struct SymbolRow {AprsSymbol symbol;std::array<char,48> name{};bool assigned{};};
struct SymbolPage {std::array<SymbolRow,4> rows{};std::uint16_t next{},total{};std::uint8_t count{};bool more{};};
// Read-only metadata in Flash; output belongs to caller PSRAM.
void symbol_page(SymbolTable table,std::uint16_t first,bool assigned_only,SymbolPage& output);
constexpr std::array<std::array<char,2>,4> default_symbol_presets{{{'/','['},{'/','b'},{'/','>'},{'Y','Y'}}};
}
