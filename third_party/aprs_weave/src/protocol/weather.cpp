#include "weave/weather.hpp"
#include <algorithm>
#include <cmath>
namespace weave::protocol {
namespace {
bool missing(std::string_view text) {
    return std::all_of(text.begin(),text.end(),[](char c){return c=='.';})||std::all_of(text.begin(),text.end(),[](char c){return c==' ';});
}
bool integer(std::string_view text,int& value,bool sign=false) {
    bool negative=sign&&!text.empty()&&text.front()=='-'; if(negative) text.remove_prefix(1);
    if(text.empty()) return false; value=0;
    for(char c:text) {if(c<'0'||c>'9') return false; value=value*10+c-'0';}
    if(negative) value=-value; return true;
}
void set(WeatherValue& field,std::string_view raw,double scale,double offset,WeatherReport& report,bool signed_value=false) {
    if(field.present) {field.state=ValueState::Invalid; report.duplicate_fields=true; return;}
    field.present=true; field.raw=raw;
    if(missing(raw)) return;
    int value;
    if(!integer(raw,value,signed_value)) {field.state=ValueState::Invalid; return;}
    field.value=value*scale+offset; field.state=ValueState::Valid;
}
void wind_pair(std::string_view text,WeatherReport& output) {
    const auto direction=text.substr(0,3), speed=text.substr(4,3);
    set(output.wind_degrees,direction,1,0,output); set(output.wind_mps,speed,0.514444444444,0,output);
    if(output.wind_degrees.valid()&&output.wind_degrees.value==0) output.wind_degrees.state=ValueState::Missing;
    if(output.wind_degrees.valid()&&output.wind_degrees.value>360) output.wind_degrees.state=ValueState::Invalid;
    if(direction=="000"&&speed=="000") output.wind_mps.state=ValueState::Missing;
}
bool time(std::string_view text,WeatherTimestamp& output) {
    output.raw=text; if(missing(text)) return true;
    int month,day,hour,minute;
    if(!integer(text.substr(0,2),month)||!integer(text.substr(2,2),day)||!integer(text.substr(4,2),hour)||!integer(text.substr(6,2),minute)) return false;
    const int maximum=month==2 ? 29 : month==4||month==6||month==9||month==11 ? 30 : 31;
    if(month<1||month>12||day<1||day>maximum||hour>23||minute>59) return false;
    output.month=static_cast<std::uint8_t>(month);output.day=static_cast<std::uint8_t>(day);
    output.hour=static_cast<std::uint8_t>(hour);output.minute=static_cast<std::uint8_t>(minute);output.state=ValueState::Valid;return true;
}
bool compressed_wind(WeatherReport& report) {
    const auto extension=report.position.extension;
    if(extension.size()!=3||extension[0]==' ') return true;
    auto& direction=report.wind_degrees; auto& speed=report.wind_mps;
    direction.present=speed.present=true; direction.raw=extension.substr(0,1);speed.raw=extension.substr(1,1);
    const int c=static_cast<unsigned char>(extension[0])-33,s=static_cast<unsigned char>(extension[1])-33,t=static_cast<unsigned char>(extension[2])-33;
    if(c<0||c>90||s<0||s>90||t<0||t>63) {direction.state=speed.state=ValueState::Invalid;return false;}
    if((t&24)==16||c==90) {direction.present=speed.present=false;direction.raw={};speed.raw={};return true;}
    direction.state=speed.state=ValueState::Valid;direction.value=c*4;
    speed.value=(std::pow(1.08,s)-1)*0.514444444444;return true;
}
}
WeatherError parse_weather(std::string_view information,WeatherReport& output) {
    output={};output.raw=information;if(information.empty()) return WeatherError::Short;
    WeatherError error=WeatherError::None;std::string_view body;
    if(information[0]=='_') {
        output.positionless=true;
        if(information.size()<9) return WeatherError::Short;
        if(!time(information.substr(1,8),output.timestamp)) {output.timestamp.state=ValueState::Invalid;error=WeatherError::Timestamp;}
        body=information.substr(9);
    } else {
        const auto position_error=parse_position(information,output.position);
        if(!output.position.weather) return position_error==PositionError::Short ? WeatherError::Short : WeatherError::Unsupported;
        if(position_error!=PositionError::None) error=WeatherError::Position;
        body=output.position.comment;
        if(output.position.encoding==PositionEncoding::Compressed) compressed_wind(output);
    }
    if(body.size()>=7&&body[3]=='/') {wind_pair(body.substr(0,7),output);body.remove_prefix(7);}
    while(!body.empty()) {
        WeatherValue* field=nullptr;unsigned width=3;double scale=1,offset=0;bool signed_value=false;
        switch(body[0]) {
        case 'c':field=&output.wind_degrees;break;
        case 's':field=&output.wind_mps;scale=0.44704;break;
        case 'g':field=&output.gust_mps;scale=0.44704;break;
        case 't':field=&output.temperature_c;scale=5.0/9;offset=-32*scale;signed_value=true;break;
        case 'r':field=&output.rain_hour_mm;scale=0.254;break;
        case 'p':field=&output.rain_24h_mm;scale=0.254;break;
        case 'P':field=&output.rain_midnight_mm;scale=0.254;break;
        case 'h':field=&output.humidity_percent;width=2;break;
        case 'b':field=&output.pressure_hpa;width=5;scale=0.1;break;
        case 'L':field=&output.luminosity_w_m2;break;
        case 'l':field=&output.luminosity_w_m2;offset=1000;break;
        default:output.suffix=body;return error;
        }
        if(body.size()<width+1) {field->present=true;field->raw=body.substr(1);field->state=ValueState::Invalid;output.suffix=body;return WeatherError::Short;}
        const char tag=body[0];set(*field,body.substr(1,width),scale,offset,output,signed_value);
        if(field->valid()&&tag=='c') {
            if(field->value==0) field->state=ValueState::Missing;
            else if(field->value>360) field->state=ValueState::Invalid;
        }
        if(field->valid()&&tag=='h'&&field->value==0) field->value=100;
        body.remove_prefix(width+1);
    }
    return error;
}
}
