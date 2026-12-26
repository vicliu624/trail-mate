#pragma once

#include "radio_uvk10pro/k8_codec.h"

namespace radio_link::k10
{
// Single-worker ownership. Backend events and public operations run on that worker.
// RX slots outlive stop/reconnect until their owning consumer releases each handle.
class Adapter final : public IRadioAdapter, public IRadioPacketPort
{
  public:
    Adapter(IBleCentralPort& ble, IRadioClock& clock, std::uint64_t boot_id,
            std::uint32_t handshake_magic, IRadioDiagnosticSink* diagnostics = nullptr);
    void describe(DriverDescriptor& out) const override;
    void capabilities(Capabilities& out) const override;
    SubmitResult start(const PeerBinding& peer, SessionToken session) override;
    void stop(SessionToken session, StopReason reason) override;
    void tick(std::uint32_t now_ms, std::uint16_t work_budget) override;
    void onBleEvent(const BleEventView& event) override;
    IRadioPacketPort& packetPort() override { return *this; }
    void snapshot(Snapshot& out) const override { out = state_; }
    SubmitResult requestConnect(const PeerBinding& peer, SessionToken session) override { return start(peer, session); }
    void requestDisconnect(SessionToken session, StopReason reason) override { stop(session, reason); }
    SubmitResult submitAx25(const TxRequest& request, ByteView bytes) override;
    CancelResult cancelTx(SessionToken session, RequestId request) override;
    bool pollEvent(Event& out) override;
    bool borrowRxFrame(FrameHandle handle, ByteView& out) const override;
    void releaseRxFrame(FrameHandle handle) override;
    // Runtime permission is independent of firmware support. Hardware remains
    // explicitly unqualified until physical RF acceptance; default is RX only.
    void setTransmitPermission(bool enabled)
    {
        tx_enabled_ = enabled;
        state_.tx_permitted = enabled;
    }

  private:
    struct Slot
    {
        std::array<std::uint8_t, 128> data{};
        std::uint16_t size = 0;
        std::uint32_t generation = 0;
        bool held = false;
    };
    IBleCentralPort& ble_;
    IRadioClock& clock_;
    IRadioDiagnosticSink* diagnostics_;
    std::uint64_t boot_id_, sequence_ = 0;
    std::uint32_t magic_, deadline_ = 0;
    RequestId operation_ = 0, pending_operation_ = 0;
    Snapshot state_;
    GattEndpoint write_, notify_;
    BleWriteMode write_mode_ = BleWriteMode::WithResponse;
    bool have_write_ = false, have_notify_ = false, stopping_ = false, tx_enabled_ = false;
    StopReason stop_reason_ = StopReason::User;
    Stream stream_;
    std::array<Slot, 8> frames_{};
    std::array<Event, 64> events_{};
    std::size_t head_ = 0, count_ = 0;
    std::array<std::uint8_t, 144> outgoing_{};
    TxRequest tx_{};
    std::array<std::uint8_t, 126> tx_bytes_{};
    std::size_t tx_size_ = 0;
    bool tx_pending_ = false, tx_written_ = false;
    bool write_pending_ = false, handshake_valid_ = false, tx_response_seen_ = false;
    std::uint16_t write_type_ = 0;
    Error tx_response_error_ = Error::None;
    struct Receipt
    {
        TxRequest request;
        std::array<std::uint8_t, 126> bytes{};
        std::size_t size = 0;
    };
    std::array<Receipt, 32> receipts_{};
    std::size_t receipt_count_ = 0;
    std::size_t receipt_head_ = 0;
    RequestId retired_request_floor_ = 0;
    void emit(const Event& event);
    void phase(Phase phase, Error error = Error::None);
    void fault(Error error);
    void handshake();
    void forwarding();
    void frame(Frame frame);
    bool send(std::uint16_t type, ByteView payload);
    void txResult(TxEvidence evidence, Error error);
};
} // namespace radio_link::k10
