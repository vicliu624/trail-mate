#include "radio_uvk10pro/k10_adapter.h"
#include <algorithm>
#include <string_view>

namespace radio_link::k10
{
namespace
{
template <std::size_t N>
void text(communication::Text<N>& out, std::string_view value)
{
    out = {};
    out.size = static_cast<std::uint16_t>(std::min(N, value.size()));
    std::copy_n(value.data(), out.size, out.bytes.data());
}
std::array<std::uint8_t, 16> uuid(std::uint16_t short_id)
{
    return {0, 0, static_cast<std::uint8_t>(short_id >> 8), static_cast<std::uint8_t>(short_id), 0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5f, 0x9b, 0x34, 0xfb};
}
bool expired(std::uint32_t now, std::uint32_t deadline) { return static_cast<std::int32_t>(now - deadline) >= 0; }
constexpr SubmitResult accepted{Admission::Accepted, Error::None};
SubmitResult rejected(Error e) { return {Admission::Rejected, e}; }
} // namespace

Adapter::Adapter(IBleCentralPort& ble, IRadioClock& clock, std::uint64_t boot_id, std::uint32_t magic, IRadioDiagnosticSink* diagnostics)
    : ble_(ble), clock_(clock), diagnostics_(diagnostics), boot_id_(boot_id), magic_(magic)
{
    state_.phase = Phase::Disabled;
    state_.error = Error::None;
    state_.capabilities.synchronizes_radio_clock = true;
    state_.capabilities.max_rx_ax25_bytes = 128;
    state_.capabilities.max_tx_ax25_bytes = 126;
    state_.capabilities.rx_at_limit_may_be_truncated = true;
    text(state_.radio_model, "UV-K10 Pro");
}
void Adapter::describe(DriverDescriptor& out) const
{
    out = {};
    text(out.id, "radio.uvk10pro");
    text(out.display_name, "UV-K10 Pro");
    out.compiled = true;
}
void Adapter::capabilities(Capabilities& out) const { out = state_.capabilities; }
void Adapter::emit(const Event& event)
{
    if (count_ == events_.size())
    {
        ++state_.ingress_drops;
        return;
    }
    events_[(head_ + count_) % events_.size()] = event;
    ++count_;
}
void Adapter::phase(Phase value, Error error)
{
    state_.phase = value;
    state_.error = error;
    emit({state_.session, StateChanged{value, error}});
}
void Adapter::fault(Error error)
{
    if (tx_pending_) txResult(tx_written_ ? TxEvidence::OutcomeUnknown : TxEvidence::Failed, error);
    stream_.reset();
    phase(Phase::Fault, error);
    if (!stopping_)
    {
        stopping_ = true;
        stop_reason_ = StopReason::IngressLoss;
        ble_.disconnect(state_.session);
    }
}
SubmitResult Adapter::start(const PeerBinding& peer, SessionToken session)
{
    if (!session || !peer.selected || peer.adapter_id.size != std::string_view("radio.uvk10pro").size() || std::string_view(peer.adapter_id.bytes.data(), peer.adapter_id.size) != "radio.uvk10pro") return rejected(Error::InvalidInput);
    if (stopping_ || (state_.phase != Phase::Disabled && state_.phase != Phase::Idle && state_.phase != Phase::Fault)) return rejected(Error::Busy);
    if (session == state_.session) return rejected(Error::StaleSession);
    state_.session = session;
    state_.firmware = {};
    state_.capabilities.firmware_profile_accepted = false;
    state_.capabilities.ax25_rx = state_.capabilities.ax25_tx = false;
    have_write_ = have_notify_ = false;
    stream_.reset();
    tx_size_ = 0;
    receipt_count_ = receipt_head_ = 0;
    retired_request_floor_ = 0;
    tx_pending_ = tx_written_ = false;
    write_pending_ = handshake_valid_ = tx_response_seen_ = false;
    pending_operation_ = ++operation_;
    const auto result = ble_.connect(peer, session, pending_operation_);
    if (result.admission == Admission::Rejected)
    {
        phase(Phase::Fault, result.error);
        return result;
    }
    deadline_ = clock_.monotonicMs() + 15000;
    phase(Phase::Connecting);
    return accepted;
}
void Adapter::stop(SessionToken session, StopReason reason)
{
    if (!session || session != state_.session || stopping_) return;
    stopping_ = true;
    stop_reason_ = reason;
    stream_.reset();
    if (tx_pending_) txResult(tx_written_ ? TxEvidence::OutcomeUnknown : TxEvidence::Failed, Error::Disconnected);
    phase(Phase::Stopping);
    ble_.disconnect(session);
}
bool Adapter::send(std::uint16_t type, ByteView payload)
{
    const auto size = encode(type, payload, outgoing_.data(), outgoing_.size());
    if (!size)
    {
        fault(Error::InvalidInput);
        return false;
    }
    pending_operation_ = ++operation_;
    const auto result = ble_.write(state_.session, pending_operation_, write_, {outgoing_.data(), size}, write_mode_);
    if (result.admission == Admission::Rejected)
    {
        fault(result.error);
        return false;
    }
    write_pending_ = true;
    write_type_ = type;
    deadline_ = clock_.monotonicMs() + 10000;
    return true;
}
void Adapter::handshake()
{
    const auto time = clock_.acceptedUtc();
    if (!time.available || time.epoch_seconds < 946684800 || time.epoch_seconds > UINT32_MAX)
    {
        if (state_.phase != Phase::AwaitingTime) phase(Phase::AwaitingTime, Error::TimeUnavailable);
        return;
    }
    std::array<std::uint8_t, 24> payload{};
    put32(payload.data(), magic_ ^ static_cast<std::uint32_t>(state_.session));
    put32(payload.data() + 4, static_cast<std::uint32_t>(time.epoch_seconds));
    phase(Phase::Handshaking);
    send(0x02bc, {payload.data(), payload.size()});
}
void Adapter::forwarding()
{
    if (!handshake_valid_ || write_pending_) return;
    const std::uint8_t enable = 1;
    if (send(0x0323, {&enable, 1})) phase(Phase::ForwardingRequested);
}
void Adapter::tick(std::uint32_t now, std::uint16_t budget)
{
    BleEventView event;
    while (budget-- && ble_.pollEvent(event)) onBleEvent(event);
    if (stopping_) return;
    if (state_.phase == Phase::AwaitingTime)
    {
        if (clock_.acceptedUtc().available) handshake();
        return;
    }
    if ((state_.phase == Phase::Connecting || state_.phase == Phase::Discovering || state_.phase == Phase::Handshaking || tx_pending_) && expired(now, deadline_)) fault(tx_written_ ? Error::OutcomeUnknown : Error::Disconnected);
}
void Adapter::onBleEvent(const BleEventView& event)
{
    if (event.session != state_.session || !state_.session) return;
    if (event.kind == BleEventKind::Disconnected)
    {
        if (tx_pending_) txResult(tx_written_ ? TxEvidence::OutcomeUnknown : TxEvidence::Failed, Error::Disconnected);
        stream_.reset();
        const bool faulted = state_.phase == Phase::Fault;
        if (!faulted) phase(stopping_ ? Phase::Disabled : Phase::Idle);
        stopping_ = false;
        write_pending_ = handshake_valid_ = tx_response_seen_ = false;
        emit({state_.session, Quiesced{stop_reason_}});
        return;
    }
    if (stopping_) return;
    if (event.kind == BleEventKind::IngressLoss)
    {
        ++state_.ingress_drops;
        emit({state_.session, Loss{true, 1}});
        fault(Error::NoCapacity);
        return;
    }
    if (event.kind == BleEventKind::Failed)
    {
        fault(event.error);
        return;
    }
    if (event.kind == BleEventKind::Connected && state_.phase == Phase::Connecting && event.operation == pending_operation_)
    {
        // Cold BlueZ service resolution can exceed ten seconds on the target.
        // Start a separate bounded discovery budget after link establishment.
        deadline_ = clock_.monotonicMs() + 35000;
        phase(Phase::Discovering);
        pending_operation_ = ++operation_;
        const auto r = ble_.discover(state_.session, pending_operation_);
        if (r.admission == Admission::Rejected) fault(r.error);
        return;
    }
    if (event.kind == BleEventKind::EndpointDiscovered && state_.phase == Phase::Discovering && event.operation == pending_operation_)
    {
        if (event.endpoint.service_uuid != uuid(0xff12)) return;
        if (event.endpoint.characteristic_uuid == uuid(0xfff2) && (event.properties.write || event.properties.write_without_response))
        {
            write_ = event.endpoint;
            have_write_ = true;
            write_mode_ = event.properties.write ? BleWriteMode::WithResponse : BleWriteMode::WithoutResponse;
        }
        if (event.endpoint.characteristic_uuid == uuid(0xfff3) && (event.properties.notify || event.properties.indicate))
        {
            notify_ = event.endpoint;
            have_notify_ = true;
        }
        return;
    }
    if (event.kind == BleEventKind::DiscoveryComplete && state_.phase == Phase::Discovering && event.operation == pending_operation_)
    {
        if (!have_write_ || !have_notify_)
        {
            fault(Error::Unsupported);
            return;
        }
        pending_operation_ = ++operation_;
        const auto r = ble_.subscribe(state_.session, pending_operation_, notify_);
        if (r.admission == Admission::Rejected) fault(r.error);
        return;
    }
    if (event.kind == BleEventKind::SubscriptionComplete && state_.phase == Phase::Discovering && event.operation == pending_operation_)
    {
        handshake();
        return;
    }
    if (event.kind == BleEventKind::WriteComplete && event.operation == pending_operation_)
    {
        write_pending_ = false;
        if (write_type_ == 0x02bc) forwarding();
        else if (write_type_ == 0x02dd && tx_pending_)
        {
            tx_written_ = true;
            emit({state_.session, TxProgress{tx_.request, tx_.attempt, TxEvidence::WrittenToDevice, Error::None}});
            if (tx_response_seen_) txResult(tx_response_error_ == Error::None ? TxEvidence::AcceptedByRadio : TxEvidence::Failed, tx_response_error_);
        }
        return;
    }
    if (event.kind != BleEventKind::Notification || event.endpoint.characteristic_uuid != notify_.characteristic_uuid || event.endpoint.service_uuid != notify_.service_uuid) return;
    if (diagnostics_ && !diagnostics_->tryRecord({state_.session, ++sequence_, event.captured_at_us, event.endpoint, event.bytes})) ++state_.capture_drops;
    stream_.feed(event.bytes, [this](Frame f)
                 { frame(f); });
}
void Adapter::frame(Frame f)
{
    if (f.type == 0x02bd && state_.phase == Phase::Handshaking)
    {
        if (f.payload.size < 52)
        {
            fault(Error::ProtocolError);
            return;
        }
        if (f.payload.data[16] || f.payload.data[17])
        {
            fault(Error::AuthenticationRequired);
            return;
        }
        std::size_t length = 0;
        while (length < 16 && f.payload.data[length]) ++length;
        const std::string_view version(reinterpret_cast<const char*>(f.payload.data), length);
        text(state_.firmware, version);
        if (version.find("8.01.49") == std::string_view::npos)
        {
            fault(Error::UnsupportedFirmware);
            return;
        }
        state_.capabilities.firmware_profile_accepted = true;
        state_.capabilities.ax25_rx = state_.capabilities.ax25_tx = true;
        emit({state_.session, CapabilitiesChanged{state_.capabilities}});
        handshake_valid_ = true;
        forwarding();
        return;
    }
    if (f.type == 0x02de && tx_pending_)
    {
        if (f.payload.size < 1)
        {
            fault(Error::ProtocolError);
            return;
        }
        tx_response_seen_ = true;
        tx_response_error_ = f.payload.data[0] == 0 ? Error::None : Error::ProtocolError;
        if (!write_pending_) txResult(tx_response_error_ == Error::None ? TxEvidence::AcceptedByRadio : TxEvidence::Failed, tx_response_error_);
        return;
    }
    if (f.type != 0x02e1 || (state_.phase != Phase::ForwardingRequested && state_.phase != Phase::Receiving)) return;
    if (f.payload.size != 132)
    {
        ++state_.ingress_drops;
        return;
    }
    const auto n = read16(f.payload.data);
    if (!n || n > 128)
    {
        ++state_.ingress_drops;
        return;
    }
    if (count_ >= events_.size() - 4)
    {
        ++state_.ingress_drops;
        return;
    }
    for (std::size_t i = 0; i < frames_.size(); ++i)
    {
        auto& slot = frames_[i];
        if (slot.held) continue;
        slot.held = true;
        slot.size = n;
        if (++slot.generation == 0) ++slot.generation;
        std::copy_n(f.payload.data + 4, n, slot.data.data());
        RxMetadata metadata;
        metadata.completeness = n == 128 ? Completeness::PossiblyTruncated : Completeness::Complete;
        metadata.fcs = FcsEvidence::ReportedCheckedByRadio;
        metadata.source.protocol = communication::Protocol::Aprs;
        metadata.source.domain = communication::IngressDomain::Radio;
        metadata.source.bearer = communication::Bearer::BleGatt;
        metadata.source.session = state_.session;
        metadata.source.boot_id = boot_id_;
        metadata.source.observed_at_ms = clock_.monotonicMs();
        const auto time = clock_.acceptedUtc();
        metadata.source.has_epoch = time.available;
        metadata.source.epoch_seconds = time.epoch_seconds;
        ++state_.rx_frames;
        emit({state_.session, RxFrame{{static_cast<std::uint16_t>(i), slot.generation}, metadata}});
        if (state_.phase != Phase::Receiving) phase(Phase::Receiving);
        return;
    }
    ++state_.ingress_drops;
    emit({state_.session, Loss{false, 1}});
}
SubmitResult Adapter::submitAx25(const TxRequest& request, ByteView bytes)
{
    if (request.session != state_.session) return rejected(Error::StaleSession);
    if (!tx_enabled_ || !state_.capabilities.ax25_tx) return rejected(Error::Unsupported);
    if (state_.phase != Phase::Receiving && state_.phase != Phase::ForwardingRequested) return rejected(Error::Disconnected);
    if (!request.request || !request.attempt || !bytes.data || !bytes.size || bytes.size > 126 || expired(clock_.monotonicMs(), request.expires_at_ms)) return rejected(Error::InvalidInput);
    for (std::size_t i = 0; i < receipt_count_; ++i)
    {
        const auto& receipt = receipts_[i];
        if (request.request == receipt.request.request && request.attempt == receipt.request.attempt)
            return receipt.size == bytes.size && std::equal(bytes.data, bytes.data + bytes.size, receipt.bytes.data()) ? SubmitResult{Admission::AlreadyAccepted, Error::None} : rejected(Error::InvalidInput);
    }
    if (tx_pending_ || write_pending_) return rejected(Error::Busy);
    if (request.request <= retired_request_floor_) return rejected(Error::InvalidInput);
    tx_ = request;
    tx_size_ = bytes.size;
    std::copy_n(bytes.data, bytes.size, tx_bytes_.data());
    std::array<std::uint8_t, 132> payload{};
    put16(payload.data(), static_cast<std::uint16_t>(bytes.size + 2));
    std::copy_n(bytes.data, bytes.size, payload.data() + 4);
    put16(payload.data() + 4 + bytes.size, crc(bytes));
    tx_pending_ = true;
    tx_response_seen_ = false;
    tx_written_ = false;
    emit({state_.session, TxProgress{request.request, request.attempt, TxEvidence::QueuedLocally, Error::None}});
    if (!send(0x02dd, {payload.data(), payload.size()})) return rejected(state_.error);
    tx_written_ = true;
    const auto slot = receipt_count_ < receipts_.size() ? receipt_count_++ : receipt_head_;
    auto& receipt = receipts_[slot];
    if (receipt_count_ == receipts_.size() && receipt.request.request)
    {
        retired_request_floor_ = std::max(retired_request_floor_, receipt.request.request);
        receipt_head_ = (receipt_head_ + 1) % receipts_.size();
    }
    receipt.request = request;
    receipt.size = bytes.size;
    std::copy_n(bytes.data, bytes.size, receipt.bytes.data());
    if (expired(deadline_, request.expires_at_ms)) deadline_ = request.expires_at_ms;
    return accepted;
}
void Adapter::txResult(TxEvidence evidence, Error error)
{
    emit({state_.session, TxProgress{tx_.request, tx_.attempt, evidence, error}});
    tx_pending_ = false;
}
CancelResult Adapter::cancelTx(SessionToken session, RequestId request)
{
    if (session != state_.session) return CancelResult::StaleSession;
    return request == tx_.request ? CancelResult::AlreadySubmitted : CancelResult::NotFound;
}
bool Adapter::pollEvent(Event& out)
{
    if (!count_) return false;
    out = events_[head_];
    head_ = (head_ + 1) % events_.size();
    --count_;
    return true;
}
bool Adapter::borrowRxFrame(FrameHandle handle, ByteView& out) const
{
    out = {};
    if (handle.slot >= frames_.size()) return false;
    const auto& slot = frames_[handle.slot];
    if (!slot.held || slot.generation != handle.generation) return false;
    out = {slot.data.data(), slot.size};
    return true;
}
void Adapter::releaseRxFrame(FrameHandle handle)
{
    if (handle.slot < frames_.size())
    {
        auto& slot = frames_[handle.slot];
        if (slot.generation == handle.generation) slot.held = false;
    }
}
} // namespace radio_link::k10
