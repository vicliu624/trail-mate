#include "platform/linux/aprs_file_store.h"
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

template <std::size_t N>
void text(communication::Text<N>& out, const std::string& value)
{
    if (value.size() > N) throw std::runtime_error("Fixture text exceeds capacity");
    out = {};
    out.size = static_cast<std::uint16_t>(value.size());
    std::copy(value.begin(), value.end(), out.bytes.begin());
}
int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    const std::string mode(argv[1]);
    if (mode != "--fixture-only" && mode != "--display-fixture" && mode != "--private-radio" && mode != "--private-report" && mode != "--message-fixture" && mode != "--ssid-fixture") return 2;
    const bool private_radio = std::string(argv[1]) == "--private-radio" || std::string(argv[1]) == "--private-report";
    const std::filesystem::path directory(argv[2]);
    bool occupied = false;
    if (std::filesystem::exists(directory))
        for (const auto& entry : std::filesystem::directory_iterator(directory))
            if (entry.path().filename() != "writer.lock") occupied = true;
    if (directory.filename() != "aprs" || occupied)
    {
        std::cerr << "Use an empty private capture store ending in aprs\n";
        return 2;
    }
    using radio_link::Error;
    platform::linux_runtime::AprsFileStore store(directory.string());
    if (store.initialize() != Error::None) return 1;
    aprs::Settings config;
    text(config.local_station.callsign, "BI8TCX");
    config.enabled = true;
    config.radio_tx_permitted = false;
    if (private_radio) config.notifications = {};
    if (private_radio) config.notifications.private_messages = false;
    if (std::string(argv[1]) == "--private-report") config.notifications.report_popup_mask = 2;
    std::uint64_t revision = 0;
    if (store.compareExchange(0, config, revision) != Error::None) return 1;
    if (private_radio)
    {
        radio_link::RadioLinkSettings radio;
        radio.enabled = radio.peer.selected = radio.reconnect_selected_peer = true;
        text(radio.peer.adapter_id, "radio.uvk10pro");
        radio.peer.address = {0xc0, 0, 0, 0, 0x11, 0x53};
        if (store.compareExchange(0, radio, revision) != Error::None) return 1;
        std::cout << "Seeded private radio receive fixture; RF TX disabled\n";
        return 0;
    }
    communication::AprsStationId peer;
    text(peer.callsign, "BI8TCX");
    peer.ssid = 15;
    communication::ContactView contact;
    contact.address = {communication::Protocol::Aprs, peer};
    text(contact.display_name, "BI8TCX-15 [UI fixture]");
    contact.favorite = true;
    contact.has_symbol = true;
    contact.symbol_table = '/';
    contact.symbol_code = '[';
    contact.last_heard.protocol = communication::Protocol::Aprs;
    contact.last_heard.domain = communication::IngressDomain::Radio;
    contact.last_heard.bearer = communication::Bearer::BleGatt;
    if (std::string(argv[1]) == "--display-fixture")
    {
        contact.last_heard.has_epoch = true;
        contact.last_heard.epoch_seconds = static_cast<std::uint64_t>(std::time(nullptr)) - 12;
    }
    if (store.saveContact(contact) != Error::None) return 1;
    aprs::MessageView message;
    message.conversation = {{communication::Protocol::Aprs, config.local_station}, contact.address};
    message.sender = contact.address;
    message.source = contact.last_heard;
    message.unread = true;
    message.state = aprs::MessageState::Incoming;
    text(message.text, "UI fixture: APRS source test");
    text(message.aprs_message_id, "F0001");
    if (mode == "--ssid-fixture")
    {
        text(message.text, "OLD SSID");
        if (store.append(message) != Error::None) return 1;
        config.local_station.ssid = 7;
        if (store.compareExchange(revision, config, revision) != Error::None) return 1;
        message.conversation.local.value = config.local_station;
        message.local_id = 0;
        text(message.text, "NEW SSID");
        text(message.aprs_message_id, "F0002");
        return store.append(message) == Error::None ? 0 : 1;
    }
    if (std::string(argv[1]) == "--message-fixture")
    {
        message.unread = false;
        for (unsigned i = 0; i < 70; ++i)
        {
            text(message.text, "UI message " + std::to_string(i));
            if (store.append(message) != Error::None) return 1;
        }
        std::cout << "Seeded 70 private messages; radio and RF TX disabled\n";
        return 0;
    }
    if (store.append(message) != Error::None) return 1;
    std::cout << "Seeded private UI fixtures; radio disabled, RF TX disabled, no position\n";
}
