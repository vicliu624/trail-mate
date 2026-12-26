#include "weave/mice.hpp"
namespace weave::protocol {
namespace {
int digit(char c) {
    if(c>='0'&&c<='9') return c-'0';
    if(c>='A'&&c<='J') return c-'A';
    if(c>='P'&&c<='Y') return c-'P';
    if(c=='K'||c=='L'||c=='Z') return -1;
    return -2;
}
void valid(ReportValue<double>& v,double n) {v.value=n;v.state=ValueState::Valid;}
void device(MicEReport& o) {
    auto c=o.position.comment;
    if(c.empty()) return;
    const char t=c.front();
    if(t!=' '&&t!='>'&&t!=']'&&t!='`'&&t!='\'') return;
    o.type_signature=c.substr(0,1); c.remove_prefix(1);
    o.position.messaging=t=='>'||t==']'||t=='`';
    std::size_t suffix=0;
    if(t=='`'&&c.size()>=2&&c[c.size()-2]=='_') {
        switch(c.back()) {
        case ' ':o.device="Yaesu VX-8";break;
        case '"':o.device="Yaesu FTM-350";break;
        case '#':o.device="Yaesu VX-8G";break;
        case '$':o.device="Yaesu FT1D";break;
        case '%':o.device="Yaesu FTM-400DR";break;
        case ')':o.device="Yaesu FTM-100D";break;
        case '(':o.device="Yaesu FT2D";break;
        case '0':o.device="Yaesu FT3D";break;
        case '1':o.device="Yaesu FTM-300D";break;
        case '3':o.device="Yaesu FT5D";break;
        default:break;
        }
        if(o.device!="Unknown") suffix=2;
    }
    if(!c.empty()&&t=='>'&&(c.back()=='='||c.back()=='^')) {o.device=c.back()=='='?"Kenwood TH-D72":"Kenwood TH-D74";suffix=1;}
    if(!c.empty()&&t==']'&&c.back()=='=') {o.device="Kenwood TM-D710";suffix=1;}
    // Unsuffixed Kenwood signatures identify a family, not an exact model.
    if(o.device=="Unknown"&&t=='>') o.device="Kenwood TH-D7 family";
    if(o.device=="Unknown"&&t==']') o.device="Kenwood TM-D700 family";
    if(suffix) {o.suffix_signature=c.substr(c.size()-suffix);c.remove_suffix(suffix);}
    if(c.size()>=4&&c[3]=='}') {
        int n=0;bool ok=true;
        for(int i=0;i<3;++i) {const auto b=static_cast<unsigned char>(c[i]);if(b<33||b>123) ok=false; n=n*91+b-33;}
        if(ok) {valid(o.position.altitude_meters,n-10000);c.remove_prefix(4);}
        else o.position.altitude_meters.state=ValueState::Invalid;
    }
    o.position.comment=c;
}
}
MicEError parse_mice(std::string_view dest,std::string_view info,MicEReport& o) {
    o={};o.destination=dest;o.position.raw=info;o.position.encoding=PositionEncoding::MicE;
    if(info.empty()||(info[0]!='`'&&info[0]!='\'')) return MicEError::Unsupported;
    if(info.size()<9) return MicEError::Short;
    o.position.symbol_supported=decode_symbol(info[8],info[7],o.position.symbol);
    o.raw_comment=info.substr(9);o.position.comment=o.raw_comment;device(o);
    if(dest.size()!=6) return MicEError::Destination;
    int digits[6]{},standard=0,custom=0,ambiguity=0;
    bool blank=false;
    for(int i=0;i<6;++i) {
        const char c=dest[i];const int d=digit(c);
        if(d==-2||(i<2&&d<0)||(i>=3&&!((c>='0'&&c<='9')||c=='L'||(c>='P'&&c<='Z')))) return MicEError::Destination;
        if(d<0) {blank=true;++ambiguity;} else if(blank) return MicEError::Destination;
        digits[i]=d<0?0:d;
        if(i<3) {if(c>='P'&&c<='Z') standard|=4>>i; if(c>='A'&&c<='K') custom|=4>>i;}
    }
    o.position.ambiguity=static_cast<std::uint8_t>(ambiguity);
    if(!(standard&&custom)) {
        const int bits=standard|custom;o.custom_status=custom!=0;
        o.status=bits==0?MicEStatus::Emergency:static_cast<MicEStatus>((custom?8:1)+bits);
    }
    const auto byte=[&](int i){return static_cast<int>(static_cast<unsigned char>(info[i]));};
    const int degrees=digits[0]*10+digits[1];
    double minutes=digits[2]*10+digits[3]+(digits[4]*10+digits[5])/100.0;
    if(ambiguity==1) minutes+=.05;
    if(ambiguity==2) minutes+=.5;
    if(ambiguity==3) minutes+=5;
    if(ambiguity==4) minutes=30;
    if(minutes<60&&degrees+minutes/60<=90) valid(o.position.latitude,(dest[3]>='P'?1:-1)*(degrees+minutes/60));
    else o.position.latitude.state=ValueState::Invalid;
    int lon=byte(1)-28+(dest[4]>='P'?100:0);
    if(lon>=180&&lon<=189) lon-=80;
    else if(lon>=190&&lon<=199) lon-=190;
    int lm=byte(2)-28;if(lm>=60) lm-=60;
    const int lh=byte(3)-28;
    double longitude_minutes=lm+lh/100.0;
    if(ambiguity==1) longitude_minutes=lm+(lh/10)/10.0+.05;
    if(ambiguity==2) longitude_minutes=lm+.5;
    if(ambiguity==3) longitude_minutes=(lm/10)*10+5;
    if(ambiguity==4) longitude_minutes=30;
    const bool valid_degrees=byte(1)>=38&&byte(1)<=127;
    const bool valid_minutes=byte(2)>=38&&byte(2)<=97;
    if(valid_degrees&&valid_minutes&&lh>=0&&lh<=99&&lon>=0&&longitude_minutes<60&&lon+longitude_minutes/60<=180)
        valid(o.position.longitude,(dest[5]>='P'?-1:1)*(lon+longitude_minutes/60));
    else o.position.longitude.state=ValueState::Invalid;
    if(byte(4)>=28&&byte(4)<=127&&byte(5)>=28&&byte(5)<=127&&byte(6)>=28&&byte(6)<=127) {
        int speed=(byte(4)-28)*10+(byte(5)-28)/10;if(speed>=800) speed-=800;
        int course=((byte(5)-28)%10)*100+byte(6)-28;if(course>=400) course-=400;
        valid(o.position.speed_knots,speed);
        if(course>0&&course<=360) valid(o.position.course_degrees,course);
        else if(course>360) o.position.course_degrees.state=ValueState::Invalid;
    } else {o.position.speed_knots.state=ValueState::Invalid;o.position.course_degrees.state=ValueState::Invalid;}
    o.position.position_valid=o.position.latitude.valid()&&o.position.longitude.valid();
    // Do not infer GPS fix freshness from DTI: deployed Kenwood devices invert it.
    return o.position.position_valid?MicEError::None:MicEError::Coordinates;
}
}
