#pragma once

#include "../../../../core_communication/include/communication/observation.h"
#include "../../../../core_communication/include/communication/position.h"
#include "chat/domain/contact_types.h"
#include "chat/domain/mesh_peer_directory.h"
#include "chat/infra/mesh_protocol_traits.h"
#include <cmath>
#include <cstring>

namespace chat::contacts::observations
{
using ::communication::business::MessageKind;
using ::communication::business::Observation;

// The platform passes protocol time in seconds. The event bus dispatch
// tick is monotonic milliseconds and is never a substitute for a missing time.
template <typename Service, typename Event>
bool identity(Service& service, const Event& event, uint32_t epoch)
{
    const Observation<MessageKind::IdentityAnnouncement, Event> identity{event};
    const auto& source = identity.payload;
    const auto* traits = infra::protocolTraits(static_cast<MeshProtocol>(source.protocol));
    if (!traits || (!source.node_id && (traits->protocol != MeshProtocol::Reticulum || !source.reticulum_identity.valid)))
        return false;
    NodeUpdate update{};
    update.short_name = source.short_name;
    update.long_name = source.long_name;
    update.has_last_seen = epoch != 0;
    update.last_seen = epoch;
    update.has_snr = !source.via_mqtt && std::isfinite(source.snr);
    update.snr = source.snr;
    update.has_rssi = !source.via_mqtt && std::isfinite(source.rssi);
    update.rssi = source.rssi;
    update.has_protocol = true;
    update.protocol = source.protocol;
    update.has_role = true;
    update.role = source.role;
    update.has_hops_away = true;
    update.hops_away = source.hops_away;
    update.has_hw_model = true;
    update.hw_model = source.hw_model;
    update.has_channel = true;
    update.channel = source.channel;
    update.has_macaddr = source.has_macaddr;
    if (source.has_macaddr) std::memcpy(update.macaddr, source.macaddr, sizeof(update.macaddr));
    update.has_via_mqtt = true;
    update.via_mqtt = source.via_mqtt;
    // Ignore state is owned by local contact administration.
    update.has_public_key = source.has_public_key_state;
    update.public_key_present = source.has_public_key;
    update.has_key_manually_verified = source.has_key_manually_verified_state;
    update.key_manually_verified = source.key_manually_verified;
    update.reticulum_identity = source.reticulum_identity;
    if (source.has_device_metrics)
    {
        const Observation<MessageKind::Telemetry, NodeDeviceMetrics> telemetry{source.device_metrics};
        update.has_device_metrics = true;
        update.device_metrics = telemetry.payload;
    }
    service.applyNodeUpdate(source.node_id, update);
    return true;
}

template <typename Service, typename Event>
void protocol(Service& service, const Event& event, uint32_t epoch)
{
    if (!event.node_id || !infra::protocolTraits(static_cast<MeshProtocol>(event.protocol))) return;
    NodeUpdate update{};
    update.has_protocol = true;
    update.protocol = event.protocol;
    update.has_last_seen = epoch != 0;
    update.last_seen = epoch;
    service.applyNodeUpdate(event.node_id, update);
}

inline bool validReport(const NodePosition& report)
{
    return report.valid && ::communication::position::validE7(report.latitude_i, report.longitude_i);
}

// The caller owns the origin until the single synchronous directory write.
inline bool bindPositionOrigin(NodeUpdate& update, uint32_t node, const NodePositionOrigin& origin)
{
    switch (origin.protocol)
    {
    case NodeProtocolType::Meshtastic:
        if (!node || node == UINT32_MAX) return false;
        break;
    case NodeProtocolType::MeshCore:
        if (!node || node == UINT32_MAX || !meshPeerHasNonZeroBytes(origin.address.data(), origin.address.size())) return false;
        update.meshcore_public_key = &origin.address;
        break;
    case NodeProtocolType::Reticulum:
        if (!meshPeerHasNonZeroBytes(origin.address.data(), kReticulumPeerHashSize)) return false;
        update.reticulum_identity = makeReticulumPeerIdentity(origin.address.data(), origin.address.data() + kReticulumPeerHashSize);
        break;
    default:
        return false;
    }
    update.has_protocol = true;
    update.protocol = static_cast<uint8_t>(origin.protocol);
    return true;
}

template <typename Service>
bool position(Service& service, uint32_t node, const NodePosition& report, const NodePositionOrigin& origin)
{
    const Observation<MessageKind::PositionReport, NodePosition> observation{report};
    if (!validReport(observation.payload)) return false;
    NodeUpdate update{};
    if (!bindPositionOrigin(update, node, origin)) return false;
    update.has_position = true;
    update.position = observation.payload;
    service.applyNodeUpdate(node, update);
    return true;
}

template <typename Service, typename Event>
bool position(Service& service, const Event& event, uint32_t epoch)
{
    const Observation<MessageKind::PositionReport, Event> observation{event};
    const auto& source = observation.payload;
    if (!::communication::position::validE7(source.latitude_i, source.longitude_i)) return false;
    NodeUpdate update{};
    if (!bindPositionOrigin(update, source.node_id, source.origin)) return false;
    update.has_position = true;
    auto& position = update.position;
    position.valid = true;
    position.latitude_i = source.latitude_i;
    position.longitude_i = source.longitude_i;
    position.has_altitude = source.has_altitude;
    position.altitude = source.altitude;
    position.timestamp = epoch;
    position.precision_bits = source.precision_bits;
    position.pdop = source.pdop;
    position.hdop = source.hdop;
    position.vdop = source.vdop;
    position.gps_accuracy_mm = source.gps_accuracy_mm;
    service.applyNodeUpdate(source.node_id, update);
    return true;
}
} // namespace chat::contacts::observations
