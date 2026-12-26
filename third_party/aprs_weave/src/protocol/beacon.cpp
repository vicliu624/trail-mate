#include "weave/beacon.hpp"
#include <cmath>
namespace weave::protocol {
BeaconError encode_beacon(const services::OwnPositionSnapshot& own,const BeaconOptions& o,std::span<char> out,std::size_t& size) {
    size=0;const auto& f=own.fix;
    if(own.source==services::PositionSource::None||own.source>services::PositionSource::External||own.state!=services::FixState::Valid||!f.valid||!f.latitude.valid()||!f.longitude.valid()||!std::isfinite(f.latitude.value)||!std::isfinite(f.longitude.value)||std::abs(f.latitude.value)>90||std::abs(f.longitude.value)>180) return BeaconError::Position;
    AprsSymbol decoded;if(!decode_symbol(o.table,o.symbol,decoded))return BeaconError::Symbol;
    if(o.ambiguity>4)return BeaconError::Ambiguity;
    const bool motion=o.motion&&own.source==services::PositionSource::External&&f.speed_knots.valid()&&f.course_degrees.valid();
    if(motion&&(o.symbol=='_'||!std::isfinite(f.speed_knots.value)||!std::isfinite(f.course_degrees.value)||f.speed_knots.value<0||f.speed_knots.value>999||f.course_degrees.value<0||f.course_degrees.value>360))return BeaconError::Motion;
    const bool altitude=o.altitude&&f.altitude_meters.valid();
    if(altitude&&(!std::isfinite(f.altitude_meters.value)||f.altitude_meters.value/.3048< -99999||f.altitude_meters.value/.3048>999999))return BeaconError::Altitude;
    if(o.comment.size()>60||o.comment.find("/A=")!=std::string_view::npos)return BeaconError::Comment;
    for(const unsigned char c:o.comment)if(c<32||c>126||c=='|'||c=='~')return BeaconError::Comment;
    // Ambiguity removes precision; do not round across its cell boundary.
    const auto ticks=[&](double value){const double n=std::abs(value)*6000;return static_cast<unsigned>(o.ambiguity?std::floor(n):std::llround(n));};
    const unsigned lat=ticks(f.latitude.value),lon=ticks(f.longitude.value);
    if(o.ambiguity&&(lat/6000>=90||lon/6000>=180))return BeaconError::Ambiguity;
    const std::size_t required=20+(motion?7:0)+(altitude?9:0)+(o.comment.empty()?0:1+o.comment.size());
    if(out.size()<required)return BeaconError::Overflow;
    const auto digit=[&](unsigned value,unsigned count){const auto start=size;size+=count;for(unsigned i=0;i<count;++i){out[start+count-1-i]=static_cast<char>('0'+value%10);value/=10;}};
    const auto coordinate=[&](unsigned n,bool latitude,bool negative){
        const auto start=size;digit(n/6000,latitude?2:3);digit((n/100)%60,2);out[size++]='.';digit(n%100,2);out[size++]=latitude?(negative?'S':'N'):(negative?'W':'E');
        constexpr unsigned blanks[]={6,5,3,2};
        for(unsigned i=0;i<o.ambiguity;++i)out[start+blanks[i]+(latitude?0:1)]=' ';
    };
    out[size++]=o.messaging?'=':'!';coordinate(lat,true,std::signbit(f.latitude.value));out[size++]=o.table;
    coordinate(lon,false,std::signbit(f.longitude.value));out[size++]=o.symbol;
    if(motion) {unsigned course=static_cast<unsigned>(std::llround(f.course_degrees.value));if(!course)course=360;digit(course,3);out[size++]='/';digit(static_cast<unsigned>(std::llround(f.speed_knots.value)),3);}
    if(altitude) {out[size++]='/';out[size++]='A';out[size++]='=';const auto feet=std::llround(f.altitude_meters.value/.3048);if(feet<0){out[size++]='-';digit(static_cast<unsigned>(-feet),5);}else digit(static_cast<unsigned>(feet),6);}
    if(!o.comment.empty()){out[size++]=' ';for(char c:o.comment)out[size++]=c;}
    return BeaconError::None;
}
}
