#include "weave/protocol.hpp"
namespace weave::protocol {
Error encode_rf_frame(const Tnc2& p,std::span<std::uint8_t> out,std::size_t& size){
 size=0;if(p.source.size()>9||p.destination.size()>9||p.path.size()>79||p.information.size()>256)return Error::Overflow;
 Ax25 packet;if(!parse_address(p.source,packet.source)||!parse_address(p.destination,packet.destination))return Error::Address;
 auto path=p.path;
 while(!path.empty()){
  if(packet.path_size==packet.path.size())return Error::Overflow;
  const auto comma=path.find(',');const auto token=path.substr(0,comma);
  if(token.empty()||token.find('*')!=std::string_view::npos)return Error::Header;
  if(token.size()==3&&(token[0]=='q'||token[0]=='Q')&&(token[1]=='A'||token[1]=='a'))return Error::Header;
  auto& address=packet.path[packet.path_size];if(!parse_address(token,address))return Error::Address;
  const auto call=std::string_view(address.call.data(),address.length);if(call=="TCPIP"||call=="TCPXX"||call=="I")return Error::Header;
  ++packet.path_size;if(comma==std::string_view::npos)break;path.remove_prefix(comma+1);if(path.empty())return Error::Header;
 }
 if(!p.information.empty()&&!out.empty()){
  const auto input=reinterpret_cast<std::uintptr_t>(p.information.data()),output=reinterpret_cast<std::uintptr_t>(out.data());
  if(input>=output?input-output<out.size():output-input<p.information.size())return Error::Header;
 }
 packet.information={reinterpret_cast<const std::uint8_t*>(p.information.data()),p.information.size()};return encode_ax25(packet,out,size);
}
}
