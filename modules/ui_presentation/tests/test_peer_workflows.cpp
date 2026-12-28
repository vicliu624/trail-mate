#include "chat/usecase/peer_actions.h"
#include "communication/discovery.h"
#include "ui/presentation_sources/team_identity.h"
#include "ui_aprs_runtime/contact_adapter.h"

#include <array>
#include <cassert>
#include <cstring>
#include <type_traits>

namespace
{
using namespace communication::business;
using chat::contacts::browseEntry;
using chat::contacts::describePeer;
using chat::contacts::NodeProtocolType;
using chat::contacts::PeerDirectoryItem;
using chat::contacts::peerKey;

void nativeIdentities()
{
    PeerDirectoryItem mt{};
    mt.node_id = 1234;
    mt.protocol = NodeProtocolType::Meshtastic;
    mt.channel = 0;
    const auto key = peerKey(mt);
    assert(key.isValid() && key == browseEntry(mt).key());
    mt.display_name = "Renamed";
    mt.channel = 1;
    mt.is_contact = true;
    mt.has_public_key = true;
    auto profile = describePeer(mt, true);
    assert(profile.key == key && profile.stable && profile.relationship.saved);
    assert(profile.canMessage(PeerAddressing::Direct) && profile.relationship.trust == PeerTrust::KeyKnown);
    mt.key_manually_verified = true;
    assert(describePeer(mt, true).relationship.trust == PeerTrust::VerifiedKey);
    mt.is_ignored = true;
    profile = describePeer(mt, true);
    assert(profile.relationship.ignored && profile.relationship.saved && !profile.capabilities.message);
    mt.node_id = UINT32_MAX;
    assert(!peerKey(mt).isValid());
    mt.node_id = 0;
    assert(!peerKey(mt).isValid());

    PeerDirectoryItem mc{};
    mc.protocol = NodeProtocolType::MeshCore;
    mc.node_id = 1234;
    mc.channel = 7;
    const auto provisional = describePeer(mc, true);
    assert(provisional.key.isValid() && provisional.key != key && !provisional.stable);
    assert(!provisional.capabilities.save && !provisional.capabilities.message);
    mc.meshcore_public_key[0] = 1;
    mc.has_public_key = true;
    auto selected = browseEntry(mc);
    assert(selected.key() != provisional.key);
    auto ambiguous = describePeer(mc, false);
    assert(ambiguous.stable && ambiguous.addressing == PeerAddressing::Ambiguous);
    assert(ambiguous.capabilities.save && !ambiguous.capabilities.message && !ambiguous.capabilities.verify);
    mc.meshcore_public_key.back() = 2;
    assert(!browseEntry(mc).samePeer(selected));
    mc.meshcore_public_key.back() = 0;
    mc.node_id = 5678;
    assert(browseEntry(mc).samePeer(selected));
    assert(describePeer(mc, true).canMessage(PeerAddressing::Direct));
    mc.channel = 8;
    assert(!describePeer(mc, true).capabilities.message);
    selected.identity_size = 255;
    assert(!selected.key().isValid() && !selected.samePeer(selected));

    PeerDirectoryItem rt{};
    rt.protocol = NodeProtocolType::Reticulum;
    rt.reticulum_identity.valid = true;
    rt.reticulum_identity.destination_hash[2] = 7;
    const auto rt_key = peerKey(rt);
    assert(rt_key == browseEntry(rt).key());
    assert(describePeer(rt, false).canMessage(PeerAddressing::Direct));
    rt.protocol = NodeProtocolType::RNode;
    assert(peerKey(rt) == rt_key);
    rt.reticulum_identity.identity_hash[0] = 9;
    assert(peerKey(rt) == rt_key);
    rt.reticulum_identity.destination_hash[2] = 8;
    assert(peerKey(rt) != rt_key);
    rt.key_manually_verified = true;
    assert(describePeer(rt, false).relationship.trust == PeerTrust::LocalTrust);
    rt.protocol = NodeProtocolType::Unknown;
    assert(!peerKey(rt).isValid());
}

void auxiliaryScopes()
{
    communication::ContactView station;
    communication::AprsStationId call;
    call.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
    call.callsign.size = 6;
    station.address = {communication::Protocol::Aprs, call};
    station.favorite = true;
    auto peer = ui::aprs_runtime::resolvePeer(station);
    assert(peer.stable && peer.relationship.saved && peer.relationship.trust == PeerTrust::Unknown);
    assert(!peer.heard_at && peer.canMessage(PeerAddressing::Direct));
    station.last_heard = {};
    station.last_heard.has_epoch = true;
    station.last_heard.epoch_seconds = 456;
    station.last_heard.protocol = communication::Protocol::Aprs;
    station.last_heard.domain = communication::IngressDomain::Local;
    assert(!ui::aprs_runtime::resolvePeer(station).heard_at);
    station.last_heard.domain = communication::IngressDomain::Radio;
    assert(ui::aprs_runtime::resolvePeer(station).heard_at == 456);
    auto& address = std::get<communication::AprsStationId>(station.address.value);
    address.ssid = 7;
    assert(ui::aprs_runtime::stationKey(station.address) != peer.key);
    address.ssid = 16;
    assert(!ui::aprs_runtime::stationKey(station.address).isValid());
    station.address.value = communication::AprsGroupAddress{};
    assert(!ui::aprs_runtime::resolvePeer(station).key.isValid());

    team::ui::TeamUiSnapshot team{};
    team.in_team = team.has_team_id = true;
    team.team_id[0] = 9;
    team.members.emplace_back().node_id = 1234;
    assert(ui::presentation_sources::teamMemberPeer(team, 1234, peer));
    const auto first = peer.key;
    assert(!peer.canMessage(PeerAddressing::Shared) && peer.relationship.trust == PeerTrust::Unknown);
    team.has_team_psk = true;
    assert(ui::presentation_sources::teamMemberPeer(team, 1234, peer));
    assert(peer.canMessage(PeerAddressing::Shared) && !peer.canMessage(PeerAddressing::Direct));
    assert(!peer.capabilities.verify && !peer.capabilities.rename);
    team.team_id[7] ^= 1;
    assert(ui::presentation_sources::teamMemberPeer(team, 1234, peer) && peer.key != first);
    team.pending_join = true;
    assert(!ui::presentation_sources::teamMemberPeer(team, 1234, peer) && !peer.key.isValid());
    team.pending_join = false;
    team.kicked_out = true;
    assert(!ui::presentation_sources::teamMemberPeer(team, 1234, peer));
}

// A new provider uses a realm and an endpoint. Neither byte sequence is a
// NodeId. Reusing the display number, changing routes or reordering the list
// must not change which principal receives the action.
void extension()
{
    constexpr auto owner = static_cast<ChatProtocolKind>(0x80);
    uint8_t address[] = {1, 2, 3, 4, 0, 0, 5};
    const auto selected = PeerKey::fromBytes(owner, address, sizeof(address));
    address[0] = 2;
    const auto other = PeerKey::fromBytes(owner, address, sizeof(address));
    assert(selected != other);
    std::array<Peer, 2> records{};
    records[0].key = selected;
    records[1].key = other;
    for (auto& item : records)
    {
        item.stable = true;
        item.addressing = PeerAddressing::Direct;
        item.capabilities.message = item.capabilities.save = true;
    }
    auto resolve = [&](const PeerKey& requested, Peer& out)
    {
        for (const auto& item : records)
            if (item.key == requested)
            {
                out = item;
                return true;
            }
        return false;
    };
    std::swap(records[0], records[1]);
    Peer refreshed;
    assert(resolveSelected(selected, resolve, refreshed) && refreshed.canMessage(PeerAddressing::Direct));
    records[1].relationship.saved = true;
    records[1].capabilities.message = false;
    assert(resolveSelected(selected, resolve, refreshed) && refreshed.relationship.saved &&
           refreshed.relationship.trust == PeerTrust::Unknown && !refreshed.canMessage(PeerAddressing::Direct));
    assert(!resolveSelected(
        selected, [&](auto, Peer& out)
        { out = records[0]; return true; },
        refreshed));
    assert(!refreshed.key.isValid());
    records[1] = {};
    assert(!resolveSelected(selected, resolve, refreshed));
    auto discovery = DiscoveryCapabilities::passiveOnly();
    assert(!discovery.transmits(DiscoveryIntent::Passive));
    discovery.enable(DiscoveryIntent::RequestPeerInfo);
    assert(discovery.requiresTarget(DiscoveryIntent::RequestPeerInfo));
    assert(!discovery.supports(DiscoveryIntent::AdvertiseFlood));
    assert(!PeerKey::fromBytes(owner, address, 33).isValid());
    assert(!PeerKey::fromBytes(ChatProtocolKind::None, address, sizeof(address)).isValid());
}
} // namespace

int main()
{
    static_assert(std::is_trivially_copyable_v<Peer>);
    static_assert(sizeof(chat::contacts::PeerBrowseEntry) <= 52);
    nativeIdentities();
    auxiliaryScopes();
    extension();
}
