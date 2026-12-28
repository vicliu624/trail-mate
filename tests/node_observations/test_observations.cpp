#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/usecase/contact_service.h"
#include "chat/usecase/node_observations.h"
#include "sys/event_bus.h"
#include <cassert>
#include <cmath>

namespace
{
using namespace chat;
using namespace chat::contacts;
using Origin = NodePositionOrigin;
constexpr uint8_t mt = static_cast<uint8_t>(MeshProtocol::Meshtastic);
constexpr uint32_t epoch = 1700000000U;

class Blob final : public IMeshPeerDirectoryBlobStore
{
  public:
    MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>&) override
    {
        return MeshPeerDirectoryBlobLoadResult::Missing;
    }
    bool saveBlob(const uint8_t*, std::size_t) override { return true; }
    void clearBlob() override {}
};

struct Receiver
{
    ContactService& service;
    unsigned writes = 0;

    void applyNodeUpdate(uint32_t id, const NodeUpdate& update)
    {
        ++writes;
        service.applyNodeUpdate(id, update);
    }
};

template <typename Event>
uint32_t seconds(const Event& event)
{
#ifdef TEST_ESP_EVENTS
    return event.timestamp;
#else
    return event.event_timestamp;
#endif
}

void identityAndMetrics(Receiver& receiver, MeshPeerDirectoryCore& directory)
{
    sys::NodeInfoUpdateEvent info(42, "TX", "Sender", 2.5f, -91, epoch, mt, 2);
    info.has_device_metrics = true;
    info.device_metrics.has_battery_level = true;
    info.device_metrics.battery_level = 74;
    assert(observations::identity(receiver, info, seconds(info)));
    assert(receiver.writes == 1);
    assert(receiver.service.setNodeIgnored(42, true));
    sys::NodeInfoUpdateEvent update(42, "TX", "Sender", 99, -2, epoch + 4, mt, 2);
    update.via_mqtt = true;
    assert(observations::identity(receiver, update, seconds(update)));
    update.via_mqtt = false;
    update.snr = NAN;
    update.rssi = INFINITY;
    assert(observations::identity(receiver, update, seconds(update)));
    MeshPeerRecord record;
    assert(directory.findByNodeId(MeshProtocol::Meshtastic, 42, record).succeeded());
    const auto& facts = record.observations;
    assert(record.flags.ignored && record.last_seen_s == epoch + 4);
    assert(facts.has_device_metrics && facts.device_metrics.battery_level == 74);
    assert(facts.has_snr && facts.snr == 2.5f && facts.has_rssi && facts.rssi == -91);
    update.protocol = 0xFF;
    assert(!observations::identity(receiver, update, seconds(update)));
    sys::NodeProtocolUpdateEvent invalid(42, epoch + 5, 0);
    observations::protocol(receiver, invalid, seconds(invalid));
    assert(receiver.writes == 3);
}

void reportedTime(Receiver& receiver, MeshPeerDirectoryCore& directory)
{
    receiver.service.setActiveProtocol(MeshProtocol::MeshCore);
    sys::NodePositionUpdateEvent position(42, 0, 0, true, -3, epoch, 29, 43, 37, 60, 1520, Origin::meshtastic());
    assert(observations::position(receiver, position, seconds(position)));
    sys::NodeProtocolUpdateEvent heard(42, epoch + 10, mt);
    observations::protocol(receiver, heard, seconds(heard));
    for (const auto time : {epoch - 1, 0U})
    {
        sys::NodePositionUpdateEvent old(42, 123, 987, false, 0, time, 0, 0, 0, 0, 0, Origin::meshtastic());
#ifndef TEST_ESP_EVENTS
        old.timestamp = epoch + 100;
#endif
        assert(observations::position(receiver, old, seconds(old)));
    }
    MeshPeerRecord record;
    assert(directory.findByNodeId(MeshProtocol::Meshtastic, 42, record).succeeded());
    assert(record.last_seen_s == epoch + 10 && record.flags.ignored);
    const auto& location = record.observations.position;
    assert(record.observations.has_position && location.valid);
    assert(location.latitude_i == 0 && location.longitude_i == 0 && location.timestamp == epoch);
    assert(location.has_altitude && location.altitude == -3 && location.precision_bits == 29);
    assert(location.pdop == 43 && location.hdop == 37 && location.vdop == 60 && location.gps_accuracy_mm == 1520);
    const auto before = receiver.writes;
    position.latitude_i = 900000001;
    assert(!observations::position(receiver, position, seconds(position)));
    position.latitude_i = 0;
    position.longitude_i = -1800000001;
    assert(!observations::position(receiver, position, seconds(position)));
    position.longitude_i = 0;
    position.origin = {};
    assert(!observations::position(receiver, position, seconds(position)));
    assert(receiver.writes == before);
}

void nativeAddresses(Receiver& receiver, MeshPeerDirectoryCore& directory)
{
    receiver.service.setActiveProtocol(MeshProtocol::Meshtastic);
    Origin::Address key{42};
    uint8_t destination[kReticulumPeerHashSize]{};
    uint8_t identity[kReticulumPeerHashSize]{12};
    for (uint8_t i : {1, 2})
    {
        key.back() = i;
        sys::NodePositionUpdateEvent mc(42, 100 + i, 1, false, 0, epoch, 0, 0, 0, 0, 0, Origin::meshcore(key.data()));
        key.back() = 0;
        assert(observations::position(receiver, mc, seconds(mc)));
        destination[0] = i;
        const auto peer = makeReticulumPeerIdentity(destination, identity);
        sys::NodePositionUpdateEvent rt(0, 200 + i, 1, false, 0, epoch, 0, 0, 0, 0, 0, Origin::reticulum(peer));
        assert(observations::position(receiver, rt, seconds(rt)));
    }
    MeshPeerRecord record;
    for (uint8_t i : {1, 2})
    {
        key.back() = i;
        MeshPeerIdentity mc{};
        assert(makeMeshPeerPublicKeyIdentity(MeshProtocol::MeshCore, key.data(), key.size(), mc));
        assert(directory.find(mc, record).succeeded());
        assert(record.observations.position.latitude_i == 100 + i);
        assert(record.last_seen_s == 0);
        destination[0] = i;
        const auto rt = makeReticulumPeerIdentity(destination, identity);
        assert(directory.find(makeMeshPeerReticulumIdentity(rt), record).succeeded());
        assert(record.observations.position.latitude_i == 200 + i);
        assert(record.reticulum.identity.identity_hash[0] == 12);
    }
    assert(directory.findByNodeId(MeshProtocol::Meshtastic, 42, record).succeeded());
    assert(record.observations.position.latitude_i == 0);
    NodePosition report{};
    report.valid = true;
    assert(::communication::position::e6ToE7(-90000000, 180000000, report.latitude_i, report.longitude_i));
    assert(report.latitude_i == -900000000 && report.longitude_i == 1800000000);
    assert(!::communication::position::e6ToE7(INT32_MIN, INT32_MAX, report.latitude_i, report.longitude_i));
    assert(!observations::position(receiver, 42, report, Origin{}));
    assert(observations::position(receiver, 42, report, Origin::meshcore(key.data())));
    MeshPeerIdentity mc{};
    assert(makeMeshPeerPublicKeyIdentity(MeshProtocol::MeshCore, key.data(), key.size(), mc));
    // An undated direct report cannot replace an already timed observation.
    assert(directory.find(mc, record).succeeded() && record.observations.position.latitude_i == 102);
    report.timestamp = epoch + 1;
    assert(observations::position(receiver, 42, report, Origin::meshcore(key.data())));
    assert(directory.find(mc, record).succeeded() && record.observations.position.latitude_i == -900000000);
    report.latitude_i = 900000001;
    assert(!observations::position(receiver, 42, report, Origin::meshcore(key.data())));
    assert(directory.findByNodeId(MeshProtocol::Meshtastic, 42, record).succeeded() && record.observations.position.latitude_i == 0);
}
} // namespace

int main()
{
    Blob blob;
    MeshPeerDirectoryCore directory(blob);
    directory.setAutoSaveEnabled(false);
    assert(directory.beginEmpty().succeeded());
    ContactService service(directory);
    service.setActiveProtocol(MeshProtocol::Meshtastic);
    Receiver receiver{service};
    identityAndMetrics(receiver, directory);
    reportedTime(receiver, directory);
    nativeAddresses(receiver, directory);
}
