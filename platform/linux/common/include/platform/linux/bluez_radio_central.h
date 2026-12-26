#pragma once

#include "radio_aprs/radio_adapter.h"
#include <memory>
#include <string>

namespace platform::linux_runtime
{
struct BluezRadioOptions
{
    std::string adapter_path; // Empty requires exactly one powered controller.
    std::string bus_address;  // Empty selects the system bus; tests can isolate it.
};

// Worker-owned central/client transport. Never exports a phone GATT service.
// initialize() performs worker startup; operation methods only admit async work.
class BluezRadioCentral final : public radio_link::IBleCentralPort, public radio_link::IRadioPeerDiscovery
{
  public:
    explicit BluezRadioCentral(BluezRadioOptions options = {});
    ~BluezRadioCentral() override;
    bool initialize();
    const std::string& error() const;
    radio_link::SubmitResult scan(radio_link::SessionToken, radio_link::RequestId, std::uint32_t) override;
    void stopScan(radio_link::SessionToken, radio_link::RequestId) override;
    radio_link::SubmitResult connect(const radio_link::PeerBinding&, radio_link::SessionToken, radio_link::RequestId) override;
    radio_link::SubmitResult discover(radio_link::SessionToken, radio_link::RequestId) override;
    radio_link::SubmitResult subscribe(radio_link::SessionToken, radio_link::RequestId, const radio_link::GattEndpoint&) override;
    radio_link::SubmitResult write(radio_link::SessionToken, radio_link::RequestId, const radio_link::GattEndpoint&, radio_link::ByteView, radio_link::BleWriteMode) override;
    void disconnect(radio_link::SessionToken) override;
    bool pollEvent(radio_link::BleEventView&) override;
    radio_link::SubmitResult requestScan(radio_link::RequestId, std::uint32_t) override;
    void stopScan(radio_link::RequestId) override;
    bool pollPeer(radio_link::PeerObservation&) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace platform::linux_runtime
