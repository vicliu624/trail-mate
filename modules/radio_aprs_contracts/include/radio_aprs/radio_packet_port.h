#pragma once

#include "radio_aprs/communication_types.h"

namespace radio_link
{

struct ByteView
{
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
};

using SessionToken = std::uint64_t;
using RequestId = std::uint64_t;

enum class Error : std::uint8_t
{
    None,
    InvalidInput,
    Unsupported,
    BackendUnavailable,
    UnsupportedFirmware,
    AuthenticationRequired,
    TimeUnavailable,
    Busy,
    NoCapacity,
    Disconnected,
    StaleSession,
    ProtocolError,
    OutcomeUnknown,
    StorageUnavailable,
    RevisionConflict,
};

enum class Admission : std::uint8_t
{
    Rejected,
    Accepted,
    AlreadyAccepted,
};

struct SubmitResult
{
    Admission admission = Admission::Rejected;
    Error error = Error::Unsupported;
};

enum class Phase : std::uint8_t
{
    Unavailable,
    Disabled,
    Idle,
    Scanning,
    Connecting,
    Discovering,
    AwaitingTime,
    Handshaking,
    ForwardingRequested,
    Receiving,
    Suspended,
    Stopping,
    Fault,
};

enum class StopReason : std::uint8_t
{
    User,
    Disabled,
    Shutdown,
    Maintenance,
    ResourcePreemption,
    IngressLoss,
};

enum class Completeness : std::uint8_t
{
    Unknown,
    Complete,
    PossiblyTruncated,
    Truncated,
};

enum class FcsEvidence : std::uint8_t
{
    Unknown,
    CheckedByHost,
    ReportedCheckedByRadio,
};

struct FrameHandle
{
    std::uint16_t slot = 0;
    std::uint32_t generation = 0;
};

struct PeerBinding
{
    communication::Text<48> adapter_id;
    std::array<std::uint8_t, 6> address{};
    // Preserve the platform-reported public/random address type.
    std::uint8_t address_type = 0;
    bool selected = false;
};

struct PeerObservation
{
    PeerBinding peer;
    communication::Text<32> advertised_name;
    bool has_link_rssi = false;
    std::int16_t link_rssi_dbm = 0;
};

// Discovery has its own operation result; a prior connection error must not
// turn a successful empty scan into a failure.
struct DiscoverySnapshot
{
    RequestId operation = 0;
    bool active = false;
    bool complete = false;
    Error error = Error::None;
};

class IRadioPeerDiscovery
{
  public:
    virtual ~IRadioPeerDiscovery() = default;
    virtual SubmitResult requestScan(RequestId operation, std::uint32_t duration_ms) = 0;
    virtual void stopScan(RequestId operation) = 0;
    virtual bool pollPeer(PeerObservation& caller_owned) = 0;
};

struct Capabilities
{
    bool ax25_rx = false;
    bool ax25_tx = false;
    bool firmware_profile_accepted = false;
    bool hardware_qualified = false;
    bool synchronizes_radio_clock = false;
    // All lengths refer to canonical AX.25 bytes WITHOUT FCS.
    std::uint16_t max_rx_ax25_bytes = 0;
    std::uint16_t max_tx_ax25_bytes = 0;
    bool rx_at_limit_may_be_truncated = false;
};

struct RxMetadata
{
    communication::Provenance source;
    Completeness completeness = Completeness::Unknown;
    FcsEvidence fcs = FcsEvidence::Unknown;
    // BLE RSSI must never be copied into this RF signal field.
    bool has_rf_rssi = false;
    std::int16_t rf_rssi_dbm_x10 = 0;
    bool has_reported_frequency = false;
    std::uint32_t reported_frequency_hz = 0;
};

struct Snapshot
{
    SessionToken session = 0;
    Phase phase = Phase::Unavailable;
    Error error = Error::BackendUnavailable;
    Capabilities capabilities;
    bool tx_permitted = false;
    communication::Text<32> radio_model;
    communication::Text<32> firmware;
    std::uint32_t rx_frames = 0;
    std::uint32_t ingress_drops = 0;
    std::uint32_t capture_drops = 0;
};

struct TxRequest
{
    SessionToken session = 0;
    RequestId request = 0;
    std::uint32_t attempt = 0;
    // Monotonic deadline; bounded to less than half the uint32 time range.
    std::uint32_t expires_at_ms = 0;
};

enum class TxEvidence : std::uint8_t
{
    QueuedLocally,
    WrittenToDevice,
    AcceptedByRadio,
    ConfirmedOnAir,
    OutcomeUnknown,
    Failed,
};

enum class CancelResult : std::uint8_t
{
    Unsupported,
    NotFound,
    CanceledBeforeWrite,
    AlreadySubmitted,
    StaleSession,
};

struct StateChanged
{
    Phase phase = Phase::Unavailable;
    Error reason = Error::None;
};
struct CapabilitiesChanged
{
    Capabilities value;
};
struct RxFrame
{
    FrameHandle frame;
    RxMetadata metadata;
};
struct TxProgress
{
    RequestId request = 0;
    std::uint32_t attempt = 0;
    TxEvidence evidence = TxEvidence::OutcomeUnknown;
    Error error = Error::None;
};
struct Loss
{
    bool protocol_ingress = false;
    std::uint32_t dropped = 0;
};
struct Quiesced
{
    StopReason reason = StopReason::User;
};
struct Event
{
    SessionToken session = 0;
    std::variant<StateChanged, CapabilitiesChanged, RxFrame, TxProgress, Loss, Quiesced> value;
};

class IRadioPacketPort
{
  public:
    virtual ~IRadioPacketPort() = default;
    virtual void snapshot(Snapshot& caller_owned) const = 0;
    virtual SubmitResult requestConnect(const PeerBinding& peer, SessionToken session) = 0;
    virtual void requestDisconnect(SessionToken session, StopReason reason) = 0;
    // Admission copies the complete canonical input before returning Accepted.
    // No view may be retained. Same request/attempt cannot transmit twice.
    virtual SubmitResult submitAx25(const TxRequest& request, ByteView without_fcs) = 0;
    virtual CancelResult cancelTx(SessionToken session, RequestId request) = 0;
    virtual bool pollEvent(Event& caller_owned) = 0;
    // A successful borrow remains valid until release, including across stop.
    // Failed borrow clears out. One successful release per admitted RX handle.
    virtual bool borrowRxFrame(FrameHandle handle, ByteView& out) const = 0;
    virtual void releaseRxFrame(FrameHandle handle) = 0;
};

} // namespace radio_link
