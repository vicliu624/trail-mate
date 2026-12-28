#include "app/app_config.h"
#include "chat/usecase/peer_discovery.h"
#include <cassert>

namespace
{
using namespace chat;
using namespace chat::peer_discovery;
using Intent = DiscoveryIntent;
using Failure = MeshOperationFailure;
constexpr auto mt = MeshProtocol::Meshtastic;
constexpr auto mc = MeshProtocol::MeshCore;
constexpr auto rt = MeshProtocol::Reticulum;
constexpr auto passive = DiscoveryCapabilities::passiveOnly();
static_assert(sizeof(DiscoveryCapabilities) == 1);
static_assert(passive.supports(Intent::Passive) && !passive.transmits(Intent::Passive));
static_assert(!passive.supports(Intent::BroadcastIdentity) && !passive.supports(Intent::ScanNeighbors));
static_assert(!passive.supports(static_cast<Intent>(255)));

class Radio final : public IMeshAdapter
{
  public:
    MeshProtocol active = mt;
    MeshCapabilities caps{};
    bool ready = true;
    bool updating_identity = false;
    unsigned requests = 0;
    unsigned announces = 0;
    unsigned discoveries = 0;
    MeshDiscoveryAction last{};
    MeshActionResult admission = MeshActionResult::success();

    MeshCapabilities getCapabilities() const override { return caps; }
    MeshProtocol backendProtocol() const override { return active; }
    NodeId getNodeId() const override { return 77; }
    bool isReady() const override { return ready; }
    void applyConfig(const MeshConfig&) override {}
    bool sendText(ChannelId, const std::string&, MessageId*, NodeId) override { return false; }
    bool pollIncomingText(MeshIncomingText*) override { return false; }
    bool pollIncomingData(MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    bool sendAppData(ChannelId, uint32_t, const uint8_t*, size_t, NodeId, bool, MessageId, bool) override { return false; }
    bool requestNodeInfo(NodeId peer, bool response) override
    {
        assert(peer == 42 && response && ready);
        ++requests;
        return true;
    }
    bool broadcastSelfIdentity() override
    {
        if (!ready && !updating_identity) return false;
        ++announces;
        return true;
    }
    MeshActionResult triggerDiscoveryActionDetailed(MeshDiscoveryAction action) override
    {
        ++discoveries;
        last = action;
        return admission;
    }
};

void requests()
{
    app::AppConfig cfg;
    Radio radio;
    for (auto owner : {mt, mc})
    {
        cfg.mesh_protocol = radio.active = owner;
        const auto prior = radio.requests;
        radio.caps.supports_node_info = true;
        radio.caps.supports_node_info_query = false;
        ConversationId direct(ChannelId::PRIMARY, 42, owner);
        auto query = [&]
        { return submit(owner, cfg, &radio, Intent::RequestPeerInfo, &direct); };
        assert(query().failure == Failure::Unsupported);
        radio.caps.supports_node_info_query = true;
        assert(capabilities(owner, cfg, &radio).requiresTarget(Intent::RequestPeerInfo));
        assert(!submit(owner, cfg, &radio, Intent::RequestPeerInfo).ok);
        for (NodeId id : {0U, 77U, 0xFFFFFFFFU})
        {
            direct.peer = id;
            assert(query().failure == Failure::InvalidInput);
        }
        direct.peer = 42;
        direct.channel = ChannelId::TEAM;
        assert(!query().ok);
        direct.channel = ChannelId::PRIMARY;
        direct.protocol = rt;
        assert(!query().ok);
        direct.protocol = owner;
        direct.reticulum_identity.valid = true;
        assert(!query().ok);
        direct.reticulum_identity.valid = false;
        radio.active = rt;
        assert(!query().ok);
        radio.active = owner;
        cfg.mesh_protocol = rt;
        assert(!query().ok);
        cfg.mesh_protocol = owner;
        cfg.activeMeshConfig().tx_enabled = false;
        assert(query().failure == Failure::TxDisabled);
        cfg.activeMeshConfig().tx_enabled = true;
        radio.ready = false;
        assert(query().failure == Failure::NotReady);
        radio.ready = true;
        assert(radio.requests == prior);
        assert(query().ok && radio.requests == prior + 1);
    }
    assert(!radio.announces && !radio.discoveries);
}

void discoveryAndIdentity()
{
    app::AppConfig cfg;
    Radio radio;
    cfg.mesh_protocol = mt;
    auto run = [&](Intent intent)
    { return submit(cfg.mesh_protocol, cfg, &radio, intent); };
    assert(!run(Intent::Passive).ok && !run(Intent::BroadcastIdentity).ok);
    assert(!run(Intent::ScanNeighbors).ok);
    radio.caps.supports_node_info = true;
    radio.caps.supports_node_info_query = true;
    radio.caps.supports_node_info_reannounce = true;
    assert(!run(Intent::ScanNeighbors).ok);
    assert(run(Intent::BroadcastIdentity).ok && radio.announces == 1);
    radio.caps.supports_discovery_actions = true;
    struct Unbound
    {
        MeshProtocol mesh_protocol = mt;
        const MeshConfig* meshConfigFor(MeshProtocol) const { return nullptr; }
    };
    const auto disabled = capabilities(mt, Unbound{}, &radio);
    assert(disabled.supports(Intent::Passive) && !disabled.supports(Intent::ScanNeighbors));
    assert(!disabled.supports(Intent::BroadcastIdentity) && !disabled.supports(Intent::RequestPeerInfo));
    assert(!submit(mt, Unbound{}, &radio, Intent::BroadcastIdentity).ok);
    const auto mt_caps = capabilities(mt, cfg, &radio);
    assert(mt_caps.transmits(Intent::ScanNeighbors) && !mt_caps.requiresTarget(Intent::ScanNeighbors));
    assert(!run(Intent::AdvertiseLocal).ok && !run(Intent::AdvertiseFlood).ok);
    cfg.meshtastic_config.tx_enabled = false;
    assert(run(Intent::ScanNeighbors).failure == Failure::TxDisabled);
    cfg.meshtastic_config.tx_enabled = true;
    assert(run(Intent::ScanNeighbors).ok && radio.last == MeshDiscoveryAction::ScanLocal);
    cfg.mesh_protocol = radio.active = mc;
    assert(!submit(mt, cfg, &radio, Intent::ScanNeighbors).ok);
    assert(run(Intent::AdvertiseLocal).ok && radio.last == MeshDiscoveryAction::SendIdLocal);
    assert(run(Intent::AdvertiseFlood).ok && radio.last == MeshDiscoveryAction::SendIdBroadcast);
    radio.admission = MeshActionResult::fail(Failure::Busy, 1234);
    const auto held = run(Intent::ScanNeighbors);
    assert(!held.ok && held.failure == Failure::Busy && held.detail == 1234);
    const ConversationId peer(ChannelId::PRIMARY, 42, mc);
    assert(!submit(mc, cfg, &radio, Intent::AdvertiseFlood, &peer).ok);
    assert(!run(static_cast<Intent>(255)).ok);
    assert(!submit(mc, cfg, nullptr, Intent::AdvertiseLocal).ok);

    cfg.mesh_protocol = radio.active = rt;
    assert(!run(Intent::ScanNeighbors).ok && !run(Intent::AdvertiseFlood).ok);
    const ConversationId shortened(ChannelId::PRIMARY, 42, rt);
    assert(!submit(rt, cfg, &radio, Intent::RequestPeerInfo, &shortened).ok);
    cfg.reticulumConfig().reticulum_anonymous_peer = true;
    assert(run(Intent::BroadcastIdentity).failure == Failure::TxDisabled);
    cfg.reticulumConfig().reticulum_anonymous_peer = false;
    radio.caps.supports_node_info_reannounce = false;
    assert(!run(Intent::BroadcastIdentity).ok);
    radio.caps.supports_node_info_reannounce = true;
    assert(submit(MeshProtocol::RNode, cfg, &radio, Intent::BroadcastIdentity).ok);
    radio.ready = false;
    assert(!run(Intent::BroadcastIdentity).ok);
    radio.updating_identity = true;
    assert(run(Intent::BroadcastIdentity).ok);
    cfg.reticulumConfig().tx_enabled = false;
    assert(run(Intent::BroadcastIdentity).failure == Failure::TxDisabled);
    assert(radio.announces == 3 && radio.discoveries == 4 && !radio.requests);
}
} // namespace

int main()
{
    requests();
    discoveryAndIdentity();
}
