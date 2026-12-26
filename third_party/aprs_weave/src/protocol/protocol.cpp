#include "weave/protocol.hpp"
#include "weave/core.hpp"
#include <algorithm>

namespace weave::protocol {
namespace {
constexpr bool alnum(char c) { return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9'); }
constexpr char upper(char c) { return c>='a'&&c<='z' ? static_cast<char>(c-'a'+'A') : c; }
bool id_valid(std::string_view id) {
    return !id.empty()&&id.size()<=5&&std::all_of(id.begin(),id.end(),alnum);
}
bool token_valid(std::string_view token) {
    if(token.empty()) return false;
    for(unsigned char c:token) if(c<=32||c>=127||c==','||c==':'||c=='>') return false;
    return true;
}
Error decode_address(std::span<const std::uint8_t> data, Address& address) {
    address={}; bool padded=false;
    for(unsigned i=0;i<6;++i) {
        if(data[i]&1) return Error::Address;
        const auto c=static_cast<char>(data[i]>>1);
        if(c==' ') padded=true;
        else {
            if(padded||!alnum(c)||upper(c)!=c) return Error::Address;
            address.call[address.length++]=c;
        }
    }
    if(!address.length||(data[6]&0x60)!=0x60) return Error::Address;
    address.ssid=(data[6]>>1)&15; address.repeated=(data[6]&0x80)!=0;
    return Error::None;
}
}
bool parse_address(std::string_view text, Address& out) {
    Address candidate{}; const auto dash=text.find('-');
    const auto call=text.substr(0,dash);
    if(call.empty()||call.size()>6) return false;
    for(char c:call) { if(!alnum(c)) return false; candidate.call[candidate.length++]=upper(c); }
    if(dash!=std::string_view::npos) {
        auto suffix=text.substr(dash+1);
        if(suffix.empty()||suffix.size()>2) return false;
        unsigned ssid=0;
        for(char c:suffix) { if(c<'0'||c>'9') return false; ssid=ssid*10+(c-'0'); }
        if(ssid>15) return false; candidate.ssid=static_cast<std::uint8_t>(ssid);
    }
    out=candidate; return true;
}
std::size_t format_address(const Address& address,std::span<char> out) {
    const std::size_t count=address.length+(address.ssid ? address.ssid>=10 ? 3 : 2 : 0);
    if(address.length==0||address.length>6||address.ssid>15||out.size()<count) return 0;
    std::copy_n(address.call.begin(),address.length,out.begin());
    std::size_t i=address.length;
    if(address.ssid) { out[i++]='-'; if(address.ssid>=10) out[i++]='1'; out[i++]=static_cast<char>('0'+address.ssid%10); }
    return i;
}
std::uint16_t fcs(std::span<const std::uint8_t> bytes) {
    std::uint16_t crc=0xffff;
    for(auto byte:bytes) { crc^=byte; for(unsigned bit=0;bit<8;++bit) crc=(crc&1) ? (crc>>1)^0x8408 : crc>>1; }
    return static_cast<std::uint16_t>(~crc);
}
Error decode_ax25_staging(std::span<const std::uint8_t> frame,Ax25& out) {
    if(frame.size()<18) return Error::Short;
    if(frame.size()>330) return Error::Overflow;
    const auto expected=fcs(frame.first(frame.size()-2));
    if(frame[frame.size()-2]!=(expected&255)||frame.back()!=(expected>>8)) return Error::Checksum;
    out.destination={};out.source={};out.path_size=0;out.information={};std::size_t offset=0; unsigned addresses=0;
    while(true) {
        if(offset+7>frame.size()-4) return Error::Short;
        if(addresses>=10) return Error::Address;
        Address address{}; auto result=decode_address(frame.subspan(offset,7),address);
        if(result!=Error::None) return result;
        if(addresses==0) out.destination=address;
        else if(addresses==1) out.source=address;
        else out.path[out.path_size++]=address;
        ++addresses; const bool last=frame[offset+6]&1; offset+=7;
        if(last) break;
    }
    if(addresses<2) return Error::Address;
    if(frame[offset]!=3||frame[offset+1]!=0xf0) return Error::Control;
    offset+=2;
    out.information=frame.subspan(offset,frame.size()-offset-2);
    if(out.information.size()>256) return Error::Overflow;
    return Error::None;
}
Error decode_ax25(std::span<const std::uint8_t> frame,Ax25& out){
    Ax25 candidate{};const auto error=decode_ax25_staging(frame,candidate);if(error==Error::None)out=candidate;return error;
}
Error encode_ax25(const Ax25& packet,std::span<std::uint8_t> out,std::size_t& size) {
    size=0; if(packet.path_size>8||packet.information.size()>256) return Error::Overflow;
    const std::size_t count=2+packet.path_size;
    const std::size_t needed=count*7+4+packet.information.size();
    if(out.size()<needed) return Error::Overflow;
    for(std::size_t i=0;i<count;++i) {
        const auto& a=i==0 ? packet.destination : i==1 ? packet.source : packet.path[i-2];
        if(!a.length||a.length>6||a.ssid>15) return Error::Address;
        for(unsigned j=0;j<a.length;++j) if(!alnum(a.call[j])||upper(a.call[j])!=a.call[j]) return Error::Address;
    }
    for(std::size_t i=0;i<count;++i) {
        const auto& a=i==0 ? packet.destination : i==1 ? packet.source : packet.path[i-2];
        for(unsigned j=0;j<6;++j) out[size++]=static_cast<std::uint8_t>((j<a.length ? a.call[j] : ' ')<<1);
        // C bits for UI command: destination=1, source=0. Digi H bits retain evidence.
        out[size++]=0x60|(a.ssid<<1)|(i+1==count ? 1 : 0)|
            (i==0||(i>=2&&a.repeated) ? 0x80 : 0);
    }
    out[size++]=3; out[size++]=0xf0;
    std::copy(packet.information.begin(),packet.information.end(),out.begin()+size); size+=packet.information.size();
    const auto crc=fcs(out.first(size)); out[size++]=crc&255; out[size++]=crc>>8;
    return Error::None;
}
Error parse_tnc2(std::string_view line,Tnc2& out) {
    if(line.size()>510) return Error::Overflow;
    if(line.find_first_of("\r\n\0",0,3)!=std::string_view::npos) return Error::Header;
    const auto arrow=line.find('>'), colon=line.find(':');
    if(arrow==std::string_view::npos||colon==std::string_view::npos||arrow>=colon) return Error::Header;
    const auto comma=line.find(',',arrow+1);
    const auto end=comma<colon ? comma : colon;
    Tnc2 candidate{line.substr(0,arrow),line.substr(arrow+1,end-arrow-1),{},line.substr(colon+1)};
    Address checked;
    if(!parse_address(candidate.source,checked)||!token_valid(candidate.destination)) return Error::Address;
    if(end!=colon) {
        candidate.path=line.substr(end+1,colon-end-1);
        auto path=candidate.path;
        while(!path.empty()) {
            const auto next=path.find(','); if(!token_valid(path.substr(0,next))) return Error::Header;
            if(next==std::string_view::npos) break;
            path.remove_prefix(next+1); if(path.empty()) return Error::Header;
        }
        if(candidate.path.empty()) return Error::Header;
    }
    out=candidate; return Error::None;
}
Error parse_message(std::string_view information,Message& out,bool group_context) {
    if(information.size()<11||information[0]!=':'||information[10]!=':') return Error::Message;
    Message candidate{}; candidate.addressee=information.substr(1,9);
    while(!candidate.addressee.empty()&&candidate.addressee.back()==' ') candidate.addressee.remove_suffix(1);
    auto body=information.substr(11);
    const auto address=candidate.addressee;
    if(address.size()>=3&&upper(address[0])=='B'&&upper(address[1])=='L'&&upper(address[2])=='N') {
        if(address.size()<4)return Error::Message;
        for(const unsigned char c:address)if(c<32||c>126)return Error::Message;
        const auto identifier=address[3];candidate.bulletin_id=identifier;
        candidate.group=address.substr(4);
        if(identifier>='0'&&identifier<='9')candidate.audience=candidate.group.empty()?MessageAudience::Bulletin:MessageAudience::GroupBulletin;
        else if(identifier>='A'&&identifier<='Z'&&candidate.group.empty())candidate.audience=MessageAudience::Announcement;
        else return Error::Message;
        if(body.size()>67)return Error::Message;
        for(const unsigned char c:body)if(c<32||c>126||c=='|'||c=='~')return Error::Message;
        candidate.text=body;out=candidate;return Error::None;
    }
    if(!token_valid(address))return Error::Message;
    const auto matches=[](std::string_view a,std::string_view b){if(a.size()!=b.size())return false;for(unsigned i=0;i<a.size();++i)if(upper(a[i])!=b[i])return false;return true;};
    if(group_context)candidate.audience=MessageAudience::General;
    if(matches(address,"ALL")||matches(address,"QST")||matches(address,"CQ"))candidate.audience=MessageAudience::General;
    if(candidate.audience==MessageAudience::Direct&&(body.starts_with("ack")||body.starts_with("rej"))) {
        candidate.kind=body.starts_with("ack") ? MessageKind::Ack : MessageKind::Reject;
        candidate.id=body.substr(3);
        const auto extension=candidate.id.find('}');
        if(extension!=std::string_view::npos) {
            candidate.reply_id=candidate.id.substr(extension+1); candidate.id=candidate.id.substr(0,extension);
            candidate.kind=MessageKind::UnsupportedReplyAck;
        }
        if(!id_valid(candidate.id)||(!candidate.reply_id.empty()&&!id_valid(candidate.reply_id))) return Error::Message;
    } else {
        const auto marker=body.find('{'); candidate.text=body.substr(0,marker);
        if(candidate.text.size()>67) return Error::Message;
        if(marker!=std::string_view::npos) {
            candidate.id=body.substr(marker+1); const auto extension=candidate.id.find('}');
            if(extension!=std::string_view::npos) {
                candidate.reply_id=candidate.id.substr(extension+1); candidate.id=candidate.id.substr(0,extension);
                candidate.kind=MessageKind::UnsupportedReplyAck;
            }
            if(!id_valid(candidate.id)||(!candidate.reply_id.empty()&&!id_valid(candidate.reply_id))) return Error::Message;
        }
    }
    out=candidate; return Error::None;
}
Error encode_message(std::string_view addressee,std::string_view body,std::string_view id,std::span<char> out,std::size_t& size) {
    size=0; Address address;
    if(!parse_address(addressee,address)||addressee.size()>9||!weave::valid_message(body)||(!id.empty()&&!id_valid(id))) return Error::Message;
    const auto needed=11+body.size()+(id.empty() ? 0 : 1+id.size());
    if(out.size()<needed) return Error::Overflow;
    out[size++]=':'; std::fill_n(out.begin()+size,9,' ');
    for(std::size_t i=0;i<addressee.size();++i) out[size+i]=upper(addressee[i]);
    size+=9; out[size++]=':'; std::copy(body.begin(),body.end(),out.begin()+size); size+=body.size();
    if(!id.empty()) { out[size++]='{'; std::copy(id.begin(),id.end(),out.begin()+size); size+=id.size(); }
    return Error::None;
}
void LineFramer::reset() { length_=0; discarding_=false; cr_=false; completed_=false; }
LineEvent LineFramer::feed(std::uint8_t byte) {
    if(completed_) { length_=0; completed_=false; }
    if(byte=='\n') {
        const bool bad=discarding_||!cr_; cr_=false; discarding_=false; completed_=true;
        if(bad) { length_=0; return LineEvent::Discarded; }
        return LineEvent::Ready;
    }
    if(discarding_) return LineEvent::None;
    if(cr_) { discarding_=true; return LineEvent::None; }
    if(byte=='\r') { cr_=true; return LineEvent::None; }
    if(byte==0||length_==bytes_.size()) { discarding_=true; return LineEvent::None; }
    bytes_[length_++]=static_cast<char>(byte); return LineEvent::None;
}
Login parse_logresp(std::string_view line,std::string_view expected_call) {
    constexpr std::string_view prefix="# logresp ";
    if(!line.starts_with(prefix)) return Login::Other;
    line.remove_prefix(prefix.size()); const auto space=line.find(' ');
    if(space==std::string_view::npos) return Login::Invalid;
    Address actual{},expected{};
    if(!parse_address(line.substr(0,space),actual)||!parse_address(expected_call,expected)||actual!=expected) return Login::Invalid;
    line.remove_prefix(space+1); const auto end=line.find_first_of(", "); const auto token=line.substr(0,end);
    if(token=="verified") return Login::Verified;
    if(token=="unverified") return Login::ReadOnly;
    return Login::Invalid;
}
}
