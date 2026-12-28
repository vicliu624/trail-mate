#pragma once

#include "../../../../core_communication/include/communication/discovery.h"
#include "chat/infra/mesh_protocol_traits.h"
#include "chat/ports/i_mesh_adapter.h"

namespace chat::peer_discovery
{
using ::communication::business::DiscoveryCapabilities;
using ::communication::business::DiscoveryIntent;

// Menu eligibility is stable while a radio is busy or temporarily offline.
// TX policy, target validity and readiness are checked again at admission.
template <typename Config>
DiscoveryCapabilities capabilities(MeshProtocol expected, const Config& config, const IMeshAdapter* adapter)
{
    const auto protocol = infra::canonicalMeshProtocol(expected);
    if (!infra::protocolTraits(protocol) || protocol != infra::canonicalMeshProtocol(config.mesh_protocol)) return {};
    auto actions = DiscoveryCapabilities::passiveOnly();
    if (!config.meshConfigFor(protocol) || !adapter || protocol != infra::canonicalMeshProtocol(adapter->backendProtocol()))
        return actions;
    const auto caps = adapter->getCapabilities();
    if (caps.supports_node_info_reannounce) actions.enable(DiscoveryIntent::BroadcastIdentity);
    if (protocol == MeshProtocol::Meshtastic || protocol == MeshProtocol::MeshCore)
    {
        if (caps.supports_node_info_query) actions.enable(DiscoveryIntent::RequestPeerInfo);
        if (!caps.supports_discovery_actions) return actions;
        if (protocol == MeshProtocol::MeshCore)
        {
            actions.enable(DiscoveryIntent::AdvertiseLocal);
            actions.enable(DiscoveryIntent::AdvertiseFlood);
        }
        // The MT transport maps its scan to a broadcast NodeInfo query.
        if (protocol == MeshProtocol::MeshCore || caps.supports_node_info_query)
            actions.enable(DiscoveryIntent::ScanNeighbors);
    }
    return actions;
}

// The caller resolves a unique, current native peer before a directed query.
// Success means accepted by the transport, including asynchronous queues.
template <typename Config>
MeshActionResult submit(MeshProtocol expected, const Config& config, IMeshAdapter* adapter, DiscoveryIntent intent,
                        const ConversationId* target = nullptr)
{
    using Failure = MeshOperationFailure;
    if (!adapter) return MeshActionResult::fail(Failure::NotReady);
    const auto actions = capabilities(expected, config, adapter);
    if (!actions.transmits(intent)) return MeshActionResult::fail(Failure::Unsupported);
    const auto protocol = infra::canonicalMeshProtocol(expected);
    if (actions.requiresTarget(intent) != (target != nullptr) ||
        (target && (target->protocol != protocol || target->reticulum_identity.valid ||
                    !infra::validMeshChannel(protocol, target->channel) || !target->peer ||
                    target->peer == UINT32_MAX || target->peer == adapter->getNodeId())))
        return MeshActionResult::fail(Failure::InvalidInput);
    const auto* settings = config.meshConfigFor(protocol);
    if (!settings) return MeshActionResult::fail(Failure::Unsupported);
    if (!settings->tx_enabled || (protocol == MeshProtocol::Reticulum && settings->reticulum_anonymous_peer))
        return MeshActionResult::fail(Failure::TxDisabled);
    // Identity broadcasts may queue immediately behind a name change.
    // The adapter owns admission during that transition, including power
    // and generation checks. Other actions require current readiness.
    if (intent != DiscoveryIntent::BroadcastIdentity && !adapter->isReady())
        return MeshActionResult::fail(Failure::NotReady);
    switch (intent)
    {
    case DiscoveryIntent::RequestPeerInfo:
        return adapter->requestNodeInfo(target->peer, true)
                   ? MeshActionResult::success()
                   : MeshActionResult::fail(Failure::RadioTxFailed);
    case DiscoveryIntent::BroadcastIdentity:
        return adapter->broadcastSelfIdentity()
                   ? MeshActionResult::success()
                   : MeshActionResult::fail(Failure::RadioTxFailed);
    case DiscoveryIntent::ScanNeighbors:
        return adapter->triggerDiscoveryActionDetailed(MeshDiscoveryAction::ScanLocal);
    case DiscoveryIntent::AdvertiseLocal:
        return adapter->triggerDiscoveryActionDetailed(MeshDiscoveryAction::SendIdLocal);
    case DiscoveryIntent::AdvertiseFlood:
        return adapter->triggerDiscoveryActionDetailed(MeshDiscoveryAction::SendIdBroadcast);
    default:
        return MeshActionResult::fail(Failure::Unsupported);
    }
}
} // namespace chat::peer_discovery
