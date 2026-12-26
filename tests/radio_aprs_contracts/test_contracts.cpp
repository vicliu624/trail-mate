#include "radio_aprs/aprs_service.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <type_traits>

static_assert(std::is_abstract<radio_link::IRadioPacketPort>::value, "packet port must remain an interface");
static_assert(std::is_abstract<radio_link::IRadioAdapter>::value, "no model driver at this checkpoint");
static_assert(std::is_abstract<radio_link::IBleCentralPort>::value, "no Bluetooth backend at this checkpoint");
static_assert(std::is_abstract<radio_link::IRadioAdapterRegistry>::value, "no runtime registration at this checkpoint");
static_assert(std::is_abstract<aprs::IAprsService>::value, "no APRS implementation at this checkpoint");
static_assert(std::is_abstract<aprs::IAprsSettingsStore>::value, "no storage implementation at this checkpoint");
static_assert(!std::is_convertible<radio_link::TxEvidence, aprs::MessageState>::value, "radio acceptance is not an APRS ACK");
static_assert(!std::is_convertible<communication::AprsStationId, communication::MeshNodeAddress>::value, "do not hash callsigns into mesh identities");
static_assert(sizeof(aprs::LocalMessageId) == 8, "durable local identity is independent of protocol message ID");

void check(bool value)
{
    if (!value) std::abort();
}

int main()
{
    auto settings = std::make_unique<aprs::Settings>();
    check(!settings->enabled && !settings->radio_tx_permitted);
    check(!settings->beacon.automatic_enabled && !settings->internet.enabled);
    check(!settings->internet.gateway_rx && !settings->internet.gateway_tx);
    check(settings->local_station.callsign.size == 0);
    check(settings->messages.maximum_attempts == 6);
    check(settings->messages.group_count == 4 && settings->messages.group_addressees[3].size == 5);
    check(settings->position.saved.size() == 10 && settings->beacon.status.size() == 5);
    check(settings->beacon.smart_profiles[1].fast_knots == 8);
    check(settings->symbols[1][1] == 'b' && settings->symbols[3][0] == 'Y');

    communication::AprsStationId station;
    station.callsign.bytes = {'B', 'G', '0', 'A', 'B', 'C'};
    station.callsign.size = 6;
    station.ssid = 9;
    communication::ContactView contact;
    contact.address.protocol = communication::Protocol::Aprs;
    contact.address.value = station;
    check(std::holds_alternative<communication::AprsStationId>(contact.address.value));
    check(std::get<communication::AprsStationId>(contact.address.value).ssid == 9);

    aprs::MessageView message;
    message.sender = contact.address;
    message.source.protocol = communication::Protocol::Aprs;
    message.source.domain = communication::IngressDomain::Radio;
    message.source.bearer = communication::Bearer::BleGatt;
    message.aprs_message_id.bytes = {'A', '1'};
    message.aprs_message_id.size = 2;
    message.local_id = 0x100000001ULL;
    check(message.source.domain != communication::IngressDomain::Internet);
    check(message.local_id > 0xffffffffULL && message.aprs_message_id.size == 2);

    communication::PositionView position;
    position.station = contact.address;
    position.source = message.source;
    check(position.station.protocol == communication::Protocol::Aprs);
    check(!position.valid); // A view's presence is not a fresh local GPS fix.

    radio_link::Snapshot radio;
    check(!radio.capabilities.ax25_tx && !radio.tx_permitted);
    radio_link::TxProgress tx;
    tx.evidence = radio_link::TxEvidence::AcceptedByRadio;
    radio_link::Event event;
    event.value = tx;
    check(std::holds_alternative<radio_link::TxProgress>(event.value));
    check(message.state == aprs::MessageState::Unknown);

    std::cout << "PASS: C++17 declarations, tagged identities, provenance and safe defaults\n";
}
