#include "app/app_config.h"
#include "chat/usecase/position_actions.h"
#include "gps/domain/gps_state.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <vector>

namespace
{
using namespace chat;
using namespace chat::position_actions;
constexpr uint32_t epoch = 1700000000U;

class Radio final : public IMeshAdapter
{
  public:
    MeshCapabilities caps{};
    bool ready = true;
    bool accept = true;
    unsigned count = 0;
    uint32_t port = 0;
    MessageId packet = 0;
    NodeId dest = 0;
    ChannelId channel = ChannelId::PRIMARY;
    bool response = false;
    std::vector<uint8_t> payload;

    Radio()
    {
        caps.supports_unicast_appdata = true;
        caps.supports_broadcast_appdata = true;
        caps.supports_position_request = true;
    }
    MeshCapabilities getCapabilities() const override { return caps; }
    NodeId getNodeId() const override { return 77; }
    bool isReady() const override { return ready; }
    void applyConfig(const MeshConfig&) override {}
    bool sendText(ChannelId, const std::string&, MessageId*, NodeId) override { return false; }
    bool pollIncomingText(MeshIncomingText*) override { return false; }
    bool pollIncomingData(MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    bool sendAppData(ChannelId ch, uint32_t app, const uint8_t* bytes, size_t size,
                     NodeId peer, bool, MessageId id, bool want_response) override
    {
        ++count;
        port = app;
        channel = ch;
        packet = id;
        dest = peer;
        response = want_response;
        payload.clear();
        if (size) payload.assign(bytes, bytes + size);
        return accept;
    }
};

void requestWithoutCoordinates()
{
    Radio radio;
    app::AppConfig config;
    config.mesh_protocol = MeshProtocol::Meshtastic;
    config.gps_enabled = false;
    config.primary_channel_has_module_settings = true;
    config.primary_channel_position_precision = 0;
    runtime::MeshtasticRuntime runtime;
    runtime::ProtocolEffectWorkspace workspace;
    ConversationId target(ChannelId::PRIMARY, 42);
    config.meshtastic_config.tx_enabled = false;
    assert(checkTarget(MessageKind::PositionRequest, target, config, &radio) == Status::Restricted);
    config.meshtastic_config.tx_enabled = true;
    const auto result = request(target, config, radio, runtime, workspace, 100, 123);
    assert(result.ok() && result.executed_effect_count == 1 && !result.hasActionResult());
    assert(radio.count == 1 && radio.response && radio.packet == 123 && radio.dest == 42);
    assert(radio.payload.empty() && radio.port == meshtastic_PortNum_POSITION_APP);

    runtime::RuntimeContext context;
    context.now_ms = 101 + runtime::kMeshtasticAppActionTimeoutMs;
    workspace.primary.clear();
    runtime.tick(context, workspace.primary);
    assert(workspace.primary.size() == 1);
    const auto& timeout = std::get<runtime::EmitActionResultEffect>(*workspace.primary.items.begin());
    assert(timeout.peer == 42 && timeout.request_id == 123 && timeout.state == runtime::ProtocolActionState::TimedOut);

    for (const NodeId id : {0U, 77U, 0xFFFFFFFFU})
    {
        target.peer = id;
        assert(!request(target, config, radio, runtime, workspace, 110, 124).executed_effect_count);
    }
    target.peer = 42;
    radio.caps.supports_position_request = false;
    assert(!request(target, config, radio, runtime, workspace, 110, 125).executed_effect_count);
    radio.caps.supports_position_request = true;
    target.protocol = MeshProtocol::Reticulum;
    assert(!request(target, config, radio, runtime, workspace, 110, 126).executed_effect_count);
    assert(radio.count == 1);
}

void currentReportAndWaypoint()
{
    Radio radio;
    app::AppConfig config;
    config.mesh_protocol = MeshProtocol::Meshtastic;
    ConversationId target(ChannelId::PRIMARY, 42);
    gps::GpsState fix;
    fix.valid = true;
    fix.lat = 0;
    fix.lng = -10;
    fix.age = 5000;
    fix.has_alt = true;
    fix.alt_m = 120;
    CurrentShare share;
    auto send = [&](MessageKind kind = MessageKind::PositionReport)
    {
        return share.send(kind, target, config, &radio, fix, 100, epoch, "Camp", "Water");
    };
    fix.simulated = true;
    assert(!runtime::currentPositionInput(fix, epoch).valid);
    assert(send() == Status::NoFix && send(MessageKind::Waypoint) == Status::NoFix && !radio.count);
    fix.simulated = false;
    const auto automatic = runtime::currentPositionInput(fix, epoch);
    assert(automatic.valid && automatic.timestamp_s == epoch - 5);
    config.meshtastic_config.tx_enabled = false;
    assert(send() == Status::Restricted && !radio.count);
    config.meshtastic_config.tx_enabled = true;
    assert(send() == Status::Queued);
    assert(radio.port == meshtastic_PortNum_POSITION_APP && radio.dest == 42 && !radio.response);
    auto input = pb_istream_from_buffer(radio.payload.data(), radio.payload.size());
    meshtastic_Position report = meshtastic_Position_init_zero;
    assert(pb_decode(&input, meshtastic_Position_fields, &report));
    assert(report.has_latitude_i && report.latitude_i == 0 && report.longitude_i == -100000000);
    assert(report.timestamp == epoch - 5 && report.has_altitude && report.altitude == 120);
    target = ConversationId(ChannelId::SECONDARY);
    assert(send(MessageKind::Waypoint) == Status::Restricted);
    config.secondary_enabled = true;
    config.secondary_channel_has_module_settings = true;
    config.secondary_channel_position_precision = 32;
    assert(send(MessageKind::Waypoint) == Status::Queued);
    assert(radio.port == meshtastic_PortNum_WAYPOINT_APP && !radio.dest && radio.channel == ChannelId::SECONDARY);
    input = pb_istream_from_buffer(radio.payload.data(), radio.payload.size());
    meshtastic_Waypoint point = meshtastic_Waypoint_init_zero;
    assert(pb_decode(&input, meshtastic_Waypoint_fields, &point));
    assert(point.id == epoch && point.expire == epoch + 86400 && point.longitude_i == -100000000);
    assert(!std::strcmp(point.name, "Camp") && !std::strcmp(point.description, "Water"));

    for (const auto kind : {MessageKind::PositionReport, MessageKind::Waypoint})
    {
        assert(checkCurrent(kind, target, config, &radio, fix) == Status::Ready);
        config.secondary_channel_position_precision = 12;
        assert(send(kind) == Status::Restricted);
        config.secondary_channel_position_precision = 32;
        config.gps_enabled = false;
        assert(send(kind) == Status::Restricted);
        config.gps_enabled = true;
        fix.age = 5001;
        assert(send(kind) == Status::NoFix);
        fix.age = 0;
        fix.valid = false;
        assert(send(kind) == Status::NoFix);
        fix.valid = true;
        fix.lat = NAN;
        assert(send(kind) == Status::NoFix);
        fix.lat = 0;
    }
    assert(send(MessageKind::PositionRequest) == Status::Unsupported);
    radio.ready = false;
    assert(send() == Status::Offline);
    radio.ready = true;
    radio.caps.supports_broadcast_appdata = false;
    assert(send() == Status::Unsupported);
    radio.caps.supports_broadcast_appdata = true;
    target.channel = ChannelId::TEAM;
    assert(send() == Status::Unsupported);
    target = ConversationId(ChannelId::PRIMARY);
    target.reticulum_identity.valid = true;
    assert(send() == Status::Unsupported);
    for (const auto protocol : {MeshProtocol::Reticulum, MeshProtocol::RNode, MeshProtocol::MeshCore})
    {
        target = ConversationId(ChannelId::PRIMARY, 42, protocol);
        assert(send() == Status::Unsupported);
        config.mesh_protocol = protocol;
        assert(send() == Status::Unsupported);
    }
    assert(radio.count == 2);
    config.mesh_protocol = MeshProtocol::Meshtastic;
    target = ConversationId(ChannelId::PRIMARY, 42);
    radio.accept = false;
    assert(send() == Status::SendFailed && radio.count == 3);
}
} // namespace

int main()
{
    requestWithoutCoordinates();
    currentReportAndWaypoint();
}
