#include "platform/linux/aprs_runtime.h"
#include "weave/protocol.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

using namespace platform::linux_runtime;
using namespace radio_link;
namespace
{
template <class Predicate>
bool wait(Predicate done, unsigned seconds)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < end)
    {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
bool committed(LinuxAprsRuntime& runtime, RequestId request)
{
    bool success = false;
    wait([&]
         {::aprs::Event e;while(runtime.pollEvent(e))if(const auto* saved=std::get_if<::aprs::SettingsCommitted>(&e.value))if(saved->request==request){success=saved->error==Error::None;std::cout<<"CONFIG "<<request<<" result="<<static_cast<int>(saved->error)<<std::endl;return true;}return false; },
         20);
    return success;
}
template <std::size_t N>
void text(communication::Text<N>& out, const std::string& value)
{
    out = {};
    out.size = static_cast<std::uint16_t>(std::min(N, value.size()));
    std::copy_n(value.data(), out.size, out.bytes.data());
}
#include "air_capture_gate.h"
#include "pending_tx_check.h"
#include "suspension_check.h"
} // namespace
int main(int argc, char** argv)
{
    std::string peer, call, directory = "./aprs-probe-state", recipient, body, connect_gate;
    unsigned seconds = 30;
    bool scan = false, reconnect = false, suspension_test = false, suspension_done = false, pending_tx_test = false, pending_tx_done = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string flag = argv[i];
        if (flag == "--scan") scan = true;
        else if (flag == "--reconnect") reconnect = true;
        else if (flag == "--suspend-test") suspension_test = true;
        else if (flag == "--pending-tx-test") pending_tx_test = true;
        else if (flag == "--connect-gate" && i + 1 < argc) connect_gate = argv[++i];
        else if (i + 1 < argc)
        {
            const std::string value = argv[++i];
            if (flag == "--peer") peer = value;
            else if (flag == "--callsign") call = value;
            else if (flag == "--state") directory = value;
            else if (flag == "--seconds") seconds = static_cast<unsigned>(std::stoul(value));
            else if (flag == "--to") recipient = value;
            else if (flag == "--text") body = value;
            else return 2;
        }
        else return 2;
    }
    if (!seconds || seconds > 300 || body.size() > 67)
    {
        std::cerr << "seconds must be 1..300 and message at most 67 bytes\n";
        return 2;
    }
    if (!connect_gate.empty() && (!body.empty() || scan || reconnect || suspension_test || pending_tx_test)) return 2;
    if (suspension_test || pending_tx_test)
    {
        const char* bus = std::getenv("DBUS_SYSTEM_BUS_ADDRESS");
        if (!bus || std::string_view(bus).find("unix:") != 0 || std::string_view(bus).find("system_bus_socket") != std::string_view::npos || !body.empty() || !reconnect || (suspension_test && pending_tx_test)) return 2;
    }
    LinuxAprsRuntime runtime(directory);
    runtime.start();
    if (scan)
    {
        runtime.scan(1, 8000);
        std::this_thread::sleep_for(std::chrono::seconds(10));
        for (const auto& device : runtime.peers())
        {
            const std::string name(device.advertised_name.bytes.data(), device.advertised_name.size);
            if (name.find("K10") == std::string::npos && name.find("UV-") == std::string::npos) continue;
            const auto& a = device.peer.address;
            char address[18];
            std::snprintf(address, sizeof(address), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
            std::cout << "PEER " << address << " type=" << unsigned(device.peer.address_type) << " name=" << name << std::endl;
        }
        Snapshot state;
        runtime.snapshotRadio(state);
        std::cout << "SCAN phase=" << static_cast<unsigned>(state.phase) << " error=" << static_cast<unsigned>(state.error) << std::endl;
        runtime.stop();
        return state.error == Error::None ? 0 : 1;
    }
    unsigned address[6];
    if (std::sscanf(peer.c_str(), "%x:%x:%x:%x:%x:%x", &address[0], &address[1], &address[2], &address[3], &address[4], &address[5]) != 6)
    {
        std::cerr << "--peer MAC is required\n";
        return 2;
    }
    ::aprs::Settings config;
    std::uint64_t revision = 0;
    runtime.settings(config, revision);
    weave::protocol::Address local;
    if (!weave::protocol::parse_address(call, local)) return 2;
    text(config.local_station.callsign, {local.call.data(), local.length});
    config.local_station.ssid = local.ssid;
    config.enabled = true;
    config.radio_tx_permitted = !body.empty();
    if (runtime.requestSettingsReplace(10, revision, config).admission == Admission::Rejected || !committed(runtime, 10)) return 1;
    RadioLinkSettings settings;
    runtime.radioSettings(settings, revision);
    settings.enabled = true;
    settings.peer.selected = true;
    text(settings.peer.adapter_id, "radio.uvk10pro");
    settings.reconnect_selected_peer = reconnect;
    for (unsigned i = 0; i < 6; ++i)
    {
        if (address[i] > 255) return 2;
        settings.peer.address[i] = static_cast<std::uint8_t>(address[i]);
    }
    const auto scan_started = std::chrono::steady_clock::now();
    runtime.scan(5, 6000);
    const bool target_observed = wait([&]
                                      {for(const auto& observed:runtime.peers())if(observed.peer.address==settings.peer.address){settings.peer.address_type=observed.peer.address_type;return true;}return false; },
                                      10);
    if (runtime.replaceRadioSettings(11, revision, settings).admission == Admission::Rejected || !committed(runtime, 11)) return 1;
    if (!connect_gate.empty() && !target_observed) return 1;
    if (!awaitAirCapture(runtime, connect_gate, scan_started)) return 1;
    runtime.connect(12);
    unsigned previous_phase = 999, previous_frames = 0;
    bool sent = false, forwarding_reached = false, unexpected_link_loss = false;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    std::cout << "RAW_LOG " << runtime.diagnosticPath() << std::endl;
    unsigned incoming_notices = 0;
    while (std::chrono::steady_clock::now() < until)
    {
        AprsNotification notice;
        while (runtime.pollNotification(notice))
        {
            ++incoming_notices;
            std::cout << "INCOMING_NOTICE local_id=" << notice.message.local_id << " popup=" << notice.popup << " sound=" << notice.sound << std::endl;
        }
        Snapshot radio;
        runtime.snapshotRadio(radio);
        forwarding_reached = forwarding_reached || radio.phase == Phase::ForwardingRequested || radio.phase == Phase::Receiving;
        if (forwarding_reached && !reconnect && !suspension_test && !pending_tx_test && radio.phase != Phase::ForwardingRequested && radio.phase != Phase::Receiving) unexpected_link_loss = true;
        if (unsigned(radio.phase) != previous_phase || radio.rx_frames != previous_frames)
        {
            std::cout << "RADIO phase=" << unsigned(radio.phase) << " error=" << unsigned(radio.error) << " firmware=" << std::string(radio.firmware.bytes.data(), radio.firmware.size) << " rx=" << radio.rx_frames << " loss=" << radio.ingress_drops << " capture_loss=" << radio.capture_drops << std::endl;
            previous_phase = unsigned(radio.phase);
            previous_frames = radio.rx_frames;
        }
        if (suspension_test && !suspension_done && radio.rx_frames >= 2)
        {
            if (!suspensionCheck(runtime))
            {
                std::cerr << "SUSPENSION check failed" << std::endl;
                return 1;
            }
            suspension_done = true;
        }
        if (pending_tx_test && !pending_tx_done && radio.rx_frames >= 2)
        {
            if (!pendingTransmissionCheck(runtime))
            {
                std::cerr << "PENDING_TX check failed" << std::endl;
                return 1;
            }
            pending_tx_done = true;
        }
        if (!sent && !body.empty() && (radio.phase == Phase::ForwardingRequested || radio.phase == Phase::Receiving))
        {
            weave::protocol::Address target;
            if (!weave::protocol::parse_address(recipient, target)) return 2;
            ::aprs::MessageRequest request;
            request.request = 20;
            text(request.recipient.callsign, {target.call.data(), target.length});
            request.recipient.ssid = target.ssid;
            request.request_ack = false;
            text(request.text, body);
            const auto result = runtime.requestMessage(request);
            std::cout << "SEND_ADMISSION " << unsigned(result.admission) << " error=" << unsigned(result.error) << std::endl;
            sent = true;
        }
        ::aprs::Event event;
        while (runtime.pollEvent(event))
            if (const auto* message = std::get_if<::aprs::MessageStateChanged>(&event.value)) std::cout << "MESSAGE request=" << message->request << " local_id=" << message->local_id << " state=" << unsigned(message->state) << " error=" << unsigned(message->error) << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::array<::aprs::ConversationView, 32> conversations{};
    ::aprs::PageResult result;
    runtime.conversations({0, 32}, conversations.data(), conversations.size(), result);
    for (std::size_t i = 0; i < result.written; ++i)
    {
        const auto& row = conversations[i];
        std::cout << "CONVERSATION " << std::string(row.title.bytes.data(), row.title.size) << " text=" << std::string(row.latest.text.bytes.data(), row.latest.text.size) << " state=" << unsigned(row.latest.state) << std::endl;
    }
    Snapshot final_radio;
    runtime.snapshotRadio(final_radio);
    const bool link_alive = final_radio.phase == Phase::ForwardingRequested || final_radio.phase == Phase::Receiving;
    std::cout << "NOTIFICATIONS count=" << incoming_notices << " drops=" << runtime.notificationDrops() << std::endl;
    std::cout << "RESULT forwarding_reached=" << forwarding_reached << " rx=" << final_radio.rx_frames << " final_error=" << unsigned(final_radio.error) << " link_alive=" << link_alive << " unexpected_link_loss=" << unexpected_link_loss << std::endl;
    runtime.disconnect(30);
    const bool disconnected = wait([&]
                                   {Snapshot state;runtime.snapshotRadio(state);return state.phase==Phase::Disabled||state.phase==Phase::Idle; },
                                   8);
    Snapshot stopped_radio;
    runtime.snapshotRadio(stopped_radio);
    std::cout << "DISCONNECT phase=" << unsigned(stopped_radio.phase) << " error=" << unsigned(stopped_radio.error) << std::endl;
    bool remained_disconnected = disconnected;
    if (reconnect && disconnected)
    {
        const auto quiet_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < quiet_until)
        {
            Snapshot state;
            runtime.snapshotRadio(state);
            remained_disconnected = remained_disconnected && (state.phase == Phase::Disabled || state.phase == Phase::Idle);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::cout << "MANUAL_DISCONNECT stable=" << remained_disconnected << std::endl;
    }
    runtime.stop();
    return forwarding_reached && link_alive && !unexpected_link_loss && final_radio.error == Error::None && remained_disconnected && (!suspension_test || suspension_done) && (!pending_tx_test || pending_tx_done) ? 0 : 1;
}
