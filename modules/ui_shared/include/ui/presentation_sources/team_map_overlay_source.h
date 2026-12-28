#pragma once

#include "platform/ui/team_ui_store_runtime.h"
#include "ui/presentation_sources/team_position_view.h"
#include "ui_map_runtime/map_overlay_projection_adapter.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ui::presentation_sources
{

struct TeamMapLocation
{
    uint32_t member_id = 0;
    int32_t lat_e7 = 0;
    int32_t lon_e7 = 0;
    int16_t alt_m = 0;
    uint32_t ts = 0;
    uint32_t color = 0;
    bool valid = false;
};

class TeamMapOverlaySource final : public ::ui::map_overlay::IMapOverlayTeamSource
{
  public:
    explicit TeamMapOverlaySource(
        ::team::ui::ITeamUiSnapshotStore& snapshot_store);
    ~TeamMapOverlaySource();

    TeamMapOverlaySource(const TeamMapOverlaySource&) = delete;
    TeamMapOverlaySource& operator=(const TeamMapOverlaySource&) = delete;

    std::size_t latestTeamPoints(TeamPoint* out,
                                 std::size_t capacity) const override;

    std::size_t latestTeamLocations(TeamMapLocation* out,
                                    std::size_t capacity) const;

    bool loadMemberLocation(uint32_t member_id,
                            TeamMapLocation& out) const;

    // Visit the same authorized reports used on the map. Borrow names from
    // the current roster and avoid creating a second array or label cache.
    template <typename Visit>
    void visitMemberPositions(uint32_t self, Visit visit) const
    {
        ::team::ui::TeamUiSnapshot snapshot;
        const std::vector<::team::ui::TeamPosSample>* samples = nullptr;
        if (!loadCachedPositions(snapshot, samples) || !samples) return;
        for (const auto& sample : *samples)
        {
            if (sample.member_id == self || !visibleTeamMemberPosition(snapshot, sample)) continue;
            for (const auto& member : snapshot.members)
            {
                if (member.node_id != sample.member_id) continue;
                visit(member.name, sample.lat_e7 / 1e7, sample.lon_e7 / 1e7);
                break;
            }
        }
    }

  private:
    ::team::ui::ITeamUiSnapshotStore& snapshot_store_;
    mutable bool cached_positions_valid_ = false;
    mutable uint32_t cached_positions_ms_ = 0;
    mutable ::team::TeamId cached_team_id_{};
    mutable std::vector<::team::ui::TeamPosSample> cached_samples_;
    mutable char* label_storage_ = nullptr;
    mutable bool label_storage_allocation_failed_logged_ = false;

    bool loadSnapshot(::team::ui::TeamUiSnapshot& out) const;
    bool loadCachedPositions(::team::ui::TeamUiSnapshot& snapshot,
                             const std::vector<::team::ui::TeamPosSample>*& samples) const;
    static TeamMapLocation locationFromSample(
        const ::team::ui::TeamUiSnapshot& snapshot,
        const ::team::ui::TeamPosSample& sample);
    static uint32_t colorForMember(const ::team::ui::TeamUiSnapshot& snapshot,
                                   uint32_t member_id);
    bool ensureLabelStorage() const;
    const char* labelForMember(
        const ::team::ui::TeamUiSnapshot& snapshot,
        uint32_t member_id,
        std::size_t index) const;
};

} // namespace ui::presentation_sources
