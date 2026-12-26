#include "weave/beacon_schedule.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace weave::services {
namespace {
std::uint64_t after(std::uint64_t now,std::uint64_t delay){return now>UINT64_MAX-delay?UINT64_MAX:now+delay;}
bool usable(const OwnPositionSnapshot& p){return p.source!=PositionSource::None&&p.source<=PositionSource::External&&p.state==FixState::Valid&&p.fix.valid&&p.fix.latitude.valid()&&p.fix.longitude.valid()&&std::isfinite(p.fix.latitude.value)&&std::isfinite(p.fix.longitude.value)&&std::abs(p.fix.latitude.value)<=90&&std::abs(p.fix.longitude.value)<=180;}
bool moving(const OwnPositionSnapshot& p){return usable(p)&&p.source==PositionSource::External&&p.fix.speed_knots.valid()&&p.fix.course_degrees.valid()&&std::isfinite(p.fix.speed_knots.value)&&p.fix.speed_knots.value>=0&&std::isfinite(p.fix.course_degrees.value)&&p.fix.course_degrees.value>=0&&p.fix.course_degrees.value<=360;}
}
bool valid_beacon_schedule(const BeaconScheduleSettings& s) {
    if(s.mode>BeaconMode::Smart||s.profile>=3||s.interval_ms<30000||s.interval_ms>3600000||s.minimum_gap_ms<30000||s.minimum_gap_ms>3600000)return false;
    for(const auto& p:s.profiles) {
        if(!std::isfinite(p.slow_knots)||!std::isfinite(p.fast_knots)||!std::isfinite(p.turn_min_knots)||!std::isfinite(p.turn_angle)||!std::isfinite(p.turn_slope)||p.slow_knots<0||p.fast_knots<=p.slow_knots||p.turn_min_knots<=0||p.turn_angle<=0||p.turn_angle>180||p.turn_slope<0||p.slow_ms<30000||p.slow_ms>3600000||p.fast_ms<30000||p.fast_ms>p.slow_ms||p.turn_ms<30000||p.turn_ms>3600000)return false;
    }
    return true;
}
std::uint32_t BeaconSchedule::interval(const OwnPositionSnapshot& p) const {
    if(settings_.mode!=BeaconMode::Smart||!moving(p))return settings_.interval_ms;
    const auto& profile=settings_.profiles[settings_.profile];const auto speed=p.fix.speed_knots.value;
    if(speed<=profile.slow_knots)return profile.slow_ms;if(speed>=profile.fast_knots)return profile.fast_ms;
    const double delay=double(profile.fast_ms)*profile.fast_knots/speed;
    return static_cast<std::uint32_t>(std::clamp(delay,double(profile.fast_ms),double(profile.slow_ms)));
}
BeaconScheduleError BeaconSchedule::configure(const BeaconScheduleSettings& s,std::uint64_t now) {
    if(!valid_beacon_schedule(s))return BeaconScheduleError::Settings;
    if(state_.in_flight)return BeaconScheduleError::Busy;
    if(clock_seen_&&now<last_clock_)return BeaconScheduleError::Time;
    settings_=s;state_.mode=s.mode;state_.pending=false;state_.reason=BeaconScheduleError::None;
    configured_at_=now;state_.due=after(now,s.interval_ms);last_clock_=now;clock_seen_=true;return BeaconScheduleError::None;
}
BeaconScheduleError BeaconSchedule::request(std::uint64_t now) {
    if(clock_seen_&&now<last_clock_)return BeaconScheduleError::Time;
    if(state_.pending||state_.in_flight)return BeaconScheduleError::Busy;
    state_.pending=true;manual_expires_=after(now,30000);last_clock_=now;clock_seen_=true;return BeaconScheduleError::None;
}
bool BeaconSchedule::next(std::uint64_t now,const OwnPositionSnapshot& p,bool allowed,bool budget,BeaconTrigger& out) {
    out={};
    if(clock_seen_&&now<last_clock_){state_.reason=BeaconScheduleError::Time;return false;}last_clock_=now;clock_seen_=true;
    if(state_.in_flight)return false;
    if(state_.pending&&now>=manual_expires_){state_.pending=false;state_.reason=BeaconScheduleError::Expired;return false;}
    if(state_.paused||!allowed||!budget){state_.reason=BeaconScheduleError::Unavailable;return false;}
    if(!usable(p)){state_.reason=BeaconScheduleError::Position;return false;}
    bool turn=false;const bool automatic=settings_.mode!=BeaconMode::Manual;
    if(settings_.mode==BeaconMode::Smart&&!moving(p)&&!state_.pending){state_.reason=BeaconScheduleError::Position;return false;}
    if(now<retry_after_){state_.reason=BeaconScheduleError::Cooldown;return false;}
    if(attempted_&&now-last_attempt_<settings_.minimum_gap_ms){state_.reason=BeaconScheduleError::Cooldown;return false;}
    if(settings_.mode==BeaconMode::Smart&&moving(p)) {
        state_.due=after(attempted_?last_attempt_:configured_at_,interval(p));const auto& profile=settings_.profiles[settings_.profile];
        if(course_seen_&&p.fix.speed_knots.value>=profile.turn_min_knots&&now-last_attempt_>=profile.turn_ms) {
            const double diff=std::abs(p.fix.course_degrees.value-last_course_);const double angle=std::min(diff,360-diff);
            turn=angle>=profile.turn_angle+profile.turn_slope/p.fix.speed_knots.value;
        }
    }
    if(!state_.pending&&(!automatic||(!turn&&now<state_.due)))return false;
    if(state_.generation==UINT32_MAX){state_.reason=BeaconScheduleError::Stale;return false;}
    ++state_.generation;reserved_=p;reserved_at_=now;out.generation=state_.generation;out.position=p;out.manual=state_.pending;out.turn=!out.manual&&turn;
    state_.pending=false;state_.in_flight=true;state_.reason=BeaconScheduleError::None;return true;
}
BeaconScheduleError BeaconSchedule::complete(std::uint32_t generation,std::uint64_t now,bool submitted,bool success) {
    if(!state_.in_flight||generation!=state_.generation)return BeaconScheduleError::Stale;
    if(now<reserved_at_)return BeaconScheduleError::Time;
    if(success&&!submitted)return BeaconScheduleError::Settings;
    last_clock_=std::max(last_clock_,now);clock_seen_=true;state_.in_flight=false;
    if(submitted){last_attempt_=now;attempted_=true;}
    if(success){state_.last_success=now;if(moving(reserved_)){last_course_=reserved_.fix.course_degrees.value;course_seen_=true;}}
    state_.due=after(now,success?interval(reserved_):settings_.minimum_gap_ms);
    retry_after_=success?0:after(now,settings_.minimum_gap_ms);
    state_.reason=success?BeaconScheduleError::None:BeaconScheduleError::Unavailable;return BeaconScheduleError::None;
}
}
