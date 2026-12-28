#include "platform/linux/aprs_runtime.h"
#include "aprs_runtime/conversation_projection.h"
#include "platform/linux/aprs_file_store.h"
#include "platform/linux/bluez_radio_central.h"
#include "platform/linux/detail/aprs_model_projection.h"
#include "platform/linux/detail/aprs_notification_capture.h"
#include "platform/linux/detail/aprs_reconnect_policy.h"
#include "platform/linux/detail/aprs_sleep_monitor.h"
#include "radio_uvk10pro/k10_adapter.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <random>
#include <thread>
#if defined(__linux__)
#include <sys/timex.h>
#endif

namespace platform::linux_runtime
{
using namespace radio_link;
namespace
{
class Clock final : public IRadioClock
{
  public:
    std::uint32_t monotonicMs() const override
    {
        return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    AcceptedTime acceptedUtc() const override
    {
#if defined(__linux__)
        timex state{};
        if (::adjtimex(&state) < 0 || (state.status & STA_UNSYNC)) return {};
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        if (seconds >= 1577836800 && seconds <= UINT32_MAX) return {true, static_cast<std::uint64_t>(seconds)};
#endif
        return {};
    }
};
std::uint64_t randomId()
{
    std::random_device random;
    return (std::uint64_t(random()) << 32) ^ random() ^ 1;
}
using detail::Capture;
bool sameAddress(const communication::Address& a, const communication::Address& b)
{
    if (a.protocol != b.protocol || a.value.index() != b.value.index()) return false;
    if (const auto* x = std::get_if<communication::AprsStationId>(&a.value))
    {
        const auto& y = std::get<communication::AprsStationId>(b.value);
        return x->ssid == y.ssid && x->callsign.size == y.callsign.size && std::equal(x->callsign.bytes.begin(), x->callsign.bytes.begin() + x->callsign.size, y.callsign.bytes.begin());
    }
    if (const auto* x = std::get_if<communication::AprsGroupAddress>(&a.value))
    {
        const auto& y = std::get<communication::AprsGroupAddress>(b.value);
        return x->addressee.size == y.addressee.size && std::equal(x->addressee.bytes.begin(), x->addressee.bytes.begin() + x->addressee.size, y.addressee.bytes.begin());
    }
    return false;
}
template <class T>
Error copyPage(const std::vector<T>& rows, aprs::PageRequest page, T* out, std::size_t capacity, aprs::PageResult& result, std::uint64_t revision)
{
    result = {};
    if (capacity && !out) return Error::InvalidInput;
    const auto first = std::min<std::size_t>(page.offset, rows.size());
    result.total = static_cast<std::uint32_t>(rows.size());
    result.revision = revision;
    result.written = std::min({std::size_t(page.limit), capacity, rows.size() - first});
    if (result.written) std::copy_n(rows.data() + first, result.written, out);
    result.has_more = first + result.written < rows.size();
    return Error::None;
}
} // namespace
struct LinuxAprsRuntime::Impl
{
    std::string directory;
    const std::array<std::uint8_t, 16> reset_token;
    const std::uint64_t boot = randomId();
    Clock clock;
    AprsFileStore store;
    BluezRadioCentral ble;
    Capture capture;
    k10::Adapter adapter;
    aprs::runtime::Service service;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    bool quitting = false, initialized = false, bluez_ready = false, bluez_attempted = false;
    bool scan_active = false;
    RequestId scan_operation = 0;
    DiscoverySnapshot discovery;
    std::uint8_t suspension_mask = 0; // Protected by mutex; producers never queue.
    bool suspension_applied = false, resume_selected = false, resume_pending = false;
    bool manually_disconnected = false;
    detail::ReconnectPolicy reconnect;
    Error scan_error = Error::None;
    enum class Completion : std::uint8_t
    {
        Event,
        Message,
        Read
    };
    struct Command
    {
        std::function<void()> apply;
        Completion completion = Completion::Event;
        RequestId ticket = 0;
    };
    std::array<Command, 32> commands{};
    std::size_t command_head = 0, command_count = 0;
    struct ReadResult
    {
        RequestId request = 0;
        Error error = Error::None;
    };
    // An abandoned page must not pin the worker. Retain the last queue-depth
    // completions of each kind. Generic events and RF progress never evict them.
    template <typename Result>
    struct Completions
    {
        std::array<Result, 32> slots{};
        std::size_t next = 0;
        void put(const Result& result)
        {
            // Reuse consumed slots before expiring an abandoned page. A
            // single outstanding ticket survives any number of other reads.
            for (std::size_t i = 0; i < slots.size(); ++i)
            {
                const auto index = (next + i) % slots.size();
                if (slots[index].request) continue;
                slots[index] = result;
                next = (index + 1) % slots.size();
                return;
            }
            slots[next] = result;
            next = (next + 1) % slots.size();
        }
        bool take(RequestId ticket, Result& result)
        {
            if (!ticket) return false;
            for (auto& slot : slots)
                if (slot.request == ticket)
                {
                    result = slot;
                    slot = {};
                    return true;
                }
            return false;
        }
    };
    Completions<aprs::MessageStateChanged> message_results;
    Completions<ReadResult> read_results;
    // Only the worker writes these two until the corresponding model publish.
    aprs::MessageStateChanged message_result;
    ReadResult read_result;
    void completeLocked()
    {
        if (message_result.request)
        {
            message_results.put(message_result);
            message_result = {};
        }
        if (read_result.request)
        {
            read_results.put(read_result);
            read_result = {};
        }
    }
    aprs::Snapshot status;
    radio_link::Snapshot radio;
    aprs::Settings settings;
    RadioLinkSettings radio_settings;
    std::uint64_t settings_revision = 0, radio_revision = 0, model_revision = 0, next_session = 0;
    std::vector<aprs::MessageView> messages;
    mutable std::unique_ptr<aprs::runtime::ConversationIndex> conversation_index;
    AprsNotificationQueue notifications;
    std::vector<communication::ContactView> contacts;
    std::vector<communication::PositionView> positions;
    std::vector<PeerObservation> peers;
    static constexpr std::size_t kEventCapacity = 64;
    std::array<aprs::Event, kEventCapacity> events{};
    // Public progress is lossy. The journal and ticket slots own the results.
    // Keep a separate reservation for settings, contact and beacon responses.
    std::bitset<kEventCapacity> progress_slots{};
    std::size_t event_head = 0, event_count = 0;
    detail::ModelProjection model_workspace;
    aprs::Settings config_workspace;
    bool model_published = false, settings_published = false;
#if defined(TRAIL_MATE_APRS_RUNTIME_TESTING)
    LinuxAprsRuntime::ProjectionStats projection_stats;
#endif
    explicit Impl(std::string path, std::array<std::uint8_t, 16> token) : directory(std::move(path)), reset_token(token), store(directory), capture((std::filesystem::path(directory) / ("notifications-" + std::to_string(boot) + ".jsonl")).string()), adapter(ble, clock, boot, static_cast<std::uint32_t>(boot), &capture), service(adapter, clock, store, store)
    {
        radio.phase = Phase::Disabled;
        radio.error = Error::None;
        service.setIncomingObserver([](void* context, const aprs::MessageView& message, const aprs::Settings& config,
                                       const communication::ContactView* people, std::size_t count)
                                    {
                                        auto& owner = *static_cast<Impl*>(context);
                                        std::lock_guard<std::mutex> lock(owner.mutex);
                                        owner.notifications.observe(message, config, people, count); },
                                    this);
    }
    SubmitResult enqueue(std::function<void()> command, bool needs_radio = false,
                         Completion completion = Completion::Event, RequestId ticket = 0)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!thread.joinable() || quitting) return {Admission::Rejected, Error::BackendUnavailable};
        if (needs_radio && suspension_mask) return {Admission::Rejected, Error::Busy};
        // Reserve half the event ring for asynchronous radio/job progress while
        // the UI is suspended. Accepted commands must retain their completions.
        if (completion != Completion::Event && !ticket) return {Admission::Rejected, Error::InvalidInput};
        if (command_count == commands.size() ||
            (completion == Completion::Event && event_count - progress_slots.count() + command_count >= events.size() / 2))
            return {Admission::Rejected, Error::NoCapacity};
        commands[(command_head + command_count) % commands.size()] = {std::move(command), completion, ticket};
        ++command_count;
        wake.notify_one();
        return {Admission::Accepted, Error::None};
    }
    void event(const aprs::Event& e, bool beacon_response = false)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (const auto* report = std::get_if<aprs::ReportReceived>(&e.value))
        {
            std::uint64_t revision = 0;
            service.settings(config_workspace, revision);
            aprs::PageResult result;
            const auto error = detail::readProjectionContacts(service, model_workspace.contacts, result);
            if (error == Error::None)
                notifications.observeReport(*report, config_workspace, model_workspace.contacts.data(), result.written);
            else status.error = error;
            return;
        }
        for (std::size_t i = 0; i < event_count; ++i)
        {
            auto& queued = events[(event_head + i) % events.size()];
            if (std::holds_alternative<aprs::ReadModelChanged>(e.value) &&
                std::holds_alternative<aprs::ReadModelChanged>(queued.value))
            {
                queued = e;
                return;
            }
            const auto* incoming = std::get_if<aprs::MessageStateChanged>(&e.value);
            const auto* previous = std::get_if<aprs::MessageStateChanged>(&queued.value);
            if (incoming && previous && incoming->local_id && incoming->local_id == previous->local_id && incoming->request == previous->request)
            {
                queued = e;
                return;
            }
        }
        const bool progress = !beacon_response && (std::holds_alternative<aprs::MessageStateChanged>(e.value) ||
                                                   std::holds_alternative<aprs::ReadModelChanged>(e.value));
        if ((progress && progress_slots.count() >= events.size() / 2) || event_count == events.size())
        {
            // Discard the oldest advisory update only. Keep FIFO ordering of
            // accepted command results, even when no page polls progress.
            std::size_t offset = 0;
            while (offset < event_count && !progress_slots[(event_head + offset) % events.size()]) ++offset;
            if (offset == event_count)
            {
                status.error = Error::NoCapacity;
                return;
            }
            for (; offset; --offset)
            {
                const auto dest = (event_head + offset) % events.size();
                const auto source = (event_head + offset - 1) % events.size();
                events[dest] = events[source];
                progress_slots[dest] = progress_slots[source];
            }
            progress_slots.reset(event_head);
            event_head = (event_head + 1) % events.size();
            --event_count;
        }
        const auto tail = (event_head + event_count) % events.size();
        events[tail] = e;
        progress_slots[tail] = progress;
        ++event_count;
    }
    bool backend()
    {
        bluez_attempted = true;
        bluez_ready = ble.initialize();
        if (!bluez_ready)
        {
            std::lock_guard<std::mutex> lock(mutex);
            radio.phase = Phase::Unavailable;
            radio.error = Error::BackendUnavailable;
        }
        return bluez_ready;
    }
    bool suspensionRequested() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return suspension_mask != 0;
    }
    void finishDiscovery(RequestId operation, Error error)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (discovery.operation == operation && !discovery.complete)
        {
            discovery.active = false;
            discovery.complete = true;
            discovery.error = error;
        }
    }
    void applySuspension()
    {
        const bool blocked = suspensionRequested();
        if (blocked && !suspension_applied)
        {
            radio_link::Snapshot current;
            adapter.snapshot(current);
            resume_selected = resume_pending || (current.phase >= Phase::Connecting && current.phase <= Phase::Receiving);
            resume_pending = false;
            if (scan_active)
            {
                ble.stopScan(scan_operation);
                finishDiscovery(scan_operation, Error::Busy);
            }
            scan_active = false;
            adapter.setTransmitPermission(false);
            if (current.session) adapter.stop(current.session, StopReason::ResourcePreemption);
        }
        else if (!blocked && suspension_applied)
        {
            resume_pending = resume_selected && !manually_disconnected;
            resume_selected = false;
        }
        suspension_applied = blocked;
    }
    void beginConnect()
    {
        RadioLinkSettings selected;
        {
            std::lock_guard<std::mutex> lock(mutex);
            selected = radio_settings;
            if (suspension_mask) return;
        }
        if (!selected.enabled || !selected.peer.selected || !backend()) return;
        if (suspensionRequested()) return;
        // A successful backend retry supersedes discovery interrupted by a
        // previous daemon owner. Do not keep its error over a healthy link.
        if (!scan_active) scan_error = Error::None;
        adapter.start(selected.peer, ++next_session);
    }
    void publish()
    {
        aprs::Snapshot status_value;
        radio_link::Snapshot link;
        std::uint64_t revision = 0;
        service.snapshot(status_value);
        adapter.snapshot(link);
        link.capture_drops = static_cast<std::uint32_t>(std::min<std::uint64_t>(UINT32_MAX, std::uint64_t(link.capture_drops) + capture.lost()));
        const bool config_changed = !settings_published || status_value.settings_revision != settings_revision;
        if (config_changed) service.settings(config_workspace, revision);
        auto& config = config_workspace;
        aprs::PageResult c;
        auto model_error = service.contacts({0, 0}, nullptr, 0, c);
        const bool model_changed = !model_published || c.revision != model_revision;
        if (model_changed && model_error == Error::None)
            model_error = model_workspace.read(service, store);
        if (model_error != Error::None) status_value.error = model_error;
        adapter.setTransmitPermission(config.enabled && config.radio_tx_permitted && !suspensionRequested());
        std::lock_guard<std::mutex> lock(mutex);
        status = status_value;
        radio = link;
        if (bluez_attempted && !bluez_ready)
        {
            radio.phase = Phase::Unavailable;
            radio.error = Error::BackendUnavailable;
        }
        radio.capture_drops = link.capture_drops;
        if (scan_active) radio.phase = Phase::Scanning;
        if (scan_error != Error::None) radio.error = scan_error;
        if (suspension_mask && initialized)
        {
            const bool quiet = link.phase == Phase::Disabled || link.phase == Phase::Idle ||
                               link.phase == Phase::Unavailable || link.phase == Phase::Fault;
            radio.phase = quiet ? Phase::Suspended : Phase::Stopping;
            radio.error = Error::None;
            radio.tx_permitted = false;
            status.radio_ready = status.tx_permitted = false;
            status.beacon.state = aprs::BeaconState::Suspended;
            status.beacon.remaining_ms = 0;
        }
        if (config_changed)
        {
            settings = config;
            settings_revision = revision;
            settings_published = true;
        }
        if (model_changed && model_error == Error::None)
        {
            model_workspace.publishTo(messages, contacts, positions);
            model_revision = model_workspace.revision;
            model_published = true;
        }
        // A local commit result and its new projection become visible under
        // the same lock. A failed projection remains eligible for a later read.
        completeLocked();
#if defined(TRAIL_MATE_APRS_RUNTIME_TESTING)
        ++projection_stats.ticks;
        if (config_changed) ++projection_stats.settings;
        if (model_changed && model_error == Error::None) ++projection_stats.models;
        projection_stats.staging_bytes = model_workspace.capacityBytes();
        projection_stats.published_bytes = messages.capacity() * sizeof(aprs::MessageView) + contacts.capacity() * sizeof(communication::ContactView) +
                                           positions.capacity() * sizeof(communication::PositionView);
#endif
    }
    void run()
    {
        detail::AprsSleepMonitor sleep;
        auto update_sleep = [&]
        {
            sleep.poll();
            std::lock_guard<std::mutex> lock(mutex);
            // Native logind owns a separate internal hold, so wake cannot
            // release a public SystemSleep/maintenance/realtime lease.
            constexpr std::uint8_t logind_hold = 1u << 3;
            if (sleep.preparing()) suspension_mask |= logind_hold;
            else suspension_mask &= static_cast<std::uint8_t>(~logind_hold);
        };
        update_sleep();
        const auto opened = store.initialize();
        const auto reset = opened == Error::None ? store.applyFactoryReset(reset_token) : opened;
        const auto loaded = reset == Error::None ? service.initialize() : reset;
        if (loaded != Error::None)
        {
            std::lock_guard<std::mutex> lock(mutex);
            status.error = loaded;
            radio.error = loaded;
            radio.phase = Phase::Fault;
        }
        else
        {
            RadioLinkSettings selected;
            std::uint64_t revision = 0;
            const auto radio_loaded = store.load(selected, revision);
            {
                std::lock_guard<std::mutex> lock(mutex);
                initialized = radio_loaded == Error::None;
                radio_settings = selected;
                radio_revision = revision;
            }
            publish();
            reconnect.configure(selected.enabled && selected.peer.selected && selected.reconnect_selected_peer);
            if (selected.enabled && selected.reconnect_selected_peer) beginConnect();
        }
        while (true)
        {
            std::function<void()> command;
            {
                std::unique_lock<std::mutex> lock(mutex);
                if (quitting) break;
                if (command_count)
                {
                    command = std::move(commands[command_head].apply);
                    command_head = (command_head + 1) % commands.size();
                    --command_count;
                }
                else wake.wait_for(lock, std::chrono::milliseconds(20));
            }
            update_sleep();
            if (initialized) applySuspension();
            if (command) command();
            if (!initialized)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    completeLocked();
                }
                sleep.complete(true);
                continue;
            }
            BleEventView ble_event;
            for (unsigned budget = 0; budget < 32 && ble.pollEvent(ble_event); ++budget)
            {
                if (ble_event.session == UINT64_MAX)
                {
                    if (ble_event.operation != scan_operation) continue;
                    if (ble_event.kind == BleEventKind::ScanComplete)
                    {
                        scan_active = false;
                        finishDiscovery(ble_event.operation, Error::None);
                    }
                    else if (ble_event.kind == BleEventKind::Failed)
                    {
                        scan_active = false;
                        scan_error = ble_event.error;
                        finishDiscovery(ble_event.operation, ble_event.error);
                    }
                }
                else adapter.onBleEvent(ble_event);
            }
            adapter.tick(clock.monotonicMs(), 0);
            radio_link::Snapshot connection;
            adapter.snapshot(connection);
            if (bluez_attempted && !bluez_ready)
            {
                connection.phase = Phase::Unavailable;
                connection.error = Error::BackendUnavailable;
            }
            if (suspension_applied) connection.phase = Phase::Suspended;
            if (!suspension_applied && resume_pending && connection.phase != Phase::Stopping)
            {
                resume_pending = false;
                if (!manually_disconnected) beginConnect();
            }
            else if (reconnect.due(clock.monotonicMs(), connection.phase, connection.error)) beginConnect();
            service.tick(32);
            capture.drain();
            PeerObservation peer;
            while (ble.pollPeer(peer))
            {
                const char* id = "radio.uvk10pro";
                peer.peer.adapter_id.size = 14;
                std::copy_n(id, 14, peer.peer.adapter_id.bytes.data());
                std::lock_guard<std::mutex> lock(mutex);
                auto found = std::find_if(peers.begin(), peers.end(), [&](const auto& value)
                                          { return value.peer.address == peer.peer.address && value.peer.address_type == peer.peer.address_type; });
                if (found != peers.end()) *found = peer;
                else if (peers.size() < 32) peers.push_back(peer);
            }
            aprs::Event e;
            while (service.pollEvent(e)) event(e);
            publish();
            bool quiescent = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                quiescent = radio.phase == Phase::Suspended;
            }
            sleep.complete(quiescent);
        }
        radio_link::Snapshot last;
        adapter.snapshot(last);
        if (last.session) adapter.stop(last.session, StopReason::Shutdown);
        capture.finish();
        if (initialized) publish();
    }
};
LinuxAprsRuntime::LinuxAprsRuntime(std::string directory, std::array<std::uint8_t, 16> reset_token) : impl_(std::make_unique<Impl>(std::move(directory), reset_token)) {}
LinuxAprsRuntime::~LinuxAprsRuntime() { stop(); }
#if defined(TRAIL_MATE_APRS_RUNTIME_TESTING)
LinuxAprsRuntime::ProjectionStats LinuxAprsRuntime::projectionStats() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->projection_stats;
}
#endif
void LinuxAprsRuntime::start()
{
    auto& p = *impl_;
    std::lock_guard<std::mutex> lock(p.mutex);
    if (p.thread.joinable()) return;
    p.initialized = false;
    p.quitting = false;
    p.thread = std::thread([&p]
                           { p.run(); });
}
void LinuxAprsRuntime::stop()
{
    auto& p = *impl_;
    {
        std::lock_guard<std::mutex> lock(p.mutex);
        p.quitting = true;
        p.wake.notify_one();
    }
    if (p.thread.joinable()) p.thread.join();
    // Do not execute a previously queued send on a subsequent start.
    std::lock_guard<std::mutex> lock(p.mutex);
    while (p.command_count)
    {
        auto& command = p.commands[p.command_head];
        if (command.completion == Impl::Completion::Message)
            p.message_results.put({command.ticket, 0, aprs::MessageState::Failed, Error::BackendUnavailable});
        else if (command.completion == Impl::Completion::Read)
            p.read_results.put({command.ticket, Error::BackendUnavailable});
        command = {};
        p.command_head = (p.command_head + 1) % p.commands.size();
        --p.command_count;
    }
}
Error LinuxAprsRuntime::setSuspended(AprsSuspendSource source, bool suspended)
{
    const auto index = static_cast<unsigned>(source);
    if (index > static_cast<unsigned>(AprsSuspendSource::SystemSleep)) return Error::InvalidInput;
    auto& p = *impl_;
    std::lock_guard<std::mutex> lock(p.mutex);
    const auto bit = static_cast<std::uint8_t>(1u << index);
    if (suspended) p.suspension_mask |= bit;
    else p.suspension_mask &= static_cast<std::uint8_t>(~bit);
    p.wake.notify_one();
    return Error::None;
}
void LinuxAprsRuntime::snapshot(aprs::Snapshot& out) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    out = impl_->status;
}
void LinuxAprsRuntime::snapshotRadio(radio_link::Snapshot& out) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    out = impl_->radio;
}
void LinuxAprsRuntime::radioSettings(RadioLinkSettings& out, std::uint64_t& revision) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    out = impl_->radio_settings;
    revision = impl_->radio_revision;
}
Error LinuxAprsRuntime::settings(aprs::Settings& out, std::uint64_t& revision) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    out = impl_->settings;
    revision = impl_->settings_revision;
    return Error::None;
}
SubmitResult LinuxAprsRuntime::replaceRadioSettings(RequestId request, std::uint64_t expected, const RadioLinkSettings& candidate)
{
    if (!request || candidate.schema_version != 1 || candidate.peer.address_type > 1 || candidate.peer.adapter_id.size > 48) return {Admission::Rejected, Error::InvalidInput};
    return impl_->enqueue([this, request, expected, candidate]
                          {
                              auto& p = *impl_;
                              std::uint64_t revision = 0;
                              const auto error = p.store.compareExchange(expected, candidate, revision);
                              if (error == Error::None)
                              {
                                  // Retry policy changes apply to future connections. Interrupting
                                  // this session would also lose the result of an in-flight write.
                                  const auto& old = p.radio_settings.peer;
                                  const auto& next = candidate.peer;
                                  const bool keep_link = p.radio_settings.enabled && candidate.enabled &&
                                      old.selected && next.selected && old.address == next.address &&
                                      old.address_type == next.address_type && old.adapter_id.size == next.adapter_id.size &&
                                      std::equal(next.adapter_id.bytes.begin(), next.adapter_id.bytes.begin() + next.adapter_id.size,
                                                 old.adapter_id.bytes.begin());
                                  if (!keep_link)
                                  {
                                      radio_link::Snapshot current;
                                      p.adapter.snapshot(current);
                                      if (current.session) p.adapter.stop(current.session, StopReason::Disabled);
                                  }
                                  p.reconnect.configure(candidate.enabled && candidate.peer.selected && candidate.reconnect_selected_peer);
                                  p.manually_disconnected = false;
                                  std::lock_guard<std::mutex> lock(p.mutex);
                                  p.radio_settings = candidate;
                                  p.radio_revision = revision;
                              }
                              p.event({aprs::SettingsCommitted{request, revision, error}}); });
}
SubmitResult LinuxAprsRuntime::scan(RequestId request, std::uint32_t duration)
{
    if (!request) return {Admission::Rejected, Error::InvalidInput};
    return impl_->enqueue([this, request, duration]
                          {
        auto& p = *impl_;
        {
            std::lock_guard<std::mutex> lock(p.mutex);
            p.discovery = {request, true, false, Error::None};
        }
        if (p.scan_active || p.suspensionRequested())
        {
            p.finishDiscovery(request, Error::Busy);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(p.mutex);
            p.peers.clear();
        }
        if (!p.backend())
        {
            p.finishDiscovery(request, Error::BackendUnavailable);
            return;
        }
        if (p.suspensionRequested())
        {
            p.finishDiscovery(request, Error::Busy);
            return;
        }
        const auto result = p.ble.requestScan(request, duration);
        p.scan_operation = request;
        p.scan_active = result.admission != Admission::Rejected;
        p.scan_error = result.error;
        if (!p.scan_active) p.finishDiscovery(request, result.error); },
                          true);
}
void LinuxAprsRuntime::snapshotDiscovery(DiscoverySnapshot& out) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    out = impl_->discovery;
}
std::vector<PeerObservation> LinuxAprsRuntime::peers() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->peers;
}
SubmitResult LinuxAprsRuntime::connect(RequestId request)
{
    if (!request) return {Admission::Rejected, Error::InvalidInput};
    return impl_->enqueue([this]
                          { if(impl_->suspensionRequested())return;impl_->manually_disconnected=false;impl_->reconnect.connecting(); impl_->beginConnect(); },
                          true);
}
SubmitResult LinuxAprsRuntime::disconnect(RequestId request)
{
    if (!request) return {Admission::Rejected, Error::InvalidInput};
    return impl_->enqueue([this]
                          {impl_->manually_disconnected=true;impl_->resume_pending=false;impl_->reconnect.manualDisconnect();radio_link::Snapshot state;impl_->adapter.snapshot(state);impl_->adapter.stop(state.session,StopReason::User); });
}
std::string LinuxAprsRuntime::diagnosticPath() const { return impl_->capture.path; }
bool LinuxAprsRuntime::pollNotification(AprsNotification& out)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->notifications.poll(out);
}
std::uint64_t LinuxAprsRuntime::notificationDrops() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->notifications.dropped();
}
void LinuxAprsRuntime::observeLocalFix(const communication::PositionView& fix)
{
    impl_->enqueue([this, fix]
                   { impl_->service.observeLocalFix(fix); });
}
void LinuxAprsRuntime::observeLocalFix(const ::aprs::runtime::LocalFix& input)
{
    auto fix = input;
    fix.position.source.observed_at_ms = impl_->clock.monotonicMs() - input.sample_age_ms;
    if (input.sample_age_ms >= 0x80000000) fix.position.valid = false;
    impl_->enqueue([this, fix]
                   { impl_->service.observeLocalFix(fix); });
}
Error LinuxAprsRuntime::validateSettings(const aprs::Settings& value, aprs::SettingsIssue& issue) const { return impl_->service.validateSettings(value, issue); }
SubmitResult LinuxAprsRuntime::requestSettingsReplace(RequestId request, std::uint64_t revision, const aprs::Settings& value)
{
    aprs::SettingsIssue issue;
    const auto error = validateSettings(value, issue);
    if (error != Error::None || !request) return {Admission::Rejected, error == Error::None ? Error::InvalidInput : error};
    return impl_->enqueue([this, request, revision, value]
                          { const auto result=impl_->service.requestSettingsReplace(request, revision, value);if(result.admission==Admission::Rejected)impl_->event({aprs::SettingsCommitted{request,0,result.error}}); });
}
SubmitResult LinuxAprsRuntime::requestMessage(const aprs::MessageRequest& request)
{
    return impl_->enqueue([this, request]
                          {
                              auto& p = *impl_;
                              aprs::LocalMessageId local = 0;
                              const auto result = !p.initialized ? SubmitResult{Admission::Rejected, Error::StorageUnavailable}
                                                : p.suspensionRequested() ? SubmitResult{Admission::Rejected, Error::Busy}
                                                                          : p.service.submitMessage(request, local);
                              p.message_result = {request.request, local, local ? aprs::MessageState::Queued : aprs::MessageState::Failed, result.error};
                              if (result.admission == Admission::Rejected) p.event({p.message_result}); },
                          true, Impl::Completion::Message, request.request);
}
bool LinuxAprsRuntime::takeMessageResult(RequestId request, aprs::MessageStateChanged& result)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->message_results.take(request, result);
}
SubmitResult LinuxAprsRuntime::requestContactUpdate(RequestId request, const communication::ContactView& contact)
{
    return impl_->enqueue([this, request, contact]
                          {const auto result=impl_->service.requestContactUpdate(request,contact);if(result.admission==Admission::Rejected)impl_->event({aprs::ContactCommitted{request,contact.address,result.error}}); });
}
SubmitResult LinuxAprsRuntime::requestMarkRead(RequestId request, const communication::ConversationKey& conversation, aprs::LocalMessageId through)
{
    return impl_->enqueue([this, request, conversation, through]
                          {
                              auto& p = *impl_;
                              const auto error = p.initialized ? p.service.requestMarkRead(request, conversation, through).error
                                                               : Error::StorageUnavailable;
                              p.read_result = {request, error}; },
                          false, Impl::Completion::Read, request);
}
bool LinuxAprsRuntime::takeReadResult(RequestId request, Error& error)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl::ReadResult result;
    if (!impl_->read_results.take(request, result)) return false;
    error = result.error;
    return true;
}
SubmitResult LinuxAprsRuntime::cancelMessage(RequestId request, aprs::LocalMessageId local)
{
    return impl_->enqueue([this, request, local]
                          { impl_->service.cancelMessage(request, local); });
}
SubmitResult LinuxAprsRuntime::requestBeacon(RequestId request)
{
    return impl_->enqueue([this, request]
                          {
                              const auto result = impl_->suspensionRequested() ? SubmitResult{Admission::Rejected, Error::Busy}
                                                                               : impl_->service.requestBeacon(request);
                              if (result.admission == Admission::Rejected)
                                  impl_->event({aprs::MessageStateChanged{request, 0, aprs::MessageState::Failed, result.error}}, true); },
                          true);
}
Error LinuxAprsRuntime::messages(const communication::ConversationKey& conversation, aprs::PageRequest page, aprs::MessageView* out, std::size_t capacity, aprs::PageResult& result) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    result = {};
    if (capacity && !out) return Error::InvalidInput;
    result.revision = impl_->model_revision;
    const auto limit = std::min<std::size_t>(page.limit, capacity);
    for (const auto& m : impl_->messages)
    {
        if (!sameAddress(m.conversation.local, conversation.local) || !sameAddress(m.conversation.peer, conversation.peer)) continue;
        if (result.total >= page.offset && result.written < limit) out[result.written++] = m;
        ++result.total;
    }
    result.has_more = std::min(page.offset, result.total) + result.written < result.total;
    return Error::None;
}
Error LinuxAprsRuntime::contacts(aprs::PageRequest page, communication::ContactView* out, std::size_t capacity, aprs::PageResult& result) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return copyPage(impl_->contacts, page, out, capacity, result, impl_->model_revision);
}
Error LinuxAprsRuntime::findContact(const communication::AprsStationId& station, communication::ContactView& out) const
{
    out = {};
    if (!station.callsign.size || station.callsign.size > station.callsign.bytes.size() || station.ssid > 15)
        return Error::InvalidInput;
    const communication::Address address{communication::Protocol::Aprs, station};
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (const auto& row : impl_->contacts)
        if (sameAddress(address, row.address))
        {
            out = row;
            break;
        }
    return Error::None;
}
Error LinuxAprsRuntime::conversations(aprs::PageRequest page, aprs::ConversationView* out, std::size_t capacity, aprs::PageResult& result) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return aprs::runtime::pageConversations(impl_->messages, impl_->model_revision, page, out, capacity, result, impl_->conversation_index);
}
Error LinuxAprsRuntime::stations(aprs::PageRequest page, communication::PositionView* out, std::size_t capacity, aprs::PageResult& result) const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return copyPage(impl_->positions, page, out, capacity, result, impl_->model_revision);
}
bool LinuxAprsRuntime::pollEvent(aprs::Event& out)
{
    auto& p = *impl_;
    std::lock_guard<std::mutex> lock(p.mutex);
    if (!p.event_count) return false;
    out = p.events[p.event_head];
    p.progress_slots.reset(p.event_head);
    p.event_head = (p.event_head + 1) % p.events.size();
    --p.event_count;
    return true;
}
} // namespace platform::linux_runtime
