#include "aprs_runtime/service.h"
#include "../../core_communication/include/communication/message.h"
#include "../../core_communication/include/communication/position.h"
#include "aprs_runtime/conversation_projection.h"
#include "retained_records.h"
#include "weave/beacon.hpp"
#include "weave/beacon_schedule.hpp"
#include "weave/protocol.hpp"
#include "weave/report.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace aprs::runtime
{
using radio_link::Admission;
using radio_link::Error;
using radio_link::SubmitResult;
namespace wp = weave::protocol;
namespace
{
bool localMeasurement(const communication::PositionView& fix)
{
    return fix.source.domain == communication::IngressDomain::Local &&
           fix.source.protocol == communication::Protocol::Unknown &&
           fix.entity_kind == communication::AprsEntityKind::Station &&
           fix.station.protocol == communication::Protocol::Unknown &&
           std::holds_alternative<std::monostate>(fix.station.value);
}

template <std::size_t N>
std::string_view view(const communication::Text<N>& t)
{
    return {t.bytes.data(), std::min<std::size_t>(t.size, N)};
}
template <std::size_t N>
bool assign(communication::Text<N>& out, std::string_view s)
{
    if (s.size() > N) return false;
    out = {};
    out.size = static_cast<std::uint16_t>(s.size());
    std::copy(s.begin(), s.end(), out.bytes.begin());
    return true;
}
bool same(const StationId& a, const StationId& b) { return a.ssid == b.ssid && view(a.callsign) == view(b.callsign); }
bool station(const StationId& a, bool empty = false)
{
    if (a.callsign.size > 6 || a.ssid > 15) return false;
    if (!a.callsign.size) return empty;
    for (char c : view(a.callsign))
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    return true;
}
StationId identity(const wp::Address& a)
{
    StationId s;
    assign(s.callsign, {a.call.data(), a.length});
    s.ssid = a.ssid;
    return s;
}
communication::Address address(const StationId& s) { return {communication::Protocol::Aprs, s}; }
wp::Address wire(const StationId& s)
{
    wp::Address a;
    std::copy(view(s.callsign).begin(), view(s.callsign).end(), a.call.begin());
    a.length = static_cast<std::uint8_t>(s.callsign.size);
    a.ssid = s.ssid;
    return a;
}
std::string name(const StationId& s)
{
    std::string n(view(s.callsign));
    if (s.ssid) n += "-" + std::to_string(s.ssid);
    return n;
}
bool equal(const communication::Address& a, const communication::Address& b)
{
    if (a.protocol != b.protocol || a.value.index() != b.value.index()) return false;
    if (const auto* s = std::get_if<StationId>(&a.value)) return same(*s, std::get<StationId>(b.value));
    if (const auto* g = std::get_if<communication::AprsGroupAddress>(&a.value)) return view(g->addressee) == view(std::get<communication::AprsGroupAddress>(b.value).addressee);
    return false;
}
bool equal(const communication::ConversationKey& a, const communication::ConversationKey& b) { return equal(a.local, b.local) && equal(a.peer, b.peer); }
SubmitResult no(Error e) { return {Admission::Rejected, e}; }
constexpr SubmitResult yes{Admission::Accepted, Error::None};
bool due(std::uint32_t now, std::uint32_t at) { return static_cast<std::int32_t>(now - at) >= 0; }
weave::services::BeaconScheduleSettings scheduleSettings(const Settings& c)
{
    weave::services::BeaconScheduleSettings s;
    s.mode = c.beacon.automatic_enabled ? static_cast<weave::services::BeaconMode>(c.beacon.mode) : weave::services::BeaconMode::Manual;
    s.interval_ms = c.beacon.interval_ms;
    s.minimum_gap_ms = c.beacon.minimum_gap_ms;
    s.profile = c.beacon.smart_profile;
    for (unsigned i = 0; i < 3; ++i)
    {
        const auto& p = c.beacon.smart_profiles[i];
        s.profiles[i] = {p.slow_knots, p.fast_knots, p.turn_minimum_knots, p.turn_angle_degrees, p.turn_slope, p.slow_interval_ms, p.fast_interval_ms, p.turn_minimum_gap_ms};
    }
    return s;
}
} // namespace

struct Service::Impl
{
    radio_link::IRadioPacketPort& radio;
    radio_link::IRadioClock& clock;
    IAprsSettingsStore& store;
    IJournal& journal;
    IncomingObserver incoming_observer = nullptr;
    void* incoming_context = nullptr;
    Settings config;
    Snapshot status;
    std::uint64_t revision = 0, model_revision = 0;
    std::vector<MessageView> inbox;
    mutable std::unique_ptr<ConversationIndex> conversation_index;
    std::vector<communication::ContactView> people;
    std::vector<communication::PositionView> positions;
    communication::PositionView own;
    LocalFix local_fix;
    weave::services::BeaconSchedule schedule;
    std::uint64_t time_ms = 0, beacon_count = 0;
    std::uint64_t last_beacon_result_ms = 0, beacon_retry_after_ms = 0;
    std::uint32_t previous_ms = 0, beacon_generation = 0;
    std::array<Event, 64> events{};
    std::size_t head = 0, count = 0;
    struct Job
    {
        MessageView message;
        radio_link::RequestId caller = 0, transport = 0;
        std::uint32_t attempt = 0, next = 0;
        bool active = false, in_flight = false;
        MessageState pending_receipt = MessageState::Unknown;
    };
    std::array<Job, 16> jobs{};
    radio_link::RequestId next_transport = 0;
    radio_link::RequestId beacon_request = 0, beacon_transport = 0;
    std::array<std::uint8_t, 332> frame{};
    std::array<char, 512> text{};
    wp::Ax25 decoded;
    wp::Tnc2 packet;
    wp::AprsReport report;
    explicit Impl(radio_link::IRadioPacketPort& r, radio_link::IRadioClock& c, IAprsSettingsStore& s, IJournal& j) : radio(r), clock(c), store(s), journal(j)
    {
        previous_ms = clock.monotonicMs();
        time_ms = previous_ms;
    }
    std::uint64_t now64()
    {
        const auto now = clock.monotonicMs();
        const auto delta = static_cast<std::uint32_t>(now - previous_ms);
        if (delta < 0x80000000)
        {
            time_ms += delta;
            previous_ms = now;
        }
        else status.error = Error::TimeUnavailable;
        return time_ms;
    }
    weave::services::OwnPositionSnapshot beaconPosition(std::uint32_t now) const
    {
        weave::services::OwnPositionSnapshot position;
        const auto& source = config.position;
        const StoredLocation* stored = nullptr;
        if (source.source == PositionSource::Manual)
        {
            position.source = weave::services::PositionSource::Manual;
            stored = &source.manual;
        }
        else if (source.source == PositionSource::Saved && source.saved_slot < source.saved.size())
        {
            position.source = weave::services::PositionSource::Saved;
            stored = &source.saved[source.saved_slot].location;
        }
        namespace policy = ::communication::position;
        if (stored && policy::evaluate(policy::Basis::StationSite, policy::Purpose::FixedBeacon, stored->latitude,
                                       stored->longitude, stored->configured) == policy::Decision::Available)
        {
            position.fix.valid = true;
            position.state = weave::services::FixState::Valid;
            position.fix.latitude = {stored->latitude, wp::ValueState::Valid};
            position.fix.longitude = {stored->longitude, wp::ValueState::Valid};
            if (stored->has_altitude) position.fix.altitude_meters = {stored->altitude_meters, wp::ValueState::Valid};
        }
        else if (source.source == PositionSource::LocalGnss &&
                 policy::evaluate(policy::Basis::Measurement, policy::Purpose::FixedBeacon, own.latitude, own.longitude,
                                  own.valid, own.stale || static_cast<std::uint32_t>(now - own.source.observed_at_ms) > source.maximum_fix_age_ms) ==
                     policy::Decision::Available)
        {
            position.source = weave::services::PositionSource::External;
            position.fix.valid = true;
            position.state = weave::services::FixState::Valid;
            position.fix.latitude = {own.latitude, wp::ValueState::Valid};
            position.fix.longitude = {own.longitude, wp::ValueState::Valid};
            if (local_fix.has_altitude) position.fix.altitude_meters = {local_fix.altitude_meters, wp::ValueState::Valid};
            if (local_fix.has_speed) position.fix.speed_knots = {local_fix.speed_knots, wp::ValueState::Valid};
            if (local_fix.has_course) position.fix.course_degrees = {local_fix.course_degrees, wp::ValueState::Valid};
        }
        return position;
    }
    void emit(const Event& event)
    {
        if (count == events.size())
        {
            status.error = Error::NoCapacity;
            return;
        }
        events[(head + count) % events.size()] = event;
        ++count;
    }
    void changed()
    {
        // Use the same retained history as the conversation list, including previous local SSIDs.
        status.unread_messages = static_cast<std::uint16_t>(std::count_if(inbox.begin(), inbox.end(),
                                                                          [](const MessageView& m)
                                                                          { return !m.outgoing && m.unread; }));
        ++model_revision;
        emit({ReadModelChanged{model_revision}});
    }
    void remember(const MessageView& m)
    {
        for (auto& old : inbox)
            if (old.local_id == m.local_id)
            {
                old = m;
                return;
            }
        if (!detail::retainNewest(inbox, m)) status.error = Error::NoCapacity;
    }
    bool persist(Job& job, MessageState state, Error error = Error::None)
    {
        auto candidate = job.message;
        candidate.state = state;
        const auto result = journal.replace(candidate);
        if (result != Error::None)
        {
            status.error = result;
            return false;
        }
        job.message = candidate;
        remember(candidate);
        emit({MessageStateChanged{job.caller, candidate.local_id, state, error}});
        changed();
        return true;
    }
    void rememberContact(const communication::ContactView& contact)
    {
        // An RF observation must never evict a user policy. This also
        // applies when restoring the recent peers after loading contacts.
        if (people.size() == detail::kRetainedRecords)
        {
            const auto transient = std::find_if(people.begin(), people.end(), [](const auto& known)
                                                { return !known.ignored && !known.favorite; });
            if (transient == people.end()) return;
            people.erase(transient);
        }
        if (!detail::retainNewest(people, contact)) status.error = Error::NoCapacity;
    }
    void heard(const StationId& s)
    {
        const auto a = address(s);
        for (const auto& p : people)
            if (equal(p.address, a)) return;
        communication::ContactView p;
        p.address = a;
        assign(p.display_name, name(s));
        rememberContact(p);
    }
    bool encode(const StationId& recipient, const Path& path, std::string_view information, std::size_t& size)
    {
        wp::Ax25 p;
        p.source = wire(config.local_station);
        p.destination = wire(recipient);
        p.path_size = path.count;
        for (std::size_t i = 0; i < path.count; ++i) p.path[i] = wire(path.via[i]);
        p.information = {reinterpret_cast<const std::uint8_t*>(information.data()), information.size()};
        return wp::encode_ax25(p, frame, size) == wp::Error::None;
    }
    SubmitResult send(const StationId& destination, const Path& path, std::string_view information, radio_link::RequestId id, std::uint32_t attempt)
    {
        std::size_t size = 0;
        if (!encode(destination, path, information, size) || size < 2) return no(Error::InvalidInput);
        radio_link::Snapshot link;
        radio.snapshot(link);
        return radio.submitAx25({link.session, id, attempt, clock.monotonicMs() + 10000}, {frame.data(), size - 2});
    }
    void incoming(radio_link::ByteView bytes, const radio_link::RxMetadata& metadata)
    {
        ++status.received_packets;
        if (metadata.completeness != radio_link::Completeness::Complete)
        {
            ++status.possibly_truncated_packets;
            return;
        }
        if (!bytes.data || bytes.size > 330) return;
        std::copy_n(bytes.data, bytes.size, frame.data());
        const auto crc = wp::fcs({frame.data(), bytes.size});
        frame[bytes.size] = crc & 255;
        frame[bytes.size + 1] = crc >> 8;
        if (wp::ax25_to_tnc2_staging({frame.data(), bytes.size + 2}, text, decoded, packet) != wp::Error::None) return;
        // FT5DR appends CR to APRS messages, including ACK/REJ. Strip a
        // single terminator from the parser view only, after AX.25 checks.
        if (packet.information.starts_with(':') && packet.information.ends_with('\r'))
            packet.information.remove_suffix(1);
        auto sender = identity(decoded.source);
        const auto parsed = wp::parse_report(packet, report);
        if (parsed == wp::ReportError::None || parsed == wp::ReportError::Unsupported)
        {
            wp::Address logical;
            if (!wp::parse_address(report.packet.source, logical)) return;
            sender = identity(logical);
        }
        heard(sender);
        for (auto& contact : people)
            if (equal(contact.address, address(sender))) contact.last_heard = metadata.source;
        if ((parsed == wp::ReportError::None || parsed == wp::ReportError::Unsupported) && report.kind != wp::ReportKind::Message && config.enabled)
        {
            ReportReceived notice;
            notice.station = sender;
            notice.source = metadata.source;
            notice.category = report.kind == wp::ReportKind::MicE ? 0 : report.kind == wp::ReportKind::Position ? 1
                                                                    : report.kind == wp::ReportKind::Weather    ? 2
                                                                    : report.kind == wp::ReportKind::Object     ? 3
                                                                    : report.kind == wp::ReportKind::Item       ? 4
                                                                    : report.kind == wp::ReportKind::Status     ? 5
                                                                                                                : 6;
            assign(notice.destination, report.packet.destination);
            if ((config.notifications.report_popup_mask | config.notifications.report_sound_mask) & (1u << notice.category)) emit({notice});
        }
        if (parsed == wp::ReportError::None && report.position.position_valid)
        {
            communication::PositionView position;
            position.station = address(sender);
            position.source = metadata.source;
            position.latitude = report.position.latitude.value;
            position.longitude = report.position.longitude.value;
            namespace policy = ::communication::position;
            const auto basis = report.position.entity == wp::EntityKind::Station ? policy::Basis::Report : policy::Basis::Designated;
            position.valid = policy::evaluate(basis, policy::Purpose::Detail, position.latitude, position.longitude,
                                              report.position.alive) == policy::Decision::Available;
            position.symbol_table = report.position.symbol.table_id;
            position.symbol_code = report.position.symbol.code;
            position.entity_kind = report.position.entity == wp::EntityKind::Object ? communication::AprsEntityKind::Object : report.position.entity == wp::EntityKind::Item ? communication::AprsEntityKind::Item
                                                                                                                                                                             : communication::AprsEntityKind::Station;
            assign(position.entity_name, report.position.entity_name);
            position.category = report.kind == wp::ReportKind::MicE ? 0 : report.kind == wp::ReportKind::Position ? 1
                                                                      : report.kind == wp::ReportKind::Weather    ? 2
                                                                      : report.kind == wp::ReportKind::Object     ? 3
                                                                      : report.kind == wp::ReportKind::Item       ? 4
                                                                      : report.kind == wp::ReportKind::Status     ? 5
                                                                                                                  : 6;
            assign(position.destination, report.packet.destination);
            assign(position.path, report.packet.path);
            if (position.entity_kind == communication::AprsEntityKind::Station)
                for (auto& contact : people)
                    if (equal(contact.address, position.station))
                    {
                        contact.has_symbol = true;
                        contact.symbol_table = position.symbol_table;
                        contact.symbol_code = position.symbol_code;
                    }
            auto it = std::find_if(positions.begin(), positions.end(), [&](const auto& p)
                                   { return equal(p.station, position.station) && p.entity_kind == position.entity_kind && view(p.entity_name) == view(position.entity_name); });
            if (it != positions.end()) *it = position;
            else
            {
                if (!detail::retainNewest(positions, position)) status.error = Error::NoCapacity;
            }
        }
        if (parsed != wp::ReportError::None || report.kind != wp::ReportKind::Message)
        {
            changed();
            return;
        }
        const auto& m = report.message;
        const bool direct = m.addressee == name(config.local_station);
        bool subscribed = false;
        for (unsigned i = 0; i < config.messages.group_count; ++i)
            if (view(config.messages.group_addressees[i]) == m.addressee) subscribed = true;
        if (m.audience == wp::MessageAudience::Bulletin || m.audience == wp::MessageAudience::Announcement) subscribed = true;
        if (m.audience == wp::MessageAudience::GroupBulletin)
            for (unsigned i = 0; i < config.messages.bulletin_group_count; ++i)
                if (view(config.messages.bulletin_groups[i]) == m.group) subscribed = true;
        if (!direct && !subscribed)
        {
            changed();
            return;
        }
        using communication::business::MessageKind;
        const auto kind = m.kind == wp::MessageKind::Text ? MessageKind::Text
                          : (m.kind == wp::MessageKind::Ack || m.kind == wp::MessageKind::Reject)
                              ? MessageKind::Acknowledgement
                              : MessageKind::Unsupported;
        if (kind == MessageKind::Acknowledgement)
        {
            if (!direct || m.id.empty()) return;
            for (auto& job : jobs)
            {
                const auto* peer = std::get_if<StationId>(&job.message.conversation.peer.value);
                if ((job.active || job.pending_receipt != MessageState::Unknown) && peer && same(*peer, sender) &&
                    equal(job.message.conversation.local, address(config.local_station)) &&
                    view(job.message.aprs_message_id) == m.id)
                {
                    // Eligibility follows an admitted attempt, even if saving
                    // a later local receipt failed. An identifier alone is not
                    // evidence that the queued message was submitted.
                    if (!job.attempt || !job.active) return;
                    // The remote decision is terminal even if our disk is busy.
                    // No later local radio progress may reactivate transmission.
                    job.active = false;
                    job.in_flight = false;
                    job.transport = 0;
                    const auto receipt = m.kind == wp::MessageKind::Ack ? MessageState::AprsAcked : MessageState::Rejected;
                    if (!persist(job, receipt))
                    {
                        job.pending_receipt = receipt;
                        job.next = clock.monotonicMs() + 1000;
                    }
                    return;
                }
            }
            // Transport uncertainty stops retries, but a later remote receipt
            // can still resolve a persisted message, including after restart.
            for (const auto& record : inbox)
            {
                const auto* peer = std::get_if<StationId>(&record.conversation.peer.value);
                if (!record.outgoing || !peer || !same(*peer, sender) ||
                    !record.aprs_message_id.size || view(record.aprs_message_id) != m.id ||
                    !equal(record.conversation.local, address(config.local_station)) ||
                    (record.state != MessageState::OutcomeUnknown && record.state != MessageState::WaitingAprsAck)) continue;
                // Keep the candidate off the task stack and leave visible
                // history untouched until the durable update succeeds.
                auto candidate = std::make_unique<MessageView>(record);
                candidate->state = m.kind == wp::MessageKind::Ack ? MessageState::AprsAcked : MessageState::Rejected;
                const auto error = journal.replace(*candidate);
                if (error != Error::None)
                {
                    status.error = error;
                    return;
                }
                remember(*candidate);
                emit({MessageStateChanged{0, candidate->local_id, candidate->state, Error::None}});
                changed();
                return;
            }
            return;
        }
        if (!communication::business::isConversationContent(kind)) return;
        for (unsigned char c : m.text)
            if (c < 32 || c > 126 || c == '|' || c == '~') return;
        communication::Address conversation_peer = address(sender);
        if (!direct)
        {
            communication::AprsGroupAddress group;
            if (!assign(group.addressee, m.addressee)) return;
            conversation_peer = {communication::Protocol::Aprs, group};
        }
        const communication::ConversationKey conversation{address(config.local_station), conversation_peer};
        bool duplicate = false;
        for (const auto& old : inbox)
            if (!old.outgoing && equal(old.sender, address(sender)) && equal(old.conversation, conversation) && view(old.aprs_message_id) == m.id && !m.id.empty())
            {
                if (view(old.text) != m.text)
                {
                    status.error = Error::ProtocolError;
                    return;
                }
                duplicate = true;
                break;
            }
        if (!duplicate)
        {
            MessageView message;
            message.conversation = conversation;
            message.sender = address(sender);
            message.source = metadata.source;
            if (!assign(message.text, m.text) || !assign(message.aprs_message_id, m.id)) return;
            message.state = MessageState::Incoming;
            message.unread = true;
            const auto error = journal.append(message);
            if (error != Error::None)
            {
                status.error = error;
                return;
            }
            remember(message);
            changed();
            if (incoming_observer)
                incoming_observer(incoming_context, message, config, people.data(), people.size());
        }
        if (direct && !m.id.empty() && config.radio_tx_permitted)
        {
            std::array<char, 80> ack{};
            const auto receiver = name(sender);
            std::snprintf(ack.data(), ack.size(), ":%-9s:ack%.*s", receiver.c_str(), static_cast<int>(m.id.size()), m.id.data());
            StationId app;
            assign(app.callsign, "APTM01");
            send(app, config.messages.path, ack.data(), ++next_transport, 1);
        }
    }
};

Service::Service(radio_link::IRadioPacketPort& r, radio_link::IRadioClock& c, IAprsSettingsStore& s, IJournal& j) : impl_(std::make_unique<Impl>(r, c, s, j)) {}
Service::~Service() = default;
void Service::setIncomingObserver(IncomingObserver observer, void* context)
{
    impl_->incoming_observer = observer;
    impl_->incoming_context = context;
}
Error Service::initialize()
{
    auto& p = *impl_;
    // A worker can stop and restart on the same Service object. Disk history
    // survives, but the old owner must never resume a send or a receipt timer.
    for (auto& job : p.jobs)
    {
        job.active = job.in_flight = false;
        job.caller = job.transport = 0;
        job.pending_receipt = MessageState::Unknown;
    }
    p.head = p.count = 0;
    std::uint64_t revision = 0;
    const auto loaded = p.store.load(p.config, revision);
    if (loaded != Error::None) return p.status.error = loaded;
    SettingsIssue issue;
    if (validateSettings(p.config, issue) != Error::None) return p.status.error = Error::InvalidInput;
    p.revision = revision;
    p.status.settings_revision = revision;
    p.status.enabled = p.config.enabled;
    p.status.tx_permitted = p.config.radio_tx_permitted;
    std::size_t message_count = 0, contact_count = 0;
    const auto sizes_loaded = p.journal.sizes(message_count, contact_count);
    if (sizes_loaded != Error::None) return p.status.error = sizes_loaded;
    p.inbox.resize(std::min<std::size_t>(256, message_count));
    std::size_t size = 0;
    const auto error = p.journal.recent(p.inbox.data(), p.inbox.size(), size);
    if (error != Error::None) return p.status.error = error;
    if (size > p.inbox.size()) return p.status.error = Error::InvalidInput;
    p.inbox.resize(size);
    // A new process has no transport receipts or active retry timers. Preserve
    // delivery uncertainty and require an explicit user action before resending.
    for (std::size_t i = 0; i < size; ++i)
    {
        auto& message = p.inbox[i];
        if (!message.outgoing) continue;
        const auto previous = message.state;
        if (previous == MessageState::Queued) message.state = MessageState::Paused;
        else if (previous == MessageState::Sending || previous == MessageState::WaitingAprsAck)
            message.state = MessageState::OutcomeUnknown;
        if (message.state != previous)
        {
            const auto saved = p.journal.replace(message);
            if (saved != Error::None)
            {
                message.state = previous;
                return p.status.error = saved;
            }
        }
    }
    p.people.resize(std::min<std::size_t>(256, contact_count));
    contact_count = 0;
    const auto contacts_loaded = p.journal.contacts(p.people.data(), p.people.size(), contact_count);
    if (contacts_loaded != Error::None) return p.status.error = contacts_loaded;
    if (contact_count > p.people.size()) return p.status.error = Error::InvalidInput;
    p.people.resize(contact_count);
    for (const auto& message : p.inbox)
    {
        const auto* peer = std::get_if<StationId>(&message.conversation.peer.value);
        if (peer) p.heard(*peer);
    }
    if (p.schedule.configure(scheduleSettings(p.config), p.now64()) != weave::services::BeaconScheduleError::None) return p.status.error = Error::InvalidInput;
    p.changed();
    return Error::None;
}
void Service::snapshot(Snapshot& out) const
{
    const auto& p = *impl_;
    out = p.status;
    auto& beacon = out.beacon;
    const auto tick = p.clock.monotonicMs();
    const std::uint32_t elapsed = tick - p.previous_ms;
    const auto now = p.time_ms + (elapsed < 0x80000000u ? elapsed : 0u);
    if (beacon.has_last_tx)
        beacon.last_tx_age_ms = static_cast<std::uint32_t>(std::min<std::uint64_t>(UINT32_MAX, now - p.last_beacon_result_ms));
    beacon.accepted_count = static_cast<std::uint32_t>(std::min<std::uint64_t>(UINT32_MAX, p.beacon_count));
    const auto& schedule = p.schedule.snapshot();
    if (!out.enabled) beacon.state = BeaconState::Disabled;
    else if (!out.tx_permitted) beacon.state = BeaconState::TxDisabled;
    else if (!out.radio_ready) beacon.state = BeaconState::RadioUnavailable;
    else if (schedule.paused) beacon.state = BeaconState::Suspended;
    else if (schedule.in_flight) beacon.state = BeaconState::InFlight;
    else if (!schedule.pending && schedule.mode == weave::services::BeaconMode::Manual) beacon.state = BeaconState::Manual;
    else
    {
        const auto position = p.beaconPosition(tick);
        if (!position.fix.valid) beacon.state = BeaconState::WaitingPosition;
        else if (!schedule.pending && schedule.mode == weave::services::BeaconMode::Smart &&
                 (!position.fix.speed_knots.valid() || !position.fix.course_degrees.valid() ||
                  !std::isfinite(position.fix.speed_knots.value) || !std::isfinite(position.fix.course_degrees.value) ||
                  position.fix.speed_knots.value < 0 || position.fix.course_degrees.value < 0 || position.fix.course_degrees.value > 360))
            beacon.state = BeaconState::WaitingMotion;
        else
        {
            beacon.state = schedule.pending ? BeaconState::Pending : BeaconState::Scheduled;
            // Manual requests bypass the periodic deadline, never a retry or
            // the minimum gap from the last transport attempt.
            auto eligible = p.beacon_retry_after_ms;
            if (!schedule.pending) eligible = std::max(eligible, schedule.due);
            if (beacon.has_last_tx) eligible = std::max(eligible, p.last_beacon_result_ms + p.config.beacon.minimum_gap_ms);
            if (eligible > now) beacon.remaining_ms = static_cast<std::uint32_t>(eligible - now);
        }
    }
}
Error Service::settings(Settings& out, std::uint64_t& revision) const
{
    out = impl_->config;
    revision = impl_->revision;
    return Error::None;
}
void Service::observeLocalFix(const communication::PositionView& fix)
{
    if (localMeasurement(fix))
    {
        impl_->own = fix;
        // A coordinate-only sample does not carry the previous sample's motion
        // or altitude evidence, even when both arrive from the same provider.
        impl_->local_fix = {};
    }
}
void Service::observeLocalFix(const LocalFix& fix)
{
    if (!localMeasurement(fix.position)) return;
    impl_->own = fix.position;
    impl_->local_fix = fix;
}
Error Service::validateSettings(const Settings& c, SettingsIssue& issue) const
{
    issue = {};
    auto fail = [&](std::string_view key)
    {assign(issue.field,key);issue.rule=1;return Error::InvalidInput; };
    if (c.schema_version != 1) return fail("schema_version");
    if (!station(c.local_station, !c.radio_tx_permitted)) return fail("local_station");
    if (c.selected_symbol >= c.symbols.size()) return fail("selected_symbol");
    for (const auto& pair : c.symbols)
    {
        wp::AprsSymbol symbol;
        if (!wp::decode_symbol(pair[0], pair[1], symbol) || !wp::symbol_assigned(symbol)) return fail("symbols");
    }
    if (c.internet.enabled || c.internet.gateway_rx || c.internet.gateway_tx || c.messages.default_route != Route::Radio || c.beacon.route != Route::Radio) return fail("internet");
    for (const auto* path : {&c.messages.path, &c.beacon.path})
    {
        if (path->count > 8) return fail("path.count");
        for (unsigned i = 0; i < path->count; ++i)
            if (!station(path->via[i])) return fail("path.via");
    }
    if (c.position.saved_slot >= 10 || static_cast<unsigned>(c.position.source) > 3 || !c.position.maximum_fix_age_ms || c.position.maximum_fix_age_ms >= 0x80000000) return fail("position");
    auto location = [](const StoredLocation& l)
    {
        namespace policy = ::communication::position;
        return !l.configured || (policy::evaluate(policy::Basis::StationSite, policy::Purpose::FixedBeacon,
                                                  l.latitude, l.longitude, l.configured) == policy::Decision::Available &&
                                 (!l.has_altitude || std::isfinite(l.altitude_meters)));
    };
    if (!location(c.position.manual)) return fail("position.manual");
    for (const auto& saved : c.position.saved)
        if (saved.name.size > 16 || !location(saved.location)) return fail("position.saved");
    if (c.messages.maximum_attempts == 0 || c.messages.group_count > 5 || c.messages.bulletin_group_count > 8) return fail("messages");
    for (const auto& group : c.messages.group_addressees)
        if (group.size > 9) return fail("messages.group_addressees");
    for (const auto& group : c.messages.bulletin_groups)
        if (group.size > 5) return fail("messages.bulletin_groups");
    if (c.beacon.status_slot >= 5 || !c.beacon.status_every || c.beacon.smart_profile >= 3 || c.beacon.ambiguity > 4 || !c.beacon.interval_ms || c.beacon.interval_ms >= 0x80000000 || !c.beacon.minimum_gap_ms || c.beacon.minimum_gap_ms >= 0x80000000 || static_cast<unsigned>(c.beacon.mode) > 2) return fail("beacon");
    for (const auto& status : c.beacon.status)
        if (status.size > 60) return fail("beacon.status");
    for (const auto& smart : c.beacon.smart_profiles)
        if (!std::isfinite(smart.slow_knots) || !std::isfinite(smart.fast_knots) || smart.slow_knots < 0 || smart.fast_knots <= smart.slow_knots || !std::isfinite(smart.turn_minimum_knots) || smart.turn_minimum_knots < 0 || !std::isfinite(smart.turn_angle_degrees) || smart.turn_angle_degrees < 0 || smart.turn_angle_degrees > 180 || !std::isfinite(smart.turn_slope) || smart.turn_slope < 0 || !smart.fast_interval_ms || smart.slow_interval_ms < smart.fast_interval_ms || smart.slow_interval_ms >= 0x80000000 || !smart.turn_minimum_gap_ms || smart.turn_minimum_gap_ms >= 0x80000000) return fail("beacon.smart_profiles");
    if (c.presentation.station_category_mask > 127 || c.presentation.destination_filter.size > 9 || c.notifications.sound_mask > 7 || c.notifications.report_popup_mask > 127 || c.notifications.report_sound_mask > 127 || c.notifications.alert_seconds > 300) return fail("presentation.notifications");
    if (!weave::services::valid_beacon_schedule(scheduleSettings(c))) return fail("beacon.schedule");
    return Error::None;
}
SubmitResult Service::requestSettingsReplace(radio_link::RequestId request, std::uint64_t expected, const Settings& candidate)
{
    auto& p = *impl_;
    if (p.beacon_transport) return no(Error::Busy);
    if (!same(p.config.local_station, candidate.local_station))
        for (const auto& job : p.jobs)
            if (job.active) return no(Error::Busy);
    SettingsIssue issue;
    if (!request) return no(Error::InvalidInput);
    const auto error = validateSettings(candidate, issue);
    if (error != Error::None) return no(error);
    std::uint64_t revision = 0;
    const auto saved = p.store.compareExchange(expected, candidate, revision);
    if (saved == Error::None)
    {
        p.config = candidate;
        p.revision = revision;
        p.status.settings_revision = revision;
        p.status.enabled = candidate.enabled;
        p.status.tx_permitted = candidate.radio_tx_permitted;
        p.schedule.configure(scheduleSettings(candidate), p.now64());
    }
    p.emit({SettingsCommitted{request, revision, saved}});
    return yes;
}
SubmitResult Service::requestMessage(const MessageRequest& request)
{
    LocalMessageId committed = 0;
    return submitMessage(request, committed);
}
SubmitResult Service::submitMessage(const MessageRequest& request, LocalMessageId& committed)
{
    committed = 0;
    auto& p = *impl_;
    if (!p.config.enabled || !p.config.radio_tx_permitted) return no(Error::Unsupported);
    if (request.expected_sender.callsign.size &&
        (!station(request.expected_sender) || !same(request.expected_sender, p.config.local_station))) return no(Error::InvalidInput);
    if (!request.request || !station(request.recipient) || request.route != Route::Radio || request.text.size > 67) return no(Error::InvalidInput);
    // A contact edit may have committed after the editor checked the target.
    for (const auto& contact : p.people)
        if (contact.ignored && equal(contact.address, address(request.recipient))) return no(Error::Unsupported);
    std::array<char, 96> encoded{};
    std::size_t size = 0;
    if (wp::encode_message(name(request.recipient), view(request.text), request.request_ack ? "00000" : "", encoded, size) != wp::Error::None) return no(Error::InvalidInput);
    StationId destination;
    assign(destination.callsign, "APTM01");
    std::size_t wire_size = 0;
    if (!p.encode(destination, p.config.messages.path, {encoded.data(), size}, wire_size)) return no(Error::InvalidInput);
    radio_link::Snapshot limits;
    p.radio.snapshot(limits);
    if (limits.capabilities.max_tx_ax25_bytes && wire_size - 2 > limits.capabilities.max_tx_ax25_bytes) return no(Error::InvalidInput);
    for (const auto& job : p.jobs)
        if (job.caller == request.request)
        {
            if (!equal(job.message.conversation.local, address(p.config.local_station)) ||
                !same(std::get<StationId>(job.message.conversation.peer.value), request.recipient) ||
                view(job.message.text) != view(request.text) ||
                static_cast<bool>(job.message.aprs_message_id.size) != request.request_ack) return no(Error::InvalidInput);
            committed = job.message.local_id;
            return {Admission::AlreadyAccepted, Error::None};
        }
    auto it = std::find_if(p.jobs.begin(), p.jobs.end(), [](const auto& job)
                           { return !job.active && job.pending_receipt == MessageState::Unknown; });
    if (it == p.jobs.end()) return no(Error::NoCapacity);
    MessageView message;
    message.outgoing = true;
    message.state = MessageState::Queued;
    message.conversation = {address(p.config.local_station), address(request.recipient)};
    message.sender = address(p.config.local_station);
    message.text = request.text;
    message.source.protocol = communication::Protocol::Aprs;
    message.source.domain = communication::IngressDomain::Local;
    message.source.observed_at_ms = p.clock.monotonicMs();
    const auto time = p.clock.acceptedUtc();
    message.source.has_epoch = time.available;
    message.source.epoch_seconds = time.epoch_seconds;
    const auto error = p.journal.append(message, request.request_ack);
    if (error != Error::None) return no(error);
    committed = message.local_id;
    *it = {};
    it->message = message;
    it->caller = request.request;
    it->active = true;
    it->next = p.clock.monotonicMs();
    p.remember(message);
    p.heard(request.recipient);
    // Admit the editor's durable result before any attempt, including
    // while the external radio is offline. Delivery remains independent.
    p.emit({MessageStateChanged{request.request, message.local_id, MessageState::Queued, Error::None}});
    p.changed();
    return yes;
}
SubmitResult Service::requestContactUpdate(radio_link::RequestId request, const communication::ContactView& contact)
{
    if (!request || contact.address.protocol != communication::Protocol::Aprs || contact.display_name.size > 32) return no(Error::InvalidInput);
    const auto* peer = std::get_if<StationId>(&contact.address.value);
    if (!peer || !station(*peer)) return no(Error::InvalidInput);
    auto& p = *impl_;
    auto it = std::find_if(p.people.begin(), p.people.end(), [&](const auto& item)
                           { return equal(item.address, contact.address); });
    communication::ContactView updated;
    if (it != p.people.end()) updated = *it;
    else updated.address = contact.address;
    updated.display_name = contact.display_name;
    updated.favorite = contact.favorite;
    updated.ignored = contact.ignored;
    const auto error = p.journal.saveContact(updated);
    p.emit({ContactCommitted{request, contact.address, error}});
    if (error != Error::None) return yes;
    if (it != p.people.end()) *it = updated;
    else p.rememberContact(updated);
    p.changed();
    return yes;
}
SubmitResult Service::cancelMessage(radio_link::RequestId request, LocalMessageId local)
{
    auto& p = *impl_;
    if (!request) return no(Error::InvalidInput);
    for (auto& job : p.jobs)
        if (job.active && job.message.local_id == local)
        {
            if (job.in_flight)
            {
                radio_link::Snapshot link;
                p.radio.snapshot(link);
                p.radio.cancelTx(link.session, job.transport);
            }
            if (!p.persist(job, MessageState::Canceled)) return no(p.status.error);
            job.active = false;
            return yes;
        }
    return no(Error::InvalidInput);
}
SubmitResult Service::requestMarkRead(radio_link::RequestId request, const communication::ConversationKey& key, LocalMessageId through)
{
    if (!request) return no(Error::InvalidInput);
    auto& p = *impl_;
    bool changed = false;
    for (auto& message : p.inbox)
        if (message.unread && message.local_id && message.local_id <= through && equal(message.conversation, key))
        {
            auto candidate = message;
            candidate.unread = false;
            const auto error = p.journal.replace(candidate);
            if (error != Error::None)
            {
                if (changed) p.changed();
                return no(error);
            }
            message = candidate;
            changed = true;
        }
    if (changed) p.changed();
    return yes;
}
SubmitResult Service::requestBeacon(radio_link::RequestId request)
{
    auto& p = *impl_;
    if (!request) return no(Error::InvalidInput);
    if (!p.config.enabled || !p.config.radio_tx_permitted) return no(Error::Unsupported);
    if (p.beacon_transport) return no(Error::Busy);
    if (p.schedule.request(p.now64()) != weave::services::BeaconScheduleError::None) return no(Error::Busy);
    p.beacon_request = request;
    return yes;
}
void Service::tick(std::uint16_t budget)
{
    auto& p = *impl_;
    p.now64(); // Extend the monotonic clock even while disconnected.
    // Drain at most one previously failed local receipt write per tick.
    // The slot remains outside the transmit scheduler while storage recovers.
    for (auto& job : p.jobs)
    {
        if (job.pending_receipt == MessageState::Unknown || !due(p.clock.monotonicMs(), job.next)) continue;
        if (p.persist(job, job.pending_receipt)) job.pending_receipt = MessageState::Unknown;
        else job.next = p.clock.monotonicMs() + 30000;
        break;
    }
    radio_link::Snapshot link;
    p.radio.snapshot(link);
    p.status.radio_ready = link.phase == radio_link::Phase::Receiving || link.phase == radio_link::Phase::ForwardingRequested;
    radio_link::Event e;
    while (budget-- && p.radio.pollEvent(e))
    {
        if (const auto* rx = std::get_if<radio_link::RxFrame>(&e.value))
        {
            radio_link::ByteView bytes;
            if (p.radio.borrowRxFrame(rx->frame, bytes))
            {
                if (p.config.enabled) p.incoming(bytes, rx->metadata);
                p.radio.releaseRxFrame(rx->frame);
            }
        }
        if (const auto* tx = std::get_if<radio_link::TxProgress>(&e.value))
        {
            if (p.beacon_transport && tx->request == p.beacon_transport && tx->evidence != radio_link::TxEvidence::QueuedLocally && tx->evidence != radio_link::TxEvidence::WrittenToDevice)
            {
                const bool accepted = tx->evidence == radio_link::TxEvidence::AcceptedByRadio || tx->evidence == radio_link::TxEvidence::ConfirmedOnAir;
                p.last_beacon_result_ms = p.now64();
                p.schedule.complete(p.beacon_generation, p.last_beacon_result_ms, true, accepted);
                p.beacon_retry_after_ms = accepted ? 0 : p.schedule.snapshot().due;
                p.status.beacon.has_last_tx = true;
                p.status.beacon.last_tx = tx->evidence;
                if (accepted) ++p.beacon_count;
                p.beacon_transport = 0;
            }
            for (auto& job : p.jobs)
                if (job.active && job.transport == tx->request)
                {
                    if (tx->evidence == radio_link::TxEvidence::AcceptedByRadio)
                    {
                        job.in_flight = false;
                        p.persist(job, job.message.aprs_message_id.size ? MessageState::WaitingAprsAck : MessageState::SubmittedToRadio);
                        job.next = p.clock.monotonicMs() + 30000 * job.attempt;
                        if (!job.message.aprs_message_id.size) job.active = false;
                    }
                    else if (tx->evidence == radio_link::TxEvidence::OutcomeUnknown || tx->evidence == radio_link::TxEvidence::Failed)
                    {
                        job.in_flight = false;
                        p.persist(job, tx->evidence == radio_link::TxEvidence::OutcomeUnknown ? MessageState::OutcomeUnknown : MessageState::Failed, tx->error);
                        job.active = false;
                    }
                }
        }
    }
    if (!p.config.enabled || !p.config.radio_tx_permitted || !p.status.radio_ready) return;
    for (auto& job : p.jobs)
    {
        if (!job.active || job.in_flight || !due(p.clock.monotonicMs(), job.next)) continue;
        if (job.attempt >= p.config.messages.maximum_attempts)
        {
            p.persist(job, MessageState::Failed);
            job.active = false;
            continue;
        }
        std::array<char, 96> info{};
        std::size_t size = 0;
        const auto peer = std::get<StationId>(job.message.conversation.peer.value);
        if (wp::encode_message(name(peer), view(job.message.text), view(job.message.aprs_message_id), info, size) != wp::Error::None)
        {
            p.persist(job, MessageState::Failed, Error::InvalidInput);
            job.active = false;
            continue;
        }
        StationId app;
        assign(app.callsign, "APTM01");
        const auto previous = job.message.state;
        // Admission can start asynchronous I/O immediately. Make the intent
        // durable first so a crash cannot restore a handed-off frame as Queued.
        if (!p.persist(job, MessageState::Sending))
        {
            job.next = p.clock.monotonicMs() + 1000;
            break;
        }
        const auto request = ++p.next_transport;
        const auto sent = p.send(app, p.config.messages.path, {info.data(), size}, request, job.attempt + 1);
        if (sent.admission == Admission::Rejected)
        {
            if (sent.error == Error::Busy || sent.error == Error::NoCapacity)
            {
                // Rejected admission has no transport side effects. Restore
                // the prior state, but stop if that certainty cannot be saved.
                if (!p.persist(job, previous)) job.active = false;
                else job.next = p.clock.monotonicMs() + 1000;
            }
            else
            {
                p.persist(job, MessageState::Failed, sent.error);
                job.active = false;
            }
            break;
        }
        job.transport = request;
        ++job.attempt;
        job.in_flight = true;
        break;
    }
    const auto now = p.clock.monotonicMs();
    if (p.beacon_transport) return;
    const auto own = p.beaconPosition(now);
    weave::services::BeaconTrigger trigger;
    if (!p.schedule.next(p.now64(), own, true, true, trigger)) return;
    p.beacon_generation = trigger.generation;
    std::array<char, 256> info{};
    std::size_t size = 0;
    wp::BeaconOptions options;
    const auto symbol = p.config.symbols[p.config.selected_symbol];
    options.table = symbol[0];
    options.symbol = symbol[1];
    options.ambiguity = p.config.beacon.ambiguity;
    options.messaging = p.config.beacon.advertise_messaging;
    options.motion = p.config.beacon.include_motion;
    options.altitude = p.config.beacon.include_altitude;
    if (p.beacon_count % p.config.beacon.status_every == 0) options.comment = view(p.config.beacon.status[p.config.beacon.status_slot]);
    if (wp::encode_beacon(own, options, info, size) != wp::BeaconError::None)
    {
        p.status.error = Error::InvalidInput;
        p.schedule.complete(p.beacon_generation, p.now64(), false, false);
        p.beacon_retry_after_ms = p.schedule.snapshot().due;
        return;
    }
    StationId app;
    assign(app.callsign, "APTM01");
    const auto request = ++p.next_transport;
    const auto sent = p.send(app, p.config.beacon.path, {info.data(), size}, request, 1);
    if (sent.admission != Admission::Rejected)
    {
        p.beacon_transport = request;
    }
    else
    {
        p.schedule.complete(p.beacon_generation, p.now64(), false, false);
        p.beacon_retry_after_ms = p.schedule.snapshot().due;
    }
}
namespace
{
template <class T>
Error page(const std::vector<T>& values, PageRequest request, T* out, std::size_t capacity, PageResult& result, std::uint64_t revision)
{
    result = {};
    if (capacity && !out) return Error::InvalidInput;
    result.total = static_cast<std::uint32_t>(values.size());
    result.revision = revision;
    const auto first = std::min<std::size_t>(request.offset, values.size());
    result.written = std::min({capacity, std::size_t(request.limit), values.size() - first});
    if (result.written) std::copy_n(values.data() + first, result.written, out);
    result.has_more = first + result.written < values.size();
    return Error::None;
}
} // namespace
Error Service::messages(const communication::ConversationKey& key, PageRequest request, MessageView* out, std::size_t capacity, PageResult& result) const
{
    result = {};
    if (capacity && !out) return Error::InvalidInput;
    result.revision = impl_->model_revision;
    const auto limit = std::min<std::size_t>(request.limit, capacity);
    for (const auto& m : impl_->inbox)
    {
        if (!equal(m.conversation, key)) continue;
        if (result.total >= request.offset && result.written < limit) out[result.written++] = m;
        ++result.total;
    }
    result.has_more = std::min(request.offset, result.total) + result.written < result.total;
    return Error::None;
}
Error Service::contacts(PageRequest request, communication::ContactView* out, std::size_t capacity, PageResult& result) const { return page(impl_->people, request, out, capacity, result, impl_->model_revision); }
Error Service::conversations(PageRequest request, ConversationView* out, std::size_t capacity, PageResult& result) const
{
    return pageConversations(impl_->inbox, impl_->model_revision, request, out, capacity, result, impl_->conversation_index);
}
Error Service::stations(PageRequest request, communication::PositionView* out, std::size_t capacity, PageResult& result) const { return page(impl_->positions, request, out, capacity, result, impl_->model_revision); }
bool Service::pollEvent(Event& out)
{
    auto& p = *impl_;
    if (!p.count) return false;
    out = p.events[p.head];
    p.head = (p.head + 1) % p.events.size();
    --p.count;
    return true;
}
} // namespace aprs::runtime
