#include "platform/linux/aprs_file_store.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#if defined(_MSC_VER)
#include <crtdbg.h>
#endif

using platform::linux_runtime::AprsFileStore;
using radio_link::Error;
void testFactoryReset(const std::filesystem::path& root);
int main(int argc, char** argv)
{
#if defined(_MSC_VER)
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    assert(argc == 2);
    testFactoryReset(std::filesystem::path(argv[1]));
    const auto directory = std::filesystem::path(argv[1]) / ("store-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    {
        AprsFileStore store(directory.string());
        std::size_t stored_messages = 99, stored_contacts = 99;
        assert(store.sizes(stored_messages, stored_contacts) == Error::StorageUnavailable);
        assert(stored_messages == 0 && stored_contacts == 0);
        assert(store.initialize() == Error::None);
        assert(store.sizes(stored_messages, stored_contacts) == Error::None);
        assert(stored_messages == 0 && stored_contacts == 0);
        AprsFileStore duplicate(directory.string());
        assert(duplicate.initialize() == Error::Busy);
        aprs::Settings settings;
        std::uint64_t revision = 100;
        assert(store.load(settings, revision) == Error::None);
        assert(revision == 0 && !settings.enabled);
        settings.local_station.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
        settings.local_station.callsign.size = 6;
        settings.local_station.ssid = 9;
        settings.position.saved[9].name.bytes[0] = 'X';
        settings.position.saved[9].name.size = 1;
        settings.position.saved[9].location.configured = true;
        settings.position.saved[9].location.latitude = -30.123456;
        settings.position.saved[9].location.longitude = 120.234567;
        settings.beacon.smart_profiles[2].turn_slope = 13.2;
        settings.messages.bulletin_group_count = 8;
        settings.notifications.report_popup_mask = 0x6f;
        assert(store.compareExchange(0, settings, revision) == Error::None && revision == 1);
        auto actual = aprs::Settings{};
        assert(store.load(actual, revision) == Error::None);
        assert(actual.local_station.ssid == 9 && actual.position.saved[9].location.latitude == -30.123456 && actual.beacon.smart_profiles[2].turn_slope == 13.2 && actual.notifications.report_popup_mask == 0x6f);
        revision = 888;
        assert(store.compareExchange(0, settings, revision) == Error::RevisionConflict && revision == 888);
        radio_link::RadioLinkSettings radio;
        radio.enabled = true;
        radio.peer.selected = true;
        radio.peer.address = {1, 2, 3, 4, 5, 6};
        assert(store.compareExchange(0, radio, revision) == Error::None);
        aprs::MessageView message;
        communication::AprsStationId local, peer;
        local.callsign.bytes[0] = 'A';
        local.callsign.size = 1;
        peer.callsign.bytes[0] = 'B';
        peer.callsign.size = 1;
        message.conversation.local = {communication::Protocol::Aprs, local};
        message.conversation.peer = {communication::Protocol::Aprs, peer};
        message.sender = message.conversation.peer;
        message.state = aprs::MessageState::Incoming;
        message.text.bytes[0] = 'x';
        message.text.size = 1;
        assert(store.append(message) == Error::None && message.local_id == 1);
        assert(store.sizes(stored_messages, stored_contacts) == Error::None && stored_messages == 1 && stored_contacts == 0);
        message.unread = true;
        assert(store.replace(message) == Error::None);
    }
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None);
        std::size_t count = 0;
        aprs::MessageView messages[3];
        assert(store.recent(messages, 3, count) == Error::None && count == 1 && messages[0].unread);
        auto next = messages[0];
        assert(store.append(next) == Error::None && next.local_id == 2);
        auto outbound = next;
        outbound.local_id = 0;
        outbound.unread = false;
        outbound.outgoing = true;
        outbound.state = aprs::MessageState::Queued;
        outbound.sender = outbound.conversation.local;
        const auto obstacle = directory / "messages.bin.pending";
        assert(std::filesystem::create_directory(obstacle));
        assert(store.append(outbound, true) == Error::StorageUnavailable);
        assert(!outbound.local_id && !outbound.aprs_message_id.size);
        assert(store.recent(messages, 3, count) == Error::None && count == 2);
        assert(std::filesystem::remove(obstacle));
        assert(store.append(outbound, true) == Error::None && outbound.local_id == 3);
        assert(outbound.aprs_message_id.size == 5 && !std::memcmp(outbound.aprs_message_id.bytes.data(), "00003", 5));
    }
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None);
        std::size_t count = 0;
        aprs::MessageView messages[3];
        assert(store.recent(messages, 3, count) == Error::None && count == 3);
        assert(!messages[0].aprs_message_id.size && !messages[1].aprs_message_id.size);
        assert(messages[2].local_id == 3 && messages[2].aprs_message_id.size == 5);
        assert(!std::memcmp(messages[2].aprs_message_id.bytes.data(), "00003", 5));
        radio_link::RadioLinkSettings radio;
        std::uint64_t revision = 0;
        assert(store.load(radio, revision) == Error::None && radio.peer.address[5] == 6 && revision == 1);
        const auto filename = directory / "settings.bin";
        std::fstream corrupted(filename, std::ios::binary | std::ios::in | std::ios::out);
        corrupted.seekp(20);
        char bad = 0x7f;
        corrupted.write(&bad, 1);
        corrupted.close();
        aprs::Settings unchanged;
        unchanged.local_station.ssid = 12;
        revision = 777;
        assert(store.load(unchanged, revision) == Error::StorageUnavailable);
        assert(unchanged.local_station.ssid == 12 && revision == 777);
    }
    std::cout << "Explicit settings codec, revision conflicts, single-writer lock, journal restart IDs, corruption rejection and untouched outputs passed\n";
}
