#include "weave/position.hpp"
#include <cmath>
#include <algorithm>
namespace weave::protocol {
namespace {
template<class T> void valid(ReportValue<T>& field,T value) {field={value,ValueState::Valid};}
bool digits(std::string_view text,unsigned& value) {
    value=0; for(char c:text) {if(c<'0'||c>'9') return false; value=value*10+c-'0';} return !text.empty();
}
bool unknown(std::string_view text) {
    return std::all_of(text.begin(),text.end(),[](char c) {return c==' ';})||std::all_of(text.begin(),text.end(),[](char c) {return c=='.';});
}
bool plausible(std::string_view text) {
    return std::all_of(text.begin(),text.end(),[](char c) {return (c>='0'&&c<='9')||c==' '||c=='.';});
}
bool coordinate(std::string_view text,bool latitude,double& result,unsigned& ambiguity) {
    const unsigned degrees=latitude ? 2 : 3;
    if(text.size()!=degrees+6||text[degrees+2]!='.') return false;
    const auto hemisphere=text.back();
    if(latitude ? hemisphere!='N'&&hemisphere!='S' : hemisphere!='E'&&hemisphere!='W') return false;
    unsigned degree_value; if(!digits(text.substr(0,degrees),degree_value)) return false;
    const unsigned order[4]={degrees+4,degrees+3,degrees+1,degrees}; ambiguity=0;
    for(unsigned i=0;i<4&&text[order[i]]==' ';++i) ++ambiguity;
    for(unsigned i=ambiguity;i<4;++i) if(text[order[i]]<'0'||text[order[i]]>'9') return false;
    unsigned minute_digits=0;
    for(unsigned i: {degrees,degrees+1,degrees+3,degrees+4}) minute_digits=minute_digits*10+(text[i]==' ' ? 0 : text[i]-'0');
    constexpr double center[]={0,0.05,0.5,5,30};
    const double minutes=minute_digits/100.0+center[ambiguity];
    if(minutes>=60||degree_value>(latitude ? 90u : 180u)||(degree_value==(latitude ? 90u : 180u)&&minutes!=0)) return false;
    result=degree_value+minutes/60.0;
    if(hemisphere=='S'||hemisphere=='W') result=-result;
    return true;
}
bool timestamp(std::string_view text,PositionTimestamp& output) {
    output.raw=text; if(text.size()!=7) return false;
    unsigned a,b,c;
    if(!digits(text.substr(0,2),a)||!digits(text.substr(2,2),b)||!digits(text.substr(4,2),c)) return false;
    if(text[6]=='h') {if(a>23||b>59||c>59) return false; output.kind=TimestampKind::HmsUtc; output.hour=static_cast<std::uint8_t>(a); output.minute=static_cast<std::uint8_t>(b); output.second=static_cast<std::uint8_t>(c);}
    else if(text[6]=='z'||text[6]=='/') {if(a<1||a>31||b>23||c>59) return false; output.kind=text[6]=='z' ? TimestampKind::DayUtc : TimestampKind::DayLocal; output.day=static_cast<std::uint8_t>(a); output.hour=static_cast<std::uint8_t>(b); output.minute=static_cast<std::uint8_t>(c);}
    else return false;
    return true;
}
void altitude(std::string_view text,PositionReport& output) {
    const auto start=text.find("/A="); if(start==std::string_view::npos) return;
    auto& field=output.altitude_meters;
    if(text.size()<start+9||text.find("/A=",start+3)!=std::string_view::npos) {field.state=ValueState::Invalid; return;}
    auto number=text.substr(start+3,6); bool negative=number[0]=='-'; if(negative) number.remove_prefix(1);
    unsigned feet; if(!digits(number,feet)||(text.size()>start+9&&text[start+9]>='0'&&text[start+9]<='9')) {field.state=ValueState::Invalid; return;}
    valid(field,(negative ? -double(feet) : double(feet))*0.3048);
}
void extensions(PositionReport& output) {
    auto text=output.comment;
    if(text.size()>=7&&text.starts_with("PHG")) {
        output.extension=text.substr(0,7); unsigned p,g,d;
        if(digits(text.substr(3,1),p)) valid(output.phg.power_watts,double(p*p)); else output.phg.power_watts.state=ValueState::Invalid;
        const auto h=static_cast<unsigned char>(text[4]);
        if(h>='0'&&h<='~') valid(output.phg.height_haat_meters,10*std::pow(2.0,h-'0')*0.3048); else output.phg.height_haat_meters.state=ValueState::Invalid;
        if(digits(text.substr(5,1),g)) valid(output.phg.gain_db,double(g)); else output.phg.gain_db.state=ValueState::Invalid;
        if(digits(text.substr(6,1),d)&&d<=8) {output.phg.omnidirectional=d==0; if(d) valid(output.phg.directivity_degrees,double(d*45));}
        else output.phg.directivity_degrees.state=ValueState::Invalid;
        output.comment.remove_prefix(7);
    } else if(text.size()>=7&&text.starts_with("RNG")) {
        output.extension=text.substr(0,7); unsigned miles;
        if(digits(text.substr(3,4),miles)) valid(output.range_km,miles*1.609344); else output.range_km.state=ValueState::Invalid;
        output.comment.remove_prefix(7);
    } else if(!output.weather&&text.size()>=7&&text[3]=='/'&&plausible(text.substr(0,3))&&plausible(text.substr(4,3))) {
        output.extension=text.substr(0,7); unsigned c,s;
        const auto course=text.substr(0,3), speed=text.substr(4,3);
        const bool numeric_course=digits(course,c), numeric_speed=digits(speed,s);
        if(numeric_course&&c<=360) {if(c) valid(output.course_degrees,double(c));}
        else if(!unknown(course)) output.course_degrees.state=ValueState::Invalid;
        if(numeric_speed) {if(!(numeric_course&&c==0&&s==0)) valid(output.speed_knots,double(s));}
        else if(!unknown(speed)) output.speed_knots.state=ValueState::Invalid;
        output.comment.remove_prefix(7);
    }
    altitude(output.comment,output);
}
bool base91(std::string_view text,std::uint32_t& result) {
    result=0; for(unsigned char c:text) {if(c<'!'||c>'{') return false; result=result*91+c-33;} return true;
}
}
PositionError parse_position(std::string_view information,PositionReport& output) {
    output={}; output.raw=information;
    if(information.empty()) return PositionError::Short;
    const char type=information[0];
    if(type!='!'&&type!='='&&type!='/'&&type!='@'&&type!=';'&&type!=')') return PositionError::Unsupported;
    output.messaging=type=='='||type=='@'; auto body=information.substr(1);
    if(type==';') {
        output.entity=EntityKind::Object;
        if(body.size()<17) return PositionError::Short;
        output.entity_name=body.substr(0,9);
        while(!output.entity_name.empty()&&output.entity_name.back()==' ') output.entity_name.remove_suffix(1);
        if(output.entity_name.empty()||(body[9]!='*'&&body[9]!='_')) return PositionError::Entity;
        output.alive=body[9]=='*'; body.remove_prefix(10);
    } else if(type==')') {
        output.entity=EntityKind::Item;
        const auto delimiter=body.find_first_of("!_");
        if(delimiter==std::string_view::npos) return PositionError::Entity;
        if(delimiter<3||delimiter>9) return PositionError::Entity;
        output.entity_name=body.substr(0,delimiter); output.alive=body[delimiter]=='!'; body.remove_prefix(delimiter+1);
    }
    for(unsigned char c:output.entity_name) if(c<32||c>126) return PositionError::Entity;
    if(type=='/'||type=='@'||type==';') {
        if(body.size()<7) return PositionError::Short;
        if(!timestamp(body.substr(0,7),output.timestamp)) return PositionError::Timestamp;
        body.remove_prefix(7);
    }
    if(body.empty()) return PositionError::Short;
    if(body[0]>='0'&&body[0]<='9') {
        output.encoding=PositionEncoding::Uncompressed;
        if(body.size()<19) return PositionError::Short;
        output.symbol_supported=decode_symbol(body[8],body[18],output.symbol); output.weather=body[18]=='_';
        output.comment=body.substr(19);
        double latitude,longitude; unsigned a,b;
        const bool lat_valid=coordinate(body.substr(0,8),true,latitude,a), lon_valid=coordinate(body.substr(9,9),false,longitude,b);
        if(lat_valid) valid(output.latitude,latitude); else output.latitude.state=ValueState::Invalid;
        if(lon_valid) valid(output.longitude,longitude); else output.longitude.state=ValueState::Invalid;
        if(!lat_valid||!lon_valid||a!=b) return PositionError::Coordinates;
        output.position_valid=true; output.ambiguity=static_cast<std::uint8_t>(a);
        extensions(output); return PositionError::None;
    }
    output.encoding=PositionEncoding::Compressed;
    if(body.size()<13) return PositionError::Short;
    output.symbol_supported=decode_symbol(body[0],body[9],output.symbol,true); output.weather=body[9]=='_';
    output.comment=body.substr(13); output.extension=body.substr(10,3);
    std::uint32_t y,x;
    if(!base91(body.substr(1,4),y)||!base91(body.substr(5,4),x)) {output.latitude.state=output.longitude.state=ValueState::Invalid; return PositionError::Coordinates;}
    const double latitude=90-y/380926.0, longitude=x/190463.0-180;
    if(latitude< -90||latitude>90||longitude< -180||longitude>180) {output.latitude.state=output.longitude.state=ValueState::Invalid; return PositionError::Coordinates;}
    valid(output.latitude,latitude); valid(output.longitude,longitude); output.position_valid=true; output.comment=body.substr(13); output.extension=body.substr(10,3);
    if(body[10]!=' ') {
        std::uint32_t c,s,t;
        if(!base91(body.substr(10,1),c)||!base91(body.substr(11,1),s)||!base91(body.substr(12,1),t)||t>63) {
            output.course_degrees.state=output.speed_knots.state=output.altitude_meters.state=output.range_km.state=ValueState::Invalid;
        } else {
            valid(output.reported_current_fix,(t&32)!=0);
            if((t&24)==16) valid(output.altitude_meters,std::pow(1.002,c*91+s)*0.3048);
            else if(c==90) valid(output.range_km,2*std::pow(1.08,s)*1.609344);
            else if(!output.weather) {valid(output.course_degrees,double(c*4)); valid(output.speed_knots,std::pow(1.08,s)-1);}
        }
    }
    altitude(output.comment,output); return PositionError::None;
}
RelativePosition relative_position(double own_lat,double own_lon,double peer_lat,double peer_lon) {
    RelativePosition output;
    if(!std::isfinite(own_lat)||!std::isfinite(own_lon)||!std::isfinite(peer_lat)||!std::isfinite(peer_lon)||
        std::abs(own_lat)>90||std::abs(peer_lat)>90||std::abs(own_lon)>180||std::abs(peer_lon)>180) {
        output.distance_km.state=output.bearing_degrees.state=ValueState::Invalid; return output;
    }
    constexpr double rad=3.14159265358979323846/180;
    const auto a=own_lat*rad,b=peer_lat*rad,dl=(peer_lon-own_lon)*rad;
    const auto hav=std::pow(std::sin((b-a)/2),2)+std::cos(a)*std::cos(b)*std::pow(std::sin(dl/2),2);
    const auto distance=6371.0088*2*std::asin(std::sqrt(std::clamp(hav,0.0,1.0))); valid(output.distance_km,distance);
    if(distance>1e-9) {
        const auto bearing=std::atan2(std::sin(dl)*std::cos(b),std::cos(a)*std::sin(b)-std::sin(a)*std::cos(b)*std::cos(dl))/rad;
        valid(output.bearing_degrees,std::fmod(bearing+360,360));
    }
    return output;
}
RelativePosition relative_position(const PositionReport& own,const PositionReport& peer) {
    if(!own.position_valid||!peer.position_valid||!own.latitude.valid()||!own.longitude.valid()||!peer.latitude.valid()||!peer.longitude.valid()) return {};
    return relative_position(own.latitude.value,own.longitude.value,peer.latitude.value,peer.longitude.value);
}
}
