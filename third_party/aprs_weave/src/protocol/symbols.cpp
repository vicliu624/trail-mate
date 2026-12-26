#include "weave/symbols.hpp"
#include "symbol_names.hpp"
#include <algorithm>
namespace weave::protocol {
bool decode_symbol(char table_id,char code,AprsSymbol& output,bool compressed) {
    output={table_id,code,0,SymbolTable::Unknown};
    if(code<'!'||code>'~') return false;
    if(table_id=='/') output.table=SymbolTable::Primary;
    else if(table_id=='\\') output.table=SymbolTable::Alternate;
    else if((table_id>='0'&&table_id<='9')||(table_id>='A'&&table_id<='Z')) {output.table=SymbolTable::Alternate; output.overlay=table_id;}
    else if(compressed&&table_id>='a'&&table_id<='j') {output.table=SymbolTable::Alternate; output.overlay=static_cast<char>('0'+table_id-'a');}
    return output.table!=SymbolTable::Unknown;
}
std::string_view symbol_name(const AprsSymbol& symbol) {
    if(symbol.table==SymbolTable::Unknown||symbol.code<'!'||symbol.code>'~') return "Unknown symbol";
    if(symbol.table==SymbolTable::Alternate) {
        if(symbol.code=='Y'&&symbol.overlay=='Y') return "Yaesu radio";
        if(symbol.code=='&') {
            if(symbol.overlay=='I') return "Bidirectional iGate";
            if(symbol.overlay=='R') return "Receive-only iGate";
            if(symbol.overlay=='T') return "One-hop TX iGate";
            if(symbol.overlay=='2') return "Two-hop TX iGate";
        }
    }
    const auto index=static_cast<unsigned>(symbol.code-'!');
    return symbol.table==SymbolTable::Primary ? primary_symbol_names[index] : alternate_symbol_names[index];
}
bool symbol_assigned(const AprsSymbol& symbol) {
    const auto name=symbol_name(symbol); return name!="Unknown symbol"&&name!="Unassigned symbol";
}
void symbol_page(SymbolTable table,std::uint16_t first,bool assigned_only,SymbolPage& out) {
    out={};if(table!=SymbolTable::Primary&&table!=SymbolTable::Alternate)return;
    const char id=table==SymbolTable::Primary?'/':'\\';
    for(unsigned i=0;i<94;++i) {
        AprsSymbol symbol;decode_symbol(id,static_cast<char>('!'+i),symbol);
        const bool assigned=symbol_assigned(symbol);if(assigned_only&&!assigned)continue;
        ++out.total;if(i<first)continue;
        if(out.count==out.rows.size()) {out.more=true;continue;}
        auto& row=out.rows[out.count++];row.symbol=symbol;row.assigned=assigned;
        const auto name=symbol_name(symbol);std::copy_n(name.begin(),std::min(name.size(),row.name.size()-1),row.name.begin());out.next=static_cast<std::uint16_t>(i+1);
    }
}
}
