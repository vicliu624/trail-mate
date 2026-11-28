// Include the exact production implementation to expose its private aligned
// control-state size; no runtime body is duplicated or replaced by the fixture.
#include CALL_RUNTIME_IMPLEMENTATION
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace call = platform::ui::reticulum_call;
namespace
{
std::atomic<unsigned> checks{0};
#define CHECK(value)                                                  \
    do                                                                \
    {                                                                 \
        if (!(value))                                                 \
        {                                                             \
            std::fprintf(stderr, "check failed line %d\n", __LINE__); \
            std::abort();                                             \
        }                                                             \
        ++checks;                                                     \
    } while (false)
std::atomic<uint32_t> ticks{100};
struct Harness
{
    std::mutex gate;
    std::condition_variable changed;
    bool entered = false, released = false, block = false, result = true;
    bool cancel_on_volume = false, reenter_on_end = false;
    call::PreparationToken cancellation;
    call::Peer next;
    std::atomic<unsigned> exclusive{0}, end{0}, alternate_end{0}, start{0}, wake{0}, sleep{0}, enable{0}, activity{0};
} h;

call::Peer peer(uint8_t seed, bool real = false)
{
    call::Peer value;
    for (size_t i = 0; i < 16; ++i)
    {
        value.destination_hash[i] = uint8_t(seed + 17 + i);
        value.identity_hash[i] = uint8_t(seed + 51 + i);
        if (real) value.link_id[i] = uint8_t(seed + 1 + i);
    }
    value.display_name = "Prepared call peer";
    return value;
}
bool empty(const uint8_t* value)
{
    uint8_t combined = 0;
    for (size_t i = 0; i < 16; ++i) combined |= value[i];
    return combined == 0;
}
bool exclusive(const uint8_t* id)
{
    CHECK(!empty(id));
    ++h.exclusive;
    std::unique_lock<std::mutex> lock(h.gate);
    if (h.block)
    {
        h.entered = true;
        h.changed.notify_all();
        h.changed.wait(lock, []
                       { return h.released; });
    }
    return h.result;
}
void end(const uint8_t* id)
{
    CHECK(!empty(id));
    ++h.end;
    if (h.reenter_on_end)
    {
        CHECK(!call::begin_preparing(h.next));
        CHECK(!call::try_begin_configuration_change());
    }
}
void volume(uint8_t)
{
    if (h.cancel_on_volume)
    {
        CHECK(call::cancel_preparing(h.cancellation));
        CHECK(!call::begin_preparing(h.next));
        CHECK(!call::try_begin_configuration_change());
    }
}
void hooks()
{
    call::RealtimeHooks realtime;
    realtime.begin_exclusive = exclusive;
    realtime.end = end;
    call::set_realtime_hooks(realtime);
    call::MediaHooks media;
    media.is_supported = []
    { return true; };
    media.start = []
    { ++h.start; return true; };
    media.stop = [] {};
    media.set_speaker_volume = volume;
    call::set_media_hooks(media);
}
void reset()
{
    h.block = h.cancel_on_volume = h.reenter_on_end = false;
    h.result = true;
    h.entered = h.released = false;
    call::hangup();
    auto snapshot = call::snapshot();
    if (!empty(snapshot.link_id)) call::notify_link_closed(snapshot.link_id);
    call::end_configuration_change();
    call::service_ui_runtime();
    hooks();
}
void intent()
{
    reset();
    const auto p = peer(1);
    CHECK(!call::begin_preparing({}));
    CHECK(!call::begin_preparing(peer(1, true)));
    auto incoming = p;
    incoming.incoming = true;
    CHECK(!call::begin_preparing(incoming));
    const auto prior_wake = h.wake.load(), prior_hooks = h.exclusive.load();
    const auto token = call::begin_preparing(p);
    CHECK(token && call::preparation_current(token));
    auto s = call::snapshot();
    CHECK(s.preparing && s.state == call::State::Outgoing && empty(s.link_id));
    CHECK(!s.accepted && !s.link_active && !s.media_active && s.realtime_phase == call::RealtimePhase::Idle);
    CHECK(!call::media_should_run() && !call::resource_preempt_active() && !call::wifi_exclusive_active() && !call::modal_active());
    uint8_t link[16]{};
    CHECK(!call::current_link_id(link) && !call::consume_hangup_request(link));
    call::service_ui_runtime();
    CHECK(h.wake == prior_wake && h.exclusive == prior_hooks);
    ticks += 1000;
    CHECK(call::begin_preparing(p).value == token.value && call::snapshot().updated_ms == s.updated_ms);
    auto changed = p;
    changed.identity_hash[0] ^= 1;
    CHECK(!call::begin_preparing(changed));
    CHECK(!call::begin_preparing(peer(2)));
    CHECK(!call::begin_incoming(peer(2, true)) && !call::begin_outgoing(peer(2, true)));
    CHECK(!call::try_begin_configuration_change() && call::preparation_current(token));
    CHECK(call::cancel_preparing(token) && !call::preparation_current(token));
    CHECK(!call::consume_hangup_request(link) && call::snapshot().state == call::State::Ended);
    const auto next = call::begin_preparing(p);
    CHECK(next.value > token.value && !call::fail_preparing(token));
    call::hangup();
    CHECK(!call::preparation_current(next) && !call::snapshot().preparing && !call::consume_hangup_request(link));
    CHECK(call::try_begin_configuration_change());
    CHECK(!call::begin_preparing(p));
    call::end_configuration_change();
    const auto failed = call::begin_preparing(p);
    CHECK(call::fail_preparing(failed) && call::snapshot().failed_dial_revision != 0);
    const auto newer = call::begin_preparing(peer(3));
    CHECK(newer.value > failed.value && !call::fail_preparing(failed) && !call::cancel_preparing(failed));
    CHECK(!call::report_dial_failure(p) && call::preparation_current(newer));
    CHECK(call::cancel_preparing(newer));
}
void finalized()
{
    reset();
    const auto token = call::begin_preparing(peer(4));
    const auto real = peer(4, true);
    CHECK(!call::finalize_preparing(token, peer(4)));
    auto wrong = real;
    wrong.destination_hash[0] ^= 1;
    CHECK(!call::finalize_preparing(token, wrong) && call::preparation_current(token));
    wrong = real;
    wrong.identity_hash[0] ^= 1;
    CHECK(!call::finalize_preparing(token, wrong));
    wrong = real;
    wrong.wire_profile = call::WireProfile::MeshChatCallAudio;
    CHECK(!call::finalize_preparing(token, wrong));
    const auto wake = h.wake.load(), starts = h.start.load();
    CHECK(call::finalize_preparing(token, real) && !call::preparation_current(token));
    const auto s = call::snapshot();
    CHECK(!s.preparing && s.state == call::State::Outgoing && s.accepted && !s.media_active);
    CHECK(std::memcmp(s.link_id, real.link_id, 16) == 0 && s.realtime_phase == call::RealtimePhase::AcceptedStarting);
    CHECK(!call::fail_preparing(token) && !call::cancel_preparing(token) && !call::finalize_preparing(token, real));
    call::service_ui_runtime();
    CHECK(h.wake == wake + 1 && h.start == starts);
    call::mark_link_active(real.link_id);
    CHECK(call::prepare_media(real.link_id) && call::mark_call_active(real.link_id));
    CHECK(h.start == starts + 1 && call::state() == call::State::Active);
    call::hangup();
    uint8_t link[16]{};
    CHECK(call::consume_hangup_request(link) && std::memcmp(link, real.link_id, 16) == 0);
    CHECK(!call::begin_preparing(peer(5)));
    call::notify_link_closed(real.link_id);
    call::service_ui_runtime();
}
void denied_and_reentrant()
{
    reset();
    h.result = false;
    const auto denied = call::begin_preparing(peer(6));
    CHECK(!call::finalize_preparing(denied, peer(6, true)));
    CHECK(call::state() == call::State::Failed && !call::preparation_current(denied));
    CHECK(call::snapshot().failed_dial_revision != 0);
    reset();
    const auto token = call::begin_preparing(peer(7));
    h.cancellation = token;
    h.next = peer(8);
    h.cancel_on_volume = h.reenter_on_end = true;
    CHECK(!call::finalize_preparing(token, peer(7, true)));
    h.cancel_on_volume = h.reenter_on_end = false;
    const auto next = call::begin_preparing(h.next);
    CHECK(next && !call::fail_preparing(token) && call::preparation_current(next));
    CHECK(call::cancel_preparing(next));
}
void hook_race(bool result)
{
    reset();
    const auto token = call::begin_preparing(peer(9));
    const auto real = peer(9, true);
    h.next = peer(10);
    h.block = h.reenter_on_end = true;
    h.result = result;
    const auto ends = h.end.load(), alternate = h.alternate_end.load();
    bool finalized = true;
    std::thread worker([&]
                       { finalized = call::finalize_preparing(token, real); });
    {
        std::unique_lock<std::mutex> lock(h.gate);
        CHECK(h.changed.wait_for(lock, std::chrono::seconds(5), []
                                 { return h.entered; }));
    }
    CHECK(call::snapshot().preparing && empty(call::snapshot().link_id));
    CHECK(!call::begin_incoming(peer(10, true)) && !call::try_begin_configuration_change());
    CHECK(call::cancel_preparing(token) && !call::preparation_current(token));
    CHECK(!call::begin_preparing(h.next) && !call::begin_outgoing(peer(10, true)));
    CHECK(!call::try_begin_configuration_change() && !call::fail_preparing(token));
    call::RealtimeHooks replacement;
    replacement.end = [](const uint8_t*)
    { ++h.alternate_end; };
    call::set_realtime_hooks(replacement);
    {
        std::lock_guard<std::mutex> lock(h.gate);
        h.released = true;
    }
    h.changed.notify_all();
    worker.join();
    CHECK(!finalized && h.end == ends + unsigned(result) && h.alternate_end == alternate);
    CHECK(call::try_begin_configuration_change());
    call::end_configuration_change();
    h.block = h.reenter_on_end = false;
    hooks();
    const auto next = call::begin_preparing(h.next);
    CHECK(next && next.value > token.value && !call::fail_preparing(token));
    CHECK(call::preparation_current(next) && call::cancel_preparing(next));
}
} // namespace
namespace platform::ui::screen
{
void wake_for_modal() { ++h.wake; }
void disable_sleep() { ++h.sleep; }
void enable_sleep() { ++h.enable; }
void record_activity() { ++h.activity; }
} // namespace platform::ui::screen
int main()
{
    sys::set_millis_provider(+[]
                             { return ticks.load(); });
    intent();
    finalized();
    denied_and_reentrant();
    hook_race(false);
    hook_race(true);
    reset();
    sys::set_millis_provider(nullptr);
    std::printf("{\"checks\":%u,\"snapshot\":%zu,\"runtime\":%zu,\"token\":%zu,\"preparation\":%zu,\"link_offset\":%zu,\"preparing_offset\":%zu,\"updated_offset\":%zu}\n",
                checks.load(), sizeof(call::Snapshot), sizeof(call::RuntimeState), sizeof(call::PreparationToken),
                sizeof(call::CallPreparation), offsetof(call::Snapshot, link_id), offsetof(call::Snapshot, preparing), offsetof(call::Snapshot, updated_ms));
}
