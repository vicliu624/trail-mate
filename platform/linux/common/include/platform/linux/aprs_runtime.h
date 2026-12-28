#pragma once

#include "aprs_runtime/local_fix.h"
#include "platform/linux/aprs_notification.h"
#include "radio_aprs/aprs_service.h"
#include <memory>
#include <string>
#include <vector>

namespace platform::linux_runtime
{
// One idempotent lease per owner. Display sleep is deliberately not an owner.
enum class AprsSuspendSource : std::uint8_t
{
    Maintenance,
    Realtime,
    SystemSleep
};
// Linux application composition owns this facade. UI methods never perform
// Bluetooth, filesystem or protocol work; all requests enter a bounded worker.
class LinuxAprsRuntime final : public aprs::IAprsService
{
  public:
    explicit LinuxAprsRuntime(std::string state_directory, std::array<std::uint8_t, 16> reset_token = {});
    ~LinuxAprsRuntime() override;
    void start();
    void stop();
    // Independent of persisted settings and command-ring capacity. Completion
    // is observed as Suspended after pending transport shutdown has completed.
    // May be set before start; each source releases only its own hold.
    radio_link::Error setSuspended(AprsSuspendSource source, bool suspended);
    void snapshotRadio(radio_link::Snapshot&) const;
    void snapshotDiscovery(radio_link::DiscoverySnapshot&) const;
    void radioSettings(radio_link::RadioLinkSettings&, std::uint64_t&) const;
    radio_link::SubmitResult replaceRadioSettings(radio_link::RequestId, std::uint64_t, const radio_link::RadioLinkSettings&);
    radio_link::SubmitResult scan(radio_link::RequestId, std::uint32_t duration_ms = 10000);
    std::vector<radio_link::PeerObservation> peers() const;
    radio_link::SubmitResult connect(radio_link::RequestId);
    radio_link::SubmitResult disconnect(radio_link::RequestId);
    std::string diagnosticPath() const;
    bool pollNotification(AprsNotification&);
    std::uint64_t notificationDrops() const;
    void observeLocalFix(const communication::PositionView&);
    void observeLocalFix(const ::aprs::runtime::LocalFix&);
    void snapshot(aprs::Snapshot&) const override;
    radio_link::Error messages(const communication::ConversationKey&, aprs::PageRequest, aprs::MessageView*, std::size_t, aprs::PageResult&) const override;
    radio_link::Error conversations(aprs::PageRequest, aprs::ConversationView*, std::size_t, aprs::PageResult&) const override;
    radio_link::Error contacts(aprs::PageRequest, communication::ContactView*, std::size_t, aprs::PageResult&) const override;
    radio_link::Error findContact(const communication::AprsStationId&, communication::ContactView&) const override;
    radio_link::Error stations(aprs::PageRequest, communication::PositionView*, std::size_t, aprs::PageResult&) const override;
    radio_link::Error settings(aprs::Settings&, std::uint64_t&) const override;
    radio_link::SubmitResult requestMessage(const aprs::MessageRequest&) override;
    radio_link::SubmitResult requestContactUpdate(radio_link::RequestId, const communication::ContactView&) override;
    radio_link::SubmitResult requestMarkRead(radio_link::RequestId, const communication::ConversationKey&, aprs::LocalMessageId through = UINT64_MAX) override;
    bool takeMessageResult(radio_link::RequestId, aprs::MessageStateChanged&) override;
    bool takeReadResult(radio_link::RequestId, radio_link::Error&) override;
    radio_link::SubmitResult cancelMessage(radio_link::RequestId, aprs::LocalMessageId) override;
    radio_link::SubmitResult requestBeacon(radio_link::RequestId) override;
    radio_link::Error validateSettings(const aprs::Settings&, aprs::SettingsIssue&) const override;
    radio_link::SubmitResult requestSettingsReplace(radio_link::RequestId, std::uint64_t, const aprs::Settings&) override;
    bool pollEvent(aprs::Event&) override;
#if defined(TRAIL_MATE_APRS_RUNTIME_TESTING)
    struct ProjectionStats
    {
        std::uint64_t ticks = 0, models = 0, settings = 0;
        std::size_t staging_bytes = 0, published_bytes = 0;
    };
    ProjectionStats projectionStats() const;
#endif

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace platform::linux_runtime
