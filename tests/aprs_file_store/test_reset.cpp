#include "platform/linux/aprs_file_store.h"
#include <cassert>
#include <chrono>
#include <filesystem>

void testFactoryReset(const std::filesystem::path& root)
{
    using platform::linux_runtime::AprsFileStore;
    using radio_link::Error;
    const auto directory = root / ("reset-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::array<std::uint8_t, 16> first{1}, second{2}, third{3};
    aprs::MessageView history;
    history.state = aprs::MessageState::Incoming;
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None);
        aprs::Settings settings;
        settings.enabled = settings.radio_tx_permitted = true;
        settings.local_station.callsign.bytes = {'B', 'I', '8', 'T', 'C', 'X'};
        settings.local_station.callsign.size = 6;
        settings.local_station.ssid = 9;
        radio_link::RadioLinkSettings radio;
        radio.enabled = radio.reconnect_selected_peer = radio.peer.selected = true;
        std::uint64_t revision = 0;
        assert(store.compareExchange(0, settings, revision) == Error::None);
        assert(store.compareExchange(0, radio, revision) == Error::None);
        history.conversation.local = {communication::Protocol::Aprs, settings.local_station};
        auto peer = settings.local_station;
        peer.ssid = 15;
        history.conversation.peer = {communication::Protocol::Aprs, peer};
        history.sender = history.conversation.peer;
        assert(store.append(history) == Error::None);
        communication::ContactView contact;
        contact.address = {communication::Protocol::Aprs, settings.local_station};
        assert(store.saveContact(contact) == Error::None);

        // Interrupt between the two settings commits. The caller must not load
        // either live config after this failure; no completion receipt exists.
        assert(std::filesystem::create_directory(directory / "radio.bin.pending"));
        assert(store.applyFactoryReset(first) == Error::StorageUnavailable);
        assert(!std::filesystem::exists(directory / "reset-token.bin"));
        assert(store.load(radio, revision) == Error::None && radio.enabled);
        assert(std::filesystem::remove(directory / "radio.bin.pending"));
        assert(store.applyFactoryReset(first) == Error::None);
        assert(store.load(settings, revision) == Error::None && revision == 1);
        assert(!settings.enabled && !settings.radio_tx_permitted && !settings.local_station.callsign.size && settings.local_station.ssid == 0);
        assert(store.load(radio, revision) == Error::None && revision == 1);
        assert(!radio.enabled && !radio.reconnect_selected_peer && !radio.peer.selected);
        settings.local_station.ssid = 3;
        assert(store.compareExchange(1, settings, revision) == Error::None && revision == 2);
        assert(store.applyFactoryReset(first) == Error::None);
        assert(store.load(settings, revision) == Error::None && revision == 2 && settings.local_station.ssid == 3);
        assert(store.applyFactoryReset(second) == Error::None);
        assert(store.load(settings, revision) == Error::None && revision == 1 && settings.local_station.ssid == 0);

        // Interrupt after both settings files but before the receipt commit.
        assert(std::filesystem::create_directory(directory / "reset-token.bin.pending"));
        assert(store.applyFactoryReset(third) == Error::StorageUnavailable);
        assert(std::filesystem::remove(directory / "reset-token.bin.pending"));
    }
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None);
        assert(store.applyFactoryReset(third) == Error::None);
        aprs::Settings settings;
        std::uint64_t revision = 0;
        assert(store.load(settings, revision) == Error::None && !settings.enabled && revision == 1);
        std::array<aprs::MessageView, 2> messages;
        std::size_t count = 0;
        assert(store.recent(messages.data(), messages.size(), count) == Error::None && count == 1 && messages[0].local_id == history.local_id);
        std::array<communication::ContactView, 2> contacts;
        assert(store.contacts(contacts.data(), contacts.size(), count) == Error::None && count == 1);
        auto next = history;
        next.local_id = 0;
        assert(store.append(next) == Error::None && next.local_id == history.local_id + 1);
        settings.local_station.ssid = 4;
        assert(store.compareExchange(1, settings, revision) == Error::None);
    }
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None && store.applyFactoryReset(third) == Error::None);
        aprs::Settings settings;
        std::uint64_t revision = 0;
        assert(store.load(settings, revision) == Error::None && revision == 2 && settings.local_station.ssid == 4);
    }
}
