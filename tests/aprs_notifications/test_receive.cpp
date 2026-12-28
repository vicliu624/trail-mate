#include "aprs_runtime/service.h"
#include "platform/linux/aprs_file_store.h"
#include "platform/linux/aprs_notification.h"
#include "weave/protocol.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace radio_link;
using namespace platform::linux_runtime;
void check(bool condition, const char* error)
{
    if (!condition) throw std::runtime_error(error);
}
struct Clock final : IRadioClock
{
    std::uint32_t monotonicMs() const override { return 1000; }
    AcceptedTime acceptedUtc() const override { return {}; }
};
struct Radio final : IRadioPacketPort
{
    std::array<std::uint8_t, 332> frame{};
    std::size_t size = 0;
    bool pending = false;
    unsigned releases = 0, submissions = 0;
    void snapshot(Snapshot& value) const override
    {
        value = {};
        value.session = 1;
        value.phase = Phase::Receiving;
        value.error = Error::None;
    }
    SubmitResult requestConnect(const PeerBinding&, SessionToken) override { return {}; }
    void requestDisconnect(SessionToken, StopReason) override {}
    SubmitResult submitAx25(const TxRequest&, ByteView) override
    {
        ++submissions;
        return {};
    }
    CancelResult cancelTx(SessionToken, RequestId) override { return CancelResult::NotFound; }
    bool pollEvent(Event& event) override
    {
        if (!pending) return false;
        pending = false;
        RxMetadata metadata;
        metadata.completeness = Completeness::Complete;
        metadata.fcs = FcsEvidence::ReportedCheckedByRadio;
        metadata.source.protocol = communication::Protocol::Aprs;
        metadata.source.domain = communication::IngressDomain::Radio;
        metadata.source.bearer = communication::Bearer::BleGatt;
        metadata.source.observed_at_ms = 1000;
        event = {1, RxFrame{{0, 1}, metadata}};
        return true;
    }
    bool borrowRxFrame(FrameHandle, ByteView& bytes) const override
    {
        bytes = {frame.data(), size};
        return true;
    }
    void releaseRxFrame(FrameHandle) override { ++releases; }
    void receive(const char* sender, const char* destination, std::string_view information)
    {
        weave::protocol::Ax25 packet;
        check(weave::protocol::parse_address(sender, packet.source), "Invalid fixture source");
        check(weave::protocol::parse_address(destination, packet.destination), "Invalid fixture destination");
        packet.information = {reinterpret_cast<const std::uint8_t*>(information.data()), information.size()};
        check(weave::protocol::encode_ax25(packet, frame, size) == weave::protocol::Error::None && size > 2, "AX.25 encode failed");
        size -= 2; // Canonical packet-port contract excludes the FCS.
        pending = true;
    }
};
int main(int argc, char** argv)
{
    try
    {
        check(argc == 2, "Private build directory required");
        const auto root = std::filesystem::path(argv[1]) / ("receive-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        check(std::filesystem::create_directory(root), "Fresh store required");
        AprsFileStore store(root.string());
        check(store.initialize() == Error::None, "Store initialization failed");
        aprs::Settings config;
        std::uint64_t revision = 0;
        check(store.load(config, revision) == Error::None, "Settings load failed");
        config.enabled = true;
        config.radio_tx_permitted = false;
        config.local_station.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
        config.local_station.callsign.size = 6;
        config.local_station.ssid = 0;
        config.presentation.station_category_mask = 0;
        config.presentation.destination_filter.bytes = {'O', 'T', 'H', 'E', 'R'};
        config.presentation.destination_filter.size = 5;
        config.notifications.report_popup_mask = 1u << 1;
        check(store.compareExchange(revision, config, revision) == Error::None, "Settings setup failed");
        Clock clock;
        Radio radio;
        AprsNotificationQueue queue;
        aprs::runtime::Service service(radio, clock, store, store);
        service.setIncomingObserver([](void* context, const aprs::MessageView& message, const aprs::Settings& settings,
                                       const communication::ContactView* contacts, std::size_t count)
                                    { static_cast<AprsNotificationQueue*>(context)->observe(message, settings, contacts, count); },
                                    &queue);
        check(service.initialize() == Error::None, "Service initialization failed");
        std::array<communication::ContactView, 8> contacts{};
        std::array<communication::PositionView, 8> positions{};
        std::array<aprs::MessageView, 8> messages{};
        aprs::PageResult people, stations;
        std::size_t count = 0;
        auto publish = [&]
        {
            service.tick();
            check(service.settings(config, revision) == Error::None, "Settings snapshot failed");
            check(service.contacts({0, 8}, contacts.data(), contacts.size(), people) == Error::None, "Contacts snapshot failed");
            check(service.stations({0, 8}, positions.data(), positions.size(), stations) == Error::None, "Positions snapshot failed");
            aprs::Event event;
            while (service.pollEvent(event))
                if (const auto* report = std::get_if<aprs::ReportReceived>(&event.value))
                    queue.observeReport(*report, config, contacts.data(), people.written);
            check(store.recent(messages.data(), messages.size(), count) == Error::None, "Journal read failed");
        };
        AprsNotification notice;
        radio.receive("BI8TCX-15", "TEST-1", "!4903.50N/07201.75W>Integration fixture");
        publish();
        check(queue.poll(notice) && notice.is_report && notice.report.category == 1 && notice.popup, "Position notification missing");
        check(stations.written == 1 && people.written == 1 && positions[0].valid, "Decoded read models missing");
        check(positions[0].station.protocol == communication::Protocol::Aprs &&
                  std::get<communication::AprsStationId>(positions[0].station.value).ssid == 15 &&
                  std::string_view(positions[0].destination.bytes.data(), positions[0].destination.size) == "TEST-1",
              "Typed identity or destination lost");
        contacts[0].ignored = true;
        check(service.requestContactUpdate(1, contacts[0]).admission == Admission::Accepted, "Ignore save rejected");
        radio.receive("BI8TCX-15", "TEST-1", "!4903.60N/07201.75W>Ignored fixture");
        publish();
        check(!queue.poll(notice) && stations.written == 1 && contacts[0].ignored, "Ignored report notified or observation deleted");
        radio.receive("BI8TCX-14", "TEST-1", "!4903.70N/07201.75W>Other SSID fixture");
        publish();
        check(queue.poll(notice) && stations.written == 2 && people.written == 2, "Ignore leaked to another SSID");
        radio.receive("BI8TCX-15", "APRS", ":BI8TCX   :Ignored fixture message{41");
        publish();
        check(count == 1 && !queue.poll(notice), "Ignored private message notification policy failed");
        radio.receive("BI8TCX-14", "APRS", ":BI8TCX   :Visible fixture message{42");
        publish();
        check(count == 2 && queue.poll(notice) && !notice.is_report && notice.message.unread, "Private message notification missing");
        radio.receive("BI8TCX-14", "APRS", ":BI8TCX   :Visible fixture message{42");
        publish();
        check(count == 2 && !queue.poll(notice), "Duplicate message repeated a notification");
        config.notifications.report_popup_mask = 0;
        config.notifications.report_sound_mask = 1u << 5;
        check(service.requestSettingsReplace(2, revision, config).admission == Admission::Accepted, "Report policy update failed");
        radio.receive("BI8TCX-14", "APRS", ">Status fixture");
        publish();
        check(queue.poll(notice) && notice.is_report && notice.report.category == 5 && !notice.popup && notice.sound,
              "Decoded status did not use independent sound policy");
        check(stations.written == 2 && count == 2, "Status erased existing location or message history");
        radio.receive("BI8TCX-14", "APRS", "!bad");
        publish();
        check(!queue.poll(notice), "Malformed position notified");
        check(radio.releases == 8 && radio.submissions == 0, "Frame ownership or disabled RF invariant failed");
        // A busy frequency must not turn a persisted ignore into a transient
        // peer just because the bounded heard list reached its capacity.
        for (unsigned i = 0; i < 257; ++i)
        {
            char sender[7]{};
            std::snprintf(sender, sizeof(sender), "T%05u", i);
            radio.receive(sender, "APRS", ":OTHER    :ignored destination");
            publish();
        }
        radio.receive("BI8TCX-15", "APRS", ":BI8TCX   :Still muted{43");
        publish();
        check(count == 3 && !queue.poll(notice), "Contact churn lost the ignored sender policy");
        radio.receive("BI8TCX-14", "APRS", ":BI8TCX   :Still visible{44");
        service.tick(); // No read-model publication is needed for live arrivals.
        check(queue.poll(notice) && !notice.is_report && notice.message.local_id == 4, "Arrival depended on projection refresh");
        check(!queue.poll(notice) && radio.submissions == 0, "Unexpected duplicate or RF transmission");
        std::cout << "PASS AX.25 decode -> service -> durable contacts/messages -> notification policy; RF submissions=0\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
