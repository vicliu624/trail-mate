#include "weave/report.hpp"
namespace weave::protocol {
namespace {
bool status(std::string_view info,StatusReport& s) {
    s.raw=info;s.text=info.substr(1);
    if(s.text.size()>=7&&s.text[6]=='z') {
        bool digits=true;for(int i=0;i<6;++i) digits&=s.text[i]>='0'&&s.text[i]<='9';
        if(digits) {
            s.timestamp.raw=s.text.substr(0,7);s.timestamp.kind=TimestampKind::DayUtc;
            s.timestamp.day=static_cast<std::uint8_t>((s.text[0]-'0')*10+s.text[1]-'0');
            s.timestamp.hour=static_cast<std::uint8_t>((s.text[2]-'0')*10+s.text[3]-'0');
            s.timestamp.minute=static_cast<std::uint8_t>((s.text[4]-'0')*10+s.text[5]-'0');
            s.timestamp_state=s.timestamp.day>=1&&s.timestamp.day<=31&&s.timestamp.hour<24&&s.timestamp.minute<60?ValueState::Valid:ValueState::Invalid;
            s.text.remove_prefix(7);
        }
    }
    s.text_valid=s.text.size()<=(s.timestamp_state==ValueState::Missing?62u:55u);
    for(const unsigned char c:s.text) if(c<32||c>126||c=='|'||c=='~') s.text_valid=false;
    return s.text_valid&&s.timestamp_state!=ValueState::Invalid;
}
}
ReportError parse_report(const Tnc2& packet,AprsReport& o) {
    o={};o.outer=packet;o.packet=packet;
    while(o.packet.information.starts_with('}')) {
        if(o.third_party_depth==2) return o.error=ReportError::Encapsulation;
        Tnc2 inner;
        if(parse_tnc2(o.packet.information.substr(1),inner)!=Error::None) return o.error=ReportError::Encapsulation;
        o.packet=inner;++o.third_party_depth;
    }
    const auto info=o.packet.information;
    if(info.empty()) return o.error=ReportError::Malformed;
    const char dti=info.front();
    if(dti=='`'||dti=='\'') {
        o.kind=ReportKind::MicE;
        const auto destination=o.packet.destination.substr(0,o.packet.destination.find('-'));
        const auto e=parse_mice(destination,info,o.mice);o.position=o.mice.position;
        return o.error=e==MicEError::None?ReportError::None:ReportError::Malformed;
    }
    if(dti=='>') {o.kind=ReportKind::Status;return o.error=status(info,o.status)?ReportError::None:ReportError::Malformed;}
    if(dti==':') {o.kind=ReportKind::Message;return o.error=parse_message(info,o.message)==Error::None?ReportError::None:ReportError::Malformed;}
    if(dti=='_') {o.kind=ReportKind::Weather;const auto e=parse_weather(info,o.weather);o.position=o.weather.position;return o.error=e==WeatherError::None?ReportError::None:ReportError::Malformed;}
    if(dti=='!'||dti=='='||dti=='/'||dti=='@'||dti==';'||dti==')') {
        const auto e=parse_position(info,o.position);
        o.kind=dti==';'?ReportKind::Object:dti==')'?ReportKind::Item:ReportKind::Position;
        if(o.position.weather) {
            const auto we=parse_weather(info,o.weather);
            if(o.kind==ReportKind::Position) o.kind=ReportKind::Weather;
            return o.error=e==PositionError::None&&we==WeatherError::None?ReportError::None:ReportError::Malformed;
        }
        return o.error=e==PositionError::None?ReportError::None:ReportError::Malformed;
    }
    return o.error=ReportError::Unsupported;
}
}
