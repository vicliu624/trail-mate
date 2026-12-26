#pragma once

#include "gps/domain/location_fix.h"
#include "platform/ui/gps_runtime.h"
#include <cmath>

namespace ui::support
{
// Common route-following policy. Readers retain their format-specific matching,
// guidance and arrival semantics; this owner holds no route or search buffers.
class RouteFollowingSession
{
  public:
    enum class Format : uint8_t
    {
        None,
        Kml,
        Native
    };
    struct Capabilities
    {
        bool match_preview = false;
        bool can_replan = false;
    };
    struct Input
    {
        Format format = Format::None;
        bool loaded = false, ready = false, active = false;
        bool visible = false, blocked = false, storage = false;
        bool arrived = false;
    };
    struct View
    {
        double deviation_distance_m = 0.0;
        bool following = false, can_match = false, deviation_active = false;

      private:
        friend class RouteFollowingSession;
        Format format_ = Format::None;
        bool gps_lease_ = false;
    };
    static constexpr uint32_t kMaximumFixAgeMs = 5000;
    static Capabilities capabilities(Format format, bool planning_supported)
    {
        return {format == Format::Kml, format == Format::Native && planning_supported};
    }
    RouteFollowingSession() = default;
    ~RouteFollowingSession() { stop(); }
    RouteFollowingSession(const RouteFollowingSession&) = delete;
    RouteFollowingSession& operator=(const RouteFollowingSession&) = delete;
    const View& view() const { return view_; }
    void update(const Input& input, const ::gps::GpsState& fix)
    {
        if (!input.loaded || input.format == Format::None)
        {
            stop();
            return;
        }
        if (view_.format_ != input.format) clearDeviation();
        view_.format_ = input.format;
        const bool available = input.visible && !input.blocked && input.storage && !input.arrived;
        view_.following = available && input.active;
        view_.can_match = available && input.ready &&
                          (input.active || capabilities(input.format, false).match_preview) &&
                          ::gps::isFreshGpsState(fix, kMaximumFixAgeMs);
        setLease(view_.following && input.ready);
        if (!view_.can_match) clearDeviation();
    }
    void arrived()
    {
        view_.following = view_.can_match = false;
        clearDeviation();
        setLease(false);
    }
    void clearDeviation()
    {
        view_.deviation_active = false;
        view_.deviation_distance_m = 0.0;
    }
    void deviationBounds(double lower, double upper, double enter_m, double clear_m)
    {
        if (!view_.can_match || !std::isfinite(lower) || !std::isfinite(upper) || lower < 0 || upper < lower)
        {
            clearDeviation();
            return;
        }
        // Conservative bounds must neither invent a deviation nor clear one
        // while the reader is still resolving uncertainty at the current fix.
        view_.deviation_distance_m = lower > clear_m ? lower : NAN;
        if (view_.deviation_active)
        {
            if (upper <= clear_m) view_.deviation_active = false;
        }
        else view_.deviation_active = lower > enter_m;
    }
    void stop()
    {
        setLease(false);
        view_ = {};
    }

  private:
    void setLease(bool enabled)
    {
        if (enabled == view_.gps_lease_) return;
        if (enabled) platform::ui::gps::acquire_power_lease("navigation-follow");
        else platform::ui::gps::release_power_lease("navigation-follow");
        view_.gps_lease_ = enabled;
    }
    View view_{};
};
static_assert(sizeof(RouteFollowingSession) <= 16, "Route policy must not own route/search buffers");
} // namespace ui::support
