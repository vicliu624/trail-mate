/**
 * @file team_track_sampler.cpp
 * @brief Periodic Team track sampler implementation
 */

#include "team/usecase/team_track_sampler.h"

#include <cmath>
#include <ctime>

namespace team
{
namespace
{
constexpr uint32_t kMinValidEpoch = 1577836800U; // 2020-01-01
}

void TeamTrackSampler::update(TeamController* controller, bool team_active)
{
    const auto generation = team_active && controller ? controller->positionGeneration() : 0;
    if (!generation)
    {
        reset();
        return;
    }

    const uint32_t now_ms = runtime_.nowMillis();
    if (generation != generation_)
    {
        generation_ = generation;
        startWindow(now_ms);
    }

    while (count_ < proto::kTeamTrackMaxPoints &&
           static_cast<int32_t>(now_ms - next_sample_ms_) >= 0)
    {
        samplePoint(now_ms);
        next_sample_ms_ += kSampleIntervalMs;
        if (count_ >= proto::kTeamTrackMaxPoints)
        {
            flushWindow(controller);
            resetWindow(true);
            // Skip entire missed windows arithmetically. No new observation
            // can be attributed to those slots after sleep or suspension.
            constexpr uint32_t window_ms = proto::kTeamTrackMaxPoints * kSampleIntervalMs;
            if (static_cast<int32_t>(now_ms - next_sample_ms_) >= 0)
                next_sample_ms_ += (now_ms - next_sample_ms_) / window_ms * window_ms;
        }
    }
}

void TeamTrackSampler::reset()
{
    resetWindow(false);
}

void TeamTrackSampler::resetWindow(bool keep_schedule)
{
    count_ = 0;
    valid_mask_ = 0;
    start_ts_ = 0;
    if (!keep_schedule)
    {
        generation_ = 0;
        next_sample_ms_ = 0;
    }
}

void TeamTrackSampler::startWindow(uint32_t now_ms)
{
    resetWindow(true);
    next_sample_ms_ = now_ms;
}

void TeamTrackSampler::samplePoint(uint32_t now_ms)
{
    if (count_ >= proto::kTeamTrackMaxPoints)
    {
        return;
    }

    const uint32_t delay_ms = now_ms - next_sample_ms_;
    if (delay_ms < kSampleIntervalMs && track_source_.readTrackPoint(&points_[count_]))
    {
        valid_mask_ |= (1u << count_);
    }
    else
    {
        points_[count_].lat_e7 = 0;
        points_[count_].lon_e7 = 0;
    }

    if (start_ts_ == 0)
    {
        uint32_t now_s = runtime_.nowUnixSeconds();
        if (now_s >= kMinValidEpoch)
        {
            const uint32_t offset_s = (count_ * kSampleIntervalMs + delay_ms) / 1000;
            if (now_s - kMinValidEpoch >= offset_s) start_ts_ = now_s - offset_s;
        }
    }

    ++count_;
}

void TeamTrackSampler::flushWindow(TeamController* controller)
{
    if (!controller || count_ == 0)
    {
        return;
    }
    if (valid_mask_ == 0)
    {
        return;
    }

    proto::TeamTrackMessage msg{};
    msg.version = proto::kTeamTrackVersion;
    msg.start_ts = start_ts_;
    msg.interval_s = static_cast<uint16_t>(kSampleIntervalMs / 1000);
    msg.valid_mask = valid_mask_;
    msg.points.assign(points_.begin(), points_.begin() + count_);

    std::vector<uint8_t> payload;
    if (!proto::encodeTeamTrackMessage(msg, payload))
    {
        return;
    }

    controller->onTrackForTeam(generation_, payload, chat::ChannelId::PRIMARY);
}

} // namespace team
