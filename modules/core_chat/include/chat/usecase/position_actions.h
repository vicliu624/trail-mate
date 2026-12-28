#pragma once

#include "../../../../core_communication/include/communication/message.h"
#include "../../../../core_communication/include/communication/position.h"
#include "chat/runtime/mesh_adapter_protocol_effect_executor.h"
#include "chat/runtime/meshtastic_runtime.h"
#include "chat/runtime/protocol_runtime_factory.h"

namespace chat::position_actions
{
using ::communication::business::MessageKind;

enum class Status : uint8_t
{
    Ready,
    Offline,
    Unsupported,
    Restricted,
    NoFix,
    EncodeFailed,
    SendFailed,
    Queued
};

template <typename Config>
Status checkTarget(MessageKind kind, const ConversationId& target, const Config& config, const IMeshAdapter* adapter)
{
    if (!adapter || !adapter->isReady()) return Status::Offline;
    // A non-native identifier must never be normalized to a broadcast.
    if (target.protocol != config.mesh_protocol || target.protocol != MeshProtocol::Meshtastic ||
        adapter->backendProtocol() != target.protocol ||
        target.reticulum_identity.valid || target.peer == 0xFFFFFFFFU ||
        !infra::validMeshChannel(target.protocol, target.channel))
        return Status::Unsupported;
    const auto* settings = config.meshConfigFor(target.protocol);
    if (!settings || !settings->tx_enabled) return Status::Restricted;
    const bool secondary = target.channel == ChannelId::SECONDARY;
    if (!(secondary ? config.secondary_enabled : config.primary_enabled)) return Status::Restricted;
    const auto caps = adapter->getCapabilities();
    if (!(target.peer ? caps.supports_unicast_appdata : caps.supports_broadcast_appdata))
        return Status::Unsupported;
    if (kind == MessageKind::PositionRequest)
        return target.peer && target.peer != adapter->getNodeId() && caps.supports_position_request
                   ? Status::Ready
                   : Status::Unsupported;
    if (kind != MessageKind::PositionReport && kind != MessageKind::Waypoint) return Status::Unsupported;
    // Both explicit actions below publish exact current coordinates. A
    // waypoint must not circumvent a channel's precision limit.
    const bool configured = secondary ? config.secondary_channel_has_module_settings : config.primary_channel_has_module_settings;
    const auto precision = secondary ? config.secondary_channel_position_precision : config.primary_channel_position_precision;
    if (!config.gps_enabled || (configured && precision != 32)) return Status::Restricted;
    return Status::Ready;
}

template <typename Config, typename Fix>
Status checkCurrent(MessageKind kind, const ConversationId& target, const Config& config, const IMeshAdapter* adapter, const Fix& fix)
{
    if (kind != MessageKind::PositionReport && kind != MessageKind::Waypoint) return Status::Unsupported;
    const auto status = checkTarget(kind, target, config, adapter);
    if (status != Status::Ready) return status;
    return ::communication::position::currentDevice(fix) ? Status::Ready : Status::NoFix;
}

namespace detail
{
template <typename Intent>
runtime::MeshProtocolFacadeResult dispatch(MeshProtocol protocol, IMeshAdapter& adapter, runtime::IProtocolRuntime& protocol_runtime,
                                           runtime::ProtocolEffectWorkspace& workspace, uint32_t now_ms, const Intent& intent)
{
    runtime::RuntimeContext context{};
    context.protocol = protocol;
    context.self_node = adapter.getNodeId();
    context.now_ms = now_ms;
    runtime::FixedProtocolRuntimeContextProvider provider(context);
    runtime::MeshAdapterProtocolEffectExecutor executor(adapter);
    runtime::MeshProtocolFacade facade(protocol_runtime, executor, provider, workspace);
    return facade.executeIntent(intent);
}
} // namespace detail

// A request carries no local coordinates. Keep the caller's long-lived
// runtime and workspace for the asynchronous response and timeout.
template <typename Config>
runtime::MeshProtocolFacadeResult request(const ConversationId& target, const Config& config, IMeshAdapter& adapter,
                                          runtime::IProtocolRuntime& protocol_runtime, runtime::ProtocolEffectWorkspace& workspace,
                                          uint32_t now_ms, MessageId request_id)
{
    if (checkTarget(MessageKind::PositionRequest, target, config, &adapter) != Status::Ready) return {};
    runtime::ExchangePositionIntent intent{};
    intent.channel = target.channel;
    intent.peer = target.peer;
    intent.request_id = request_id;
    return detail::dispatch(target.protocol, adapter, protocol_runtime, workspace, now_ms, intent);
}

// Keep protocol scratch with the caller. No runtime is created for a
// capability check, and an embedded caller can reuse existing storage.
struct CurrentShare
{
    runtime::MeshtasticRuntime runtime;
    runtime::ProtocolEffectWorkspace workspace;

    template <typename Config, typename Fix>
    Status send(MessageKind kind, const ConversationId& target, const Config& config, IMeshAdapter* adapter, const Fix& fix,
                uint32_t now_ms, uint32_t now_s, const char* name = "", const char* description = "")
    {
        const auto status = checkCurrent(kind, target, config, adapter, fix);
        if (status != Status::Ready) return status;
        runtime::MeshProtocolFacadeResult result{};
        if (kind == MessageKind::Waypoint)
        {
            runtime::ShareWaypointIntent intent{};
            intent.channel = target.channel;
            intent.peer = target.peer;
            intent.valid = true;
            intent.latitude_deg = fix.lat;
            intent.longitude_deg = fix.lng;
            intent.id = now_s;
            intent.expire = now_s + 86400U;
            intent.name = name;
            intent.description = description;
            result = detail::dispatch(target.protocol, *adapter, runtime, workspace, now_ms, intent);
        }
        else
        {
            runtime::SharePositionIntent intent{};
            intent.channel = target.channel;
            intent.peer = target.peer;
            intent.valid = true;
            intent.latitude_deg = fix.lat;
            intent.longitude_deg = fix.lng;
            intent.has_altitude = fix.has_alt;
            intent.altitude_m = fix.alt_m;
            intent.has_speed = fix.has_speed;
            intent.speed_mps = fix.speed_mps;
            intent.has_course = fix.has_course;
            intent.course_deg = fix.course_deg;
            intent.satellites = fix.satellites;
            intent.timestamp_s = ::communication::position::measurementEpoch(now_s, fix.age);
            result = detail::dispatch(target.protocol, *adapter, runtime, workspace, now_ms, intent);
        }
        if (result.hasActionResult() || !result.executed_effect_count) return Status::EncodeFailed;
        return result.ok() ? Status::Queued : Status::SendFailed;
    }
};
} // namespace chat::position_actions
