#pragma once
#include "weave/position.hpp"
#include <array>
namespace weave::services {
enum class PositionSource : std::uint8_t { None, Manual, Saved, External };
enum class FixState : std::uint8_t { Missing, Valid, Invalid, Stale };
enum class OwnPositionError { None, Coordinates, Field, Name, Slot, Time };
struct OwnFix {
    protocol::ReportValue<double> latitude,longitude,altitude_meters,speed_knots,course_degrees;
    bool valid{};
};
struct SavedPosition {std::array<char,17> name{};OwnFix fix;bool used{};};
struct StoredLocation {double latitude{},longitude{},altitude_meters{};bool valid{},altitude_present{};};
struct StoredPosition {std::array<char,17> name{};StoredLocation location;};
struct PositionSettings {PositionSource source{PositionSource::None};std::uint8_t slot{};StoredLocation manual;std::array<StoredPosition,10> saved{};};
bool valid_position_settings(const PositionSettings& settings);
struct OwnPositionSnapshot {OwnFix fix;PositionSource source{PositionSource::None};FixState state{FixState::Missing};std::uint64_t received{};std::uint8_t slot{};bool smart_eligible{};};
// Single owner; allocate object/output in PSRAM. No dynamic memory or borrowed views.
class OwnPosition {
    std::array<SavedPosition,10> saved_{};
    OwnFix manual_,external_;
    PositionSource source_{PositionSource::None};
    std::uint64_t received_{};
    std::uint8_t slot_{};
    bool external_seen_{};
public:
    OwnPositionError manual(double latitude,double longitude,protocol::ReportValue<double> altitude={});
    OwnPositionError save(unsigned slot,std::string_view name,double latitude,double longitude,protocol::ReportValue<double> altitude={});
    OwnPositionError erase(unsigned slot);
    OwnPositionError select(PositionSource source,unsigned slot=0);
    OwnPositionError external(const OwnFix& fix,std::uint64_t received);
    void snapshot(std::uint64_t now,std::uint64_t max_age,OwnPositionSnapshot& output) const;
    const SavedPosition* saved(unsigned slot) const;
    void settings(PositionSettings& output) const;
    bool restore(const PositionSettings& settings);
    static protocol::RelativePosition relative(const OwnPositionSnapshot& own,const protocol::PositionReport& peer,bool peer_stale);
};
}
