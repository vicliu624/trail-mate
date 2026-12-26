#include "weave/protocol.hpp"
#include <cstring>
namespace weave::protocol {
Error parse_tnc2_packet(std::string_view bytes,Tnc2& out){
    if(bytes.size()>510)return Error::Overflow;
    const auto colon=bytes.find(':');if(colon==std::string_view::npos)return Error::Header;
    Tnc2 candidate{};const auto error=parse_tnc2(bytes.substr(0,colon+1),candidate);if(error!=Error::None)return error;
    candidate.information=bytes.substr(colon+1);out=candidate;return Error::None;
}

Error ax25_to_tnc2_staging(std::span<const std::uint8_t> frame,std::span<char> storage,Ax25& packet,Tnc2& out){
    out={};
    if(!frame.empty()&&!storage.empty()){
        const auto input=reinterpret_cast<std::uintptr_t>(frame.data()),output=reinterpret_cast<std::uintptr_t>(storage.data());
        if(input>=output?input-output<storage.size():output-input<frame.size())return Error::Header;
    }
    const auto error=decode_ax25_staging(frame,packet);if(error!=Error::None)return error;
    const auto size=[](const Address& a){return std::size_t(a.length)+(a.ssid?a.ssid>=10?3:2:0);};
    std::size_t needed=size(packet.source)+size(packet.destination)+2+packet.information.size();
    for(unsigned i=0;i<packet.path_size;++i)needed+=1+size(packet.path[i])+(packet.path[i].repeated?1:0);
    if(storage.size()<needed)return Error::Overflow;
    std::size_t offset=0;
    const auto address=[&](const Address& a){const auto start=offset;offset+=format_address(a,storage.subspan(offset));return std::string_view(storage.data()+start,offset-start);};
    out.source=address(packet.source);storage[offset++]='>';out.destination=address(packet.destination);
    if(packet.path_size){storage[offset++]=',';const auto start=offset;
        for(unsigned i=0;i<packet.path_size;++i){if(i)storage[offset++]=',';address(packet.path[i]);if(packet.path[i].repeated)storage[offset++]='*';}
        out.path={storage.data()+start,offset-start};
    }
    storage[offset++]=':';if(!packet.information.empty())std::memcpy(storage.data()+offset,packet.information.data(),packet.information.size());
    out.information={storage.data()+offset,packet.information.size()};return Error::None;
}
Error ax25_to_tnc2(std::span<const std::uint8_t> frame,std::span<char> storage,Tnc2& out){Ax25 packet{};return ax25_to_tnc2_staging(frame,storage,packet,out);}
}
