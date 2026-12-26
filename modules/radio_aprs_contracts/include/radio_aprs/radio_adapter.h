#pragma once

#include "radio_aprs/radio_packet_port.h"

namespace radio_link
{

struct DriverDescriptor
{
    communication::Text<48> id;
    communication::Text<32> display_name;
    std::uint16_t interface_version = 1;
    bool compiled = false;
    bool requires_ble_central = true;
};

struct AcceptedTime
{
    bool available = false;
    std::uint64_t epoch_seconds = 0;
};

class IRadioClock
{
  public:
    virtual ~IRadioClock() = default;
    virtual std::uint32_t monotonicMs() const = 0;
    virtual AcceptedTime acceptedUtc() const = 0;
};

struct GattEndpoint
{
    // Canonical UUID octets in displayed/network order; SDK converts internally.
    std::array<std::uint8_t, 16> service_uuid{};
    std::array<std::uint8_t, 16> characteristic_uuid{};
};

enum class BleWriteMode : std::uint8_t
{
    WithResponse,
    WithoutResponse,
};

struct BleEventView;

class IBleCentralPort
{
  public:
    virtual ~IBleCentralPort() = default;
    // All operations are asynchronous; completion carries session + operation ID.
    virtual SubmitResult scan(SessionToken scan_session, RequestId operation, std::uint32_t duration_ms) = 0;
    virtual void stopScan(SessionToken scan_session, RequestId operation) = 0;
    virtual SubmitResult connect(const PeerBinding& peer, SessionToken session, RequestId operation) = 0;
    virtual SubmitResult discover(SessionToken session, RequestId operation) = 0;
    virtual SubmitResult subscribe(SessionToken session, RequestId operation, const GattEndpoint& endpoint) = 0;
    // Copies bytes before admission; backend handles negotiated MTU and pacing.
    virtual SubmitResult write(SessionToken session, RequestId operation, const GattEndpoint& endpoint, ByteView bytes, BleWriteMode mode) = 0;
    virtual void disconnect(SessionToken session) = 0;
    // Single worker consumer. Returned bytes remain valid until the next poll;
    // a backend callback/disconnect must not overwrite that borrowed slot.
    virtual bool pollEvent(BleEventView& caller_owned) = 0;
};

enum class BleEventKind : std::uint8_t
{
    PeerDiscovered,
    ScanComplete,
    Connected,
    Disconnected,
    EndpointDiscovered,
    DiscoveryComplete,
    SubscriptionComplete,
    WriteComplete,
    Notification,
    IngressLoss,
    Failed,
};

struct GattProperties
{
    bool write = false;
    bool write_without_response = false;
    bool notify = false;
    bool indicate = false;
};

struct BleEventView
{
    SessionToken session = 0;
    RequestId operation = 0;
    BleEventKind kind = BleEventKind::Failed;
    Error error = Error::None;
    GattEndpoint endpoint;
    GattProperties properties;
    PeerObservation peer;
    std::uint16_t negotiated_mtu = 0;
    std::uint64_t captured_at_us = 0;
    // Callback/worker-scoped view, valid only during onBleEvent.
    ByteView bytes;
};

struct DiagnosticChunkView
{
    SessionToken session = 0;
    std::uint64_t sequence = 0;
    std::uint64_t captured_at_us = 0;
    GattEndpoint endpoint;
    ByteView bytes;
};

class IRadioDiagnosticSink
{
  public:
    virtual ~IRadioDiagnosticSink() = default;
    // Nonblocking, copies before returning; false means evidence was dropped.
    virtual bool tryRecord(const DiagnosticChunkView& chunk) = 0;
};

class IRadioAdapter
{
  public:
    virtual ~IRadioAdapter() = default;
    virtual void describe(DriverDescriptor& caller_owned) const = 0;
    virtual void capabilities(Capabilities& caller_owned) const = 0;
    virtual SubmitResult start(const PeerBinding& peer, SessionToken session) = 0;
    virtual void stop(SessionToken session, StopReason reason) = 0;
    virtual void tick(std::uint32_t now_ms, std::uint16_t work_budget) = 0;
    virtual void onBleEvent(const BleEventView& event) = 0;
    // Returned packet port must outlive retained RX handles and quiescence.
    virtual IRadioPacketPort& packetPort() = 0;
};

class IRadioAdapterRegistry
{
  public:
    virtual ~IRadioAdapterRegistry() = default;
    virtual std::size_t count() const = 0;
    virtual bool describe(std::size_t index, DriverDescriptor& caller_owned) const = 0;
    // Registry retains ownership; no native dynamic loading or global BLE init.
    virtual IRadioAdapter* find(const communication::Text<48>& id) = 0;
};

struct RadioLinkSettings
{
    std::uint16_t schema_version = 1;
    bool enabled = false;
    bool reconnect_selected_peer = false;
    PeerBinding peer;
};

} // namespace radio_link
