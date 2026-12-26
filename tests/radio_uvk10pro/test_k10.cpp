#include "radio_uvk10pro/k10_adapter.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace radio_link;
struct Clock final : IRadioClock
{
    std::uint32_t now = 123;
    bool available = true;
    std::uint32_t monotonicMs() const override { return now; }
    AcceptedTime acceptedUtc() const override { return {available, 1796000000}; }
};
struct Ble final : IBleCentralPort
{
    SessionToken session = 0;
    RequestId operation = 0;
    int connects = 0, disconnects = 0, writes = 0;
    std::vector<std::uint8_t> bytes;
    GattEndpoint notify;
    SubmitResult result{Admission::Accepted, Error::None};
    SubmitResult scan(SessionToken, RequestId, std::uint32_t) override { return result; }
    void stopScan(SessionToken, RequestId) override {}
    SubmitResult connect(const PeerBinding&, SessionToken s, RequestId o) override
    {
        session = s;
        operation = o;
        ++connects;
        return result;
    }
    SubmitResult discover(SessionToken, RequestId o) override
    {
        operation = o;
        return result;
    }
    SubmitResult subscribe(SessionToken, RequestId o, const GattEndpoint& ep) override
    {
        operation = o;
        notify = ep;
        return result;
    }
    SubmitResult write(SessionToken, RequestId o, const GattEndpoint&, ByteView b, BleWriteMode) override
    {
        operation = o;
        bytes.assign(b.data, b.data + b.size);
        ++writes;
        return result;
    }
    void disconnect(SessionToken) override { ++disconnects; }
    bool pollEvent(BleEventView&) override { return false; }
};
struct Capture final : IRadioDiagnosticSink
{
    int chunks = 0;
    std::vector<std::uint8_t> bytes;
    bool tryRecord(const DiagnosticChunkView& v) override
    {
        ++chunks;
        bytes.assign(v.bytes.data, v.bytes.data + v.bytes.size);
        return true;
    }
};
PeerBinding peer()
{
    PeerBinding p;
    p.selected = true;
    const char* id = "radio.uvk10pro";
    p.adapter_id.size = static_cast<std::uint16_t>(std::strlen(id));
    std::copy_n(id, p.adapter_id.size, p.adapter_id.bytes.data());
    p.address[5] = 1;
    return p;
}
std::array<std::uint8_t, 16> uuid(unsigned id)
{
    return {0, 0, static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(id), 0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5f, 0x9b, 0x34, 0xfb};
}
struct Fixture
{
    Clock clock;
    Ble ble;
    Capture capture;
    k10::Adapter adapter{ble, clock, 77, 0x12345678, &capture};
    void event(BleEventKind kind)
    {
        BleEventView e;
        e.kind = kind;
        e.session = ble.session;
        e.operation = ble.operation;
        adapter.onBleEvent(e);
    }
    Phase phase()
    {
        Snapshot s;
        adapter.snapshot(s);
        return s.phase;
    }
    void connect(SessionToken session = 1)
    {
        assert(adapter.start(peer(), session).admission == Admission::Accepted);
        event(BleEventKind::Connected);
        BleEventView e;
        e.session = ble.session;
        e.operation = ble.operation;
        e.kind = BleEventKind::EndpointDiscovered;
        e.endpoint.service_uuid = uuid(0xff12);
        e.endpoint.characteristic_uuid = uuid(0xfff2);
        e.properties.write = true;
        adapter.onBleEvent(e);
        e.endpoint.characteristic_uuid = uuid(0xfff3);
        e.properties = {};
        e.properties.notify = true;
        adapter.onBleEvent(e);
        event(BleEventKind::DiscoveryComplete);
        event(BleEventKind::SubscriptionComplete);
    }
    void frame(std::uint16_t type, const std::vector<std::uint8_t>& payload, bool split = false)
    {
        std::vector<std::uint8_t> wire(payload.size() + 12);
        assert(k10::encode(type, {payload.data(), payload.size()}, wire.data(), wire.size()) == wire.size());
        BleEventView e;
        e.session = ble.session;
        e.kind = BleEventKind::Notification;
        e.endpoint = ble.notify;
        e.captured_at_us = 123000;
        if (split)
        {
            for (auto b : wire)
            {
                e.bytes = {&b, 1};
                adapter.onBleEvent(e);
            }
        }
        else
        {
            e.bytes = {wire.data(), wire.size()};
            adapter.onBleEvent(e);
        }
    }
    void ready()
    {
        connect();
        assert(phase() == Phase::Handshaking);
        assert(k10::read16(ble.bytes.data() + 4) == 0x02bc);
        assert(k10::read16(ble.bytes.data() + 6) == 24);
        assert(ble.bytes[16] == 0); // location-valid byte remains zero.
        std::vector<std::uint8_t> payload(52, 0xa5);
        std::fill_n(payload.data(), 19, std::uint8_t{0});
        std::memcpy(payload.data(), "V8.01.49", 8);
        frame(0x02bd, payload, true);
        assert(phase() == Phase::Handshaking && ble.writes == 1);
        event(BleEventKind::WriteComplete);
        const std::uint8_t expected[] = {0xab, 0xcd, 5, 0, 0x23, 3, 1, 0, 1, 0xb2, 0xdc, 0xdc, 0xba};
        assert(ble.bytes == std::vector<std::uint8_t>(std::begin(expected), std::end(expected)));
        assert(phase() == Phase::ForwardingRequested);
        event(BleEventKind::WriteComplete);
    }
    std::vector<std::uint8_t> rx(unsigned n = 40)
    {
        std::vector<std::uint8_t> p(132, 0xa5);
        k10::put16(p.data(), static_cast<std::uint16_t>(n));
        for (unsigned i = 0; i < n && i < 128; ++i) p[4 + i] = static_cast<std::uint8_t>(i);
        return p;
    }
};
int main()
{
    {
        // Stock 8.01.49 accepted this exact request; independent Pluto RF
        // capture recovered the same BI8TCX AX.25 frame with valid FCS.
        const std::string captured =
            "abcd8800dd0284003100000082a0a4a6404060849270a886b06103f03e544d2054582062"
            "656e636820424938544358203130313730352033354637b2a80000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000"
            "0000000000000000000000000000000000000000000000000000000000000000e54cdcba";
        const std::string body = "82a0a4a6404060849270a886b06103f03e544d2054582062656e636820424938544358203130313730352033354637";
        auto unhex = [](const std::string& value)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i < value.size(); i += 2)
                bytes.push_back(static_cast<std::uint8_t>(std::stoul(value.substr(i, 2), nullptr, 16)));
            return bytes;
        };
        Fixture f;
        f.ready();
        f.adapter.setTransmitPermission(true);
        const auto bytes = unhex(body);
        const TxRequest request{1, 990, 1, 5000};
        assert(f.adapter.submitAx25(request, {bytes.data(), bytes.size()}).admission == Admission::Accepted);
        assert(f.ble.bytes == unhex(captured));
        f.event(BleEventKind::WriteComplete);
        f.frame(0x02de, {0, 2, 0, 0});
        Event event;
        bool accepted = false;
        while (f.adapter.pollEvent(event))
            if (const auto* tx = std::get_if<TxProgress>(&event.value))
                if (tx->request == 990)
                {
                    assert(tx->evidence != TxEvidence::ConfirmedOnAir);
                    accepted = accepted || tx->evidence == TxEvidence::AcceptedByRadio;
                }
        assert(accepted);
    }
    {
        // Real RF -> stock 8.01.49 -> FFF3 capture, 2026-12-01.
        // Nonzero reserved bytes and unused tail must not become packet/RSSI.
        const std::string captured =
            "abcd8800e10284002a00000882a0a4a6404060849270a886b07f03f03e544d2052582062656e63682042493854435820303234333439"
            "0000ff52070000e000e00001000000400000f9ffffff30000000d6420700d64207002500000000000000e19301080cd70108"
            "00000081ff0000000004005000010000939401085e010000010000000000000098010020f657dcba";
        const std::string expected = "82a0a4a6404060849270a886b07f03f03e544d2052582062656e63682042493854435820303234333439";
        auto unhex = [](const std::string& value)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i < value.size(); i += 2)
                bytes.push_back(static_cast<std::uint8_t>(std::stoul(value.substr(i, 2), nullptr, 16)));
            return bytes;
        };
        const auto wire = unhex(captured), packet = unhex(expected);
        assert(wire.size() == 144 && packet.size() == 42);
        Fixture f;
        f.ready();
        BleEventView notification;
        notification.session = f.ble.session;
        notification.kind = BleEventKind::Notification;
        notification.endpoint = f.ble.notify;
        notification.captured_at_us = 977978023762;
        notification.bytes = {wire.data(), wire.size()};
        f.adapter.onBleEvent(notification);
        Event e;
        unsigned received = 0;
        while (f.adapter.pollEvent(e))
            if (const auto* rx = std::get_if<RxFrame>(&e.value))
            {
                ++received;
                assert(rx->metadata.completeness == Completeness::Complete);
                assert(rx->metadata.fcs == FcsEvidence::ReportedCheckedByRadio);
                assert(!rx->metadata.has_rf_rssi);
                ByteView normalized;
                assert(f.adapter.borrowRxFrame(rx->frame, normalized));
                assert(normalized.size == packet.size());
                assert(std::equal(packet.begin(), packet.end(), normalized.data));
                f.adapter.releaseRxFrame(rx->frame);
            }
        assert(received == 1 && f.capture.bytes == wire);
    }
    assert(k10::crc({reinterpret_cast<const std::uint8_t*>("123456789"), 9}) == 0x906e);
    {
        Fixture f;
        f.clock.available = false;
        f.connect();
        assert(f.phase() == Phase::AwaitingTime);
        assert(f.ble.writes == 0);
        f.clock.available = true;
        f.adapter.tick(f.clock.now, 1);
        assert(f.phase() == Phase::Handshaking);
        assert(f.ble.writes == 1);
    }
    {
        Fixture f;
        f.ready();
        assert(f.capture.chunks > 1);
        f.frame(0x02e1, f.rx(), true);
        assert(f.phase() == Phase::Receiving);
        Event e;
        FrameHandle retained{};
        bool found = false;
        while (f.adapter.pollEvent(e))
            if (const auto* rx = std::get_if<RxFrame>(&e.value))
            {
                retained = rx->frame;
                assert(rx->metadata.completeness == Completeness::Complete);
                assert(rx->metadata.source.session == 1);
                assert(!rx->metadata.has_rf_rssi);
                found = true;
            }
        assert(found);
        ByteView borrowed;
        assert(f.adapter.borrowRxFrame(retained, borrowed));
        assert(borrowed.size == 40 && borrowed.data[39] == 39);
        f.adapter.stop(1, StopReason::User);
        assert(f.adapter.borrowRxFrame(retained, borrowed));
        f.event(BleEventKind::Disconnected);
        assert(f.adapter.start(peer(), 2).admission == Admission::Accepted);
        assert(f.adapter.borrowRxFrame(retained, borrowed));
        f.adapter.releaseRxFrame(retained);
        assert(!f.adapter.borrowRxFrame(retained, borrowed));
        assert(!borrowed.data);
        const auto phase = f.phase();
        BleEventView late;
        late.session = 1;
        late.kind = BleEventKind::Disconnected;
        f.adapter.onBleEvent(late);
        assert(f.phase() == phase);
    }
    {
        Fixture f;
        f.ready();
        for (unsigned i = 0; i < 9; ++i) f.frame(0x02e1, f.rx(128));
        Event e;
        unsigned count = 0;
        while (f.adapter.pollEvent(e))
            if (const auto* rx = std::get_if<RxFrame>(&e.value))
            {
                ++count;
                assert(rx->metadata.completeness == Completeness::PossiblyTruncated);
            }
        Snapshot s;
        f.adapter.snapshot(s);
        assert(count == 8 && s.ingress_drops == 1);
    }
    {
        Fixture f;
        f.ready();
        const auto writes = f.ble.writes;
        std::uint8_t data[] = {1, 2, 3};
        TxRequest request{1, 10, 1, 1000};
        assert(f.adapter.submitAx25(request, {data, 3}).admission == Admission::Rejected);
        assert(f.ble.writes == writes);
        f.adapter.setTransmitPermission(true);
        assert(f.adapter.submitAx25(request, {data, 3}).admission == Admission::Accepted);
        data[0] = 9;
        assert(f.ble.bytes[12] == 1);
        assert(k10::read16(f.ble.bytes.data() + 4) == 0x02dd);
        assert(k10::read16(f.ble.bytes.data() + 8) == 5);
        data[0] = 1;
        assert(f.adapter.submitAx25(request, {data, 3}).admission == Admission::AlreadyAccepted);
        f.frame(0x02de, {0});
        f.event(BleEventKind::WriteComplete);
        Event e;
        bool accepted = false;
        while (f.adapter.pollEvent(e))
            if (const auto* tx = std::get_if<TxProgress>(&e.value))
            {
                assert(tx->evidence != TxEvidence::ConfirmedOnAir);
                if (tx->evidence == TxEvidence::AcceptedByRadio) accepted = true;
            }
        assert(accepted);
    }
    {
        Fixture f;
        f.connect();
        std::vector<std::uint8_t> locked(52);
        locked[16] = 1;
        f.frame(0x02bd, locked);
        assert(f.phase() == Phase::Fault);
        assert(f.ble.writes == 1);
    }
    {
        k10::Stream stream;
        std::array<std::uint8_t, 20> bytes{};
        const std::uint8_t p = 7;
        auto n = k10::encode(4, {&p, 1}, bytes.data(), bytes.size());
        int delivered = 0;
        bytes[9] ^= 1;
        stream.feed({bytes.data(), n}, [&](k10::Frame)
                    { ++delivered; });
        assert(!delivered && stream.bad_frames);
        n = k10::encode(4, {&p, 1}, bytes.data(), bytes.size());
        stream.feed({bytes.data(), n}, [&](k10::Frame f)
                    {assert(f.type==4&&f.payload.data[0]==7);++delivered; });
        assert(delivered == 1);
    }
    std::cout << "K10 handshake/forwarding, fragmentation/CRC, RX pool ownership/saturation, time/lock gates, stale sessions and TX evidence passed\n";
}
