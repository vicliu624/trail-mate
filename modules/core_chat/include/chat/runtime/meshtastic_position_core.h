#pragma once

#include <cstddef>
#include <cstdint>

#include "../../../../core_communication/include/communication/position.h"
#include "meshtastic/mesh.pb.h"

namespace chat::runtime
{

struct MeshtasticPositionInput
{
    bool valid = false;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    bool has_altitude = false;
    double altitude_m = 0.0;
    bool has_speed = false;
    double speed_mps = 0.0;
    bool has_course = false;
    double course_deg = 0.0;
    uint32_t satellites = 0;
    uint32_t timestamp_s = 0;
};

// A reply may disclose only a live device measurement. The time supplied
// by the platform describes the read, not the original measurement.
template <typename Fix>
inline MeshtasticPositionInput currentPositionInput(const Fix& fix, uint32_t now)
{
    MeshtasticPositionInput input{};
    if (!::communication::position::currentDevice(fix)) return input;
    input.valid = true;
    input.latitude_deg = fix.lat;
    input.longitude_deg = fix.lng;
    input.has_altitude = fix.has_alt;
    input.altitude_m = fix.alt_m;
    input.has_speed = fix.has_speed;
    input.speed_mps = fix.speed_mps;
    input.has_course = fix.has_course;
    input.course_deg = fix.course_deg;
    input.satellites = fix.satellites;
    input.timestamp_s = ::communication::position::measurementEpoch(now, fix.age);
    return input;
}

enum class MeshtasticPositionAvailabilityReason : uint8_t
{
    Available,
    InvalidFix,
    InvalidCoordinates,
};

struct MeshtasticPositionAvailability
{
    bool available = false;
    MeshtasticPositionAvailabilityReason reason =
        MeshtasticPositionAvailabilityReason::InvalidFix;
};

class MeshtasticPositionCore final
{
  public:
    static MeshtasticPositionAvailability resolveAvailability(
        const MeshtasticPositionInput& input);

    static bool buildPositionPayload(const MeshtasticPositionInput& input,
                                     uint8_t* out_buf,
                                     size_t* out_len);

    // Mutates caller-owned Data scratch before encoding/encryption. No heap or
    // resident storage. A false result must never be transmitted or mirrored.
    static bool applyChannelPrecision(meshtastic_Data& data,
                                      bool has_module_settings,
                                      uint32_t precision_bits);
};

} // namespace chat::runtime
