#pragma once
#include "weave/own_position.hpp"
namespace weave::services {
enum class BeaconMode : std::uint8_t { Manual, Timed, Smart };
struct SmartProfile {double slow_knots{1},fast_knots{30},turn_min_knots{1},turn_angle{30},turn_slope{30};std::uint32_t slow_ms{1800000},fast_ms{60000},turn_ms{30000};};
struct BeaconScheduleSettings {BeaconMode mode{BeaconMode::Manual};std::uint32_t interval_ms{600000},minimum_gap_ms{30000};std::array<SmartProfile,3> profiles{{{}, {.5,8,.5,30,15,1800000,120000,60000},{.2,3,.2,40,5,1800000,180000,120000}}};std::uint8_t profile{};};
enum class BeaconScheduleError { None, Settings, Busy, Time, Expired, Unavailable, Position, Cooldown, Stale };
struct BeaconTrigger {std::uint32_t generation{};OwnPositionSnapshot position;bool manual{},turn{};};
struct BeaconScheduleSnapshot {BeaconMode mode{BeaconMode::Manual};std::uint64_t due{},last_success{};std::uint32_t generation{};bool pending{},in_flight{},paused{};BeaconScheduleError reason{BeaconScheduleError::None};};
bool valid_beacon_schedule(const BeaconScheduleSettings& settings);
// Single owner, object and output in PSRAM. Transport/budget permissions are
// supplied by owner; reservation is not transmission or an ACKable message.
class BeaconSchedule {
    BeaconScheduleSettings settings_;
    BeaconScheduleSnapshot state_;
    OwnPositionSnapshot reserved_;
    double last_course_{};
    std::uint64_t last_clock_{},last_attempt_{},manual_expires_{},configured_at_{},retry_after_{},reserved_at_{};
    bool clock_seen_{},attempted_{},course_seen_{};
    std::uint32_t interval(const OwnPositionSnapshot& position) const;
public:
    BeaconScheduleError configure(const BeaconScheduleSettings& settings,std::uint64_t now);
    BeaconScheduleError request(std::uint64_t now);
    void pause(bool value) {state_.paused=value;}
    void cancel_pending(){state_.pending=false;}
    bool next(std::uint64_t now,const OwnPositionSnapshot& position,bool transport_allowed,bool budget_allowed,BeaconTrigger& output);
    BeaconScheduleError complete(std::uint32_t generation,std::uint64_t now,bool submitted,bool success);
    const BeaconScheduleSnapshot& snapshot() const {return state_;}
};
}
