#include "chat/infra/lxmf/lxmf_announce_bootstrap.h"
#include "chat/infra/lxmf/lxmf_announce_clock_retry.h"
#include "chat/infra/lxmf/lxmf_announce_plan.h"
#include "platform/linux/epoch_quality.h"
#include "sys/epoch_observation.h"
#include "sys/gnss_epoch.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <thread>
#include <utility>

timex fake_kernel{};
int fake_kernel_result = TIME_OK;
bool kernel_query_read_only = true;
extern "C" int __wrap_adjtimex(timex* state)
{
    kernel_query_read_only = kernel_query_read_only && state->modes == 0;
    *state = fake_kernel;
    return fake_kernel_result;
}

uint32_t system_epoch;
namespace sys
{
uint32_t epoch_seconds_now() { return system_epoch; }
} // namespace sys

using sys::EpochObservation;
using sys::EpochObservationClock;
using sys::EpochSource;
unsigned cases, failures;
void check(const char* name, bool value)
{
    ++cases;
    failures += !value;
    std::printf("{\"name\":\"%s\",\"compatible\":%u}\n", name, unsigned(value));
}

int main()
{
    constexpr uint32_t utc = 1794441600;
    constexpr uint64_t start = (uint64_t(1) << 32) - 500;
    {
        using Permits = chat::lxmf::runtime::AnnounceBootstrapPermits;
        Permits permits;
        check("loaded_identity_has_no_fresh_bootstrap", !permits.allows(0) && !permits.allows(1) && !permits.allows(2));
        permits.grant();
        check("new_identity_has_one_permit_per_aspect", permits.allows(0) && permits.allows(1) && permits.allows(2));
        permits.consume(1);
        check("consumption_is_per_aspect", permits.allows(0) && !permits.allows(1) && permits.allows(2) && !permits.allows(3));
        Permits copy(permits);
        check("identity_copy_does_not_grant_new_history", !copy.allows(0) && permits.allows(0));
        Permits moved(std::move(permits));
        check("identity_move_transfers_without_duplication", moved.allows(0) && moved.allows(2) && !permits.allows(0));
        moved = copy;
        check("identity_assignment_revokes_old_freshness", !moved.allows(0) && !moved.allows(2));
        using State = chat::ReticulumAnnounceState;
        check("readiness_starts_pending", permits.state(7) == State::Pending);
        permits.noteState(0, State::Ready);
        check("inactive_aspects_do_not_hide_ready_delivery", permits.state(1) == State::Ready && permits.state(7) == State::Pending);
        permits.noteState(2, State::WaitingForTime);
        check("waiting_aspect_is_visible", permits.state(5) == State::WaitingForTime);
        permits.noteState(1, State::StorageUnavailable);
        check("storage_failure_has_priority_over_waiting", permits.state(7) == State::StorageUnavailable);
        permits.noteState(2, State::NeedsRepair);
        check("invalid_history_has_priority", permits.state(7) == State::NeedsRepair);
        permits.noteState(1, State::Ready);
        permits.noteState(2, State::Ready);
        check("one_builder_recovers_shared_identity_readiness", permits.state(7) == State::Ready);
        check("no_active_aspects_is_pending", permits.state(0) == State::Pending);
        permits.grant();
        check("new_identity_clears_old_readiness", permits.state(7) == State::Pending && permits.allows(2));
    }
    {
        uint32_t epoch = 123;
        check("gnss_utc_is_timezone_independent", sys::gnss_epoch(2026, 11, 12, 0, 0, 0, 0, epoch) && epoch == utc);
        check("gnss_uses_measured_sample_age", sys::gnss_epoch(2026, 11, 12, 0, 0, 0, 5000, epoch) && epoch == utc + 5);
        check("gnss_stale_sample_is_rejected", !sys::gnss_epoch(2026, 11, 12, 0, 0, 0, 5001, epoch));
        check("gnss_bad_calendar_is_rejected", !sys::gnss_epoch(2100, 2, 29, 0, 0, 0, 0, epoch) &&
                                                   !sys::gnss_epoch(2026, 4, 31, 0, 0, 0, 0, epoch));
        check("gnss_leap_date_is_accepted", sys::gnss_epoch(2024, 2, 29, 23, 59, 59, 1000, epoch) && epoch == 1709251200);
        check("gnss_invalid_clock_is_rejected", !sys::gnss_epoch(2026, 11, 12, 24, 0, 0, 0, epoch) &&
                                                    !sys::gnss_epoch(2026, 11, 12, 0, 0, 60, 0, epoch));
    }
    {
        using Status = platform::ui::reticulum_announce_clock::NextStatus;
        chat::lxmf::runtime::AnnounceClockRetry retry;
        const uint32_t at = UINT32_MAX - 1000;
        check("new_clock_gate_is_due", retry.due(at, 0));
        retry.record(at, 2, Status::AwaitingTime);
        check("awaiting_gate_blocks_hot_loop_across_wrap", !retry.due(at + 1999, 2) && retry.due(at + 2000, 2));
        check("accepted_time_event_wakes_awaiting_gate", retry.due(at + 1, 4));
        retry.record(at, 4, Status::StorageUnavailable);
        check("time_events_do_not_spam_unavailable_store", !retry.due(at + 1, 6) && !retry.due(at + 29999, 1000) && retry.due(at + 30000, 1000));
        retry.record(at, 6, Status::Ready);
        check("ready_clock_does_not_gate_carrier", retry.due(at, 6));
        chat::lxmf::runtime::AnnouncePlan plan;
        plan.beginCycle();
        for (unsigned index = 0; index < 10; ++index) plan.defer(at + index * 2000, 1, 1, 0, true);
        check("deferred_plan_keeps_genuine_attempt_budget", plan.due(at + 20000, 1, 1, 0, 2000));
        plan.resumeClockDeferred();
        check("source_event_resumes_plan_immediately", plan.due(at + 18001, 1, 1, 0, 2000));
        plan.defer(at, 1, 1, 0, false);
        plan.resumeClockDeferred();
        check("source_event_does_not_bypass_storage_plan_delay", !plan.due(at + 29999, 1, 1, 0, 2000) && plan.due(at + 30000, 1, 1, 0, 2000));
        plan.record(at + 30000, 1, 1, 0, false);
        plan.record(at + 32000, 1, 1, 0, false);
        plan.record(at + 34000, 1, 1, 0, false);
        check("genuine_failure_budget_is_still_bounded", !plan.due(at + 36000, 1, 1, 0, 2000));
        check("reconnection_gets_its_own_plan_budget", plan.due(at + 36000, 1, 2, 0, 2000));
    }
    {
        EpochObservationClock clock;
        check("plausible_epoch_alone_has_no_provenance", !clock.current(utc, start));
    }
    for (auto source : {EpochSource::Network, EpochSource::Gnss, EpochSource::Manual, EpochSource::Host, EpochSource::OsSynchronized})
    {
        EpochObservationClock clock;
        EpochObservation value;
        check("explicit_source_observation", clock.observe(source, utc, utc, start) &&
                                                 clock.current(utc + 1, start + 1000, &value) && value.source == source && value.epoch_s == utc);
    }
    {
        EpochObservationClock clock;
        check("unknown_source_cannot_authorize", !clock.observe(EpochSource::None, utc, utc, start));
        check("invalid_source_cannot_authorize", !clock.observe(static_cast<EpochSource>(255), utc, utc, start));
        check("invalid_epoch_cannot_authorize", !clock.observe(EpochSource::Host, 1, 1, start));
        check("unapplied_clock_event_cannot_authorize", !clock.observe(EpochSource::Network, utc, utc - 60, start));
        check("setter_tick_tolerance_is_bounded", clock.observe(EpochSource::Manual, utc, utc + 2, start) &&
                                                      !clock.observe(EpochSource::Manual, utc, utc + 3, start));
        check("projection_tolerance_is_bounded", clock.current(utc + 3, start + 1000) &&
                                                     !clock.current(utc + 4, start + 1000));
        check("freshness_includes_documented_edge", clock.current(utc + 300, start + EpochObservationClock::kFreshnessMs));
        check("stale_observation_cannot_authorize", !clock.current(utc + 300, start + EpochObservationClock::kFreshnessMs + 1));
        check("wall_clock_rollback_invalidates_observation", !clock.current(utc - 60, start + 1000));
        check("wall_clock_jump_invalidates_observation", !clock.current(utc + 3600, start + 1000));
        check("monotonic_rollback_cannot_authorize", !clock.current(utc, start - 1));
        check("millis_wrap_does_not_age_fresh_event", clock.current(utc + 1, start + 1000));
        check("complete_32bit_cycle_cannot_revive_stale_event", !clock.current(utc, start + (uint64_t(1) << 32)));
        check("new_explicit_source_can_recover_after_correction", clock.observe(EpochSource::Host, utc + 60, utc + 60, start + 61000) &&
                                                                      clock.current(utc + 62, start + 63000));
    }
    {
        EpochObservationClock clock;
        check("projected_epoch_overflow_cannot_authorize", clock.observe(EpochSource::Manual, UINT32_MAX, UINT32_MAX, start) &&
                                                               !clock.current(UINT32_MAX, start + 1000));
    }
    {
        system_epoch = utc;
        check("actual_provider_value_alone_is_insufficient", !sys::has_fresh_epoch_observation(system_epoch));
        check("actual_provider_explicit_apply_is_observed", sys::observe_system_epoch(EpochSource::Manual, utc) &&
                                                                sys::has_fresh_epoch_observation(system_epoch));
        system_epoch += 3600;
        check("actual_provider_change_is_not_implicit_sync", !sys::has_fresh_epoch_observation(system_epoch));
        check("stale_caller_epoch_cannot_hide_provider_correction", !sys::has_fresh_epoch_observation(utc));
        check("failed_actual_application_does_not_publish", !sys::observe_system_epoch(EpochSource::Host, utc));
    }
    {
        system_epoch = utc;
        fake_kernel.time.tv_sec = utc;
        fake_kernel.maxerror = 2000000;
        check("kernel_reports_fresh_synchronized_time", platform::linux_runtime::observe_synchronized_epoch(utc));
        check("kernel_time_query_is_read_only", kernel_query_read_only);
        fake_kernel_result = -1;
        check("kernel_query_failure_is_not_provenance", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel_result = TIME_ERROR;
        check("kernel_error_is_not_provenance", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel_result = TIME_OK;
        fake_kernel.status = STA_UNSYNC;
        check("kernel_unsynchronized_status_is_rejected", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel.status = STA_CLOCKERR;
        check("kernel_clock_error_is_rejected", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel.status = 0;
        fake_kernel.maxerror = 2000001;
        check("kernel_uncertainty_above_tolerance_is_rejected", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel.maxerror = -1;
        check("kernel_negative_uncertainty_is_rejected", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel.maxerror = 0;
        fake_kernel.time.tv_sec = utc + 3;
        check("kernel_time_must_match_provider", !platform::linux_runtime::observe_synchronized_epoch(utc));
        fake_kernel.time.tv_sec = utc;
        system_epoch = utc - 60;
        check("kernel_event_must_match_actual_provider", !platform::linux_runtime::observe_synchronized_epoch(utc));
    }
    {
        EpochObservationClock clock;
        constexpr uint64_t observation_a = uint64_t(1) << 32;
        constexpr uint64_t observation_b = observation_a + 60000;
        assert(clock.observe(EpochSource::Network, utc, utc, observation_a));
        std::atomic<bool> ready{false}, valid{true};
        auto writer = [&](EpochSource source, uint32_t epoch, uint64_t when)
        {
            while (!ready.load())
            {
            }
            for (unsigned index = 0; index < 50000; ++index) (void)clock.observe(source, epoch, epoch, when);
        };
        std::thread a(writer, EpochSource::Network, utc, observation_a);
        std::thread b(writer, EpochSource::Host, utc + 60, observation_b);
        ready.store(true);
        for (unsigned index = 0; index < 100000; ++index)
        {
            EpochObservation value;
            if (clock.current(utc + 62, observation_b + 2000, &value))
            {
                const bool complete_a = value.source == EpochSource::Network && value.epoch_s == utc && value.observed_ms == observation_a;
                const bool complete_b = value.source == EpochSource::Host && value.epoch_s == utc + 60 && value.observed_ms == observation_b;
                if (!complete_a && !complete_b) valid.store(false);
            }
        }
        a.join();
        b.join();
        check("concurrent_sources_do_not_publish_mixed_provenance", valid.load());
    }
    std::printf("TOTAL %u FAILURES %u\n", cases, failures);
    return failures ? 1 : 0;
}
