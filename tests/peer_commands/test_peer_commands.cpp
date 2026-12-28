#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/usecase/peer_commands.h"
#include "ui/presentation_sources/peer_commands.h"

#include <cassert>
#include <cstring>

namespace
{
using namespace chat;
using namespace chat::peer_commands;
namespace display = ::ui::presentation_sources::peer_commands;
constexpr auto rt = MeshProtocol::Reticulum;

class Storage final : public IMeshPeerDirectoryBlobStore
{
  public:
    MeshPeerDirectoryBlobLoadResult loadBlob(std::vector<uint8_t>&) override
    {
        return MeshPeerDirectoryBlobLoadResult::Missing;
    }
    bool saveBlob(const uint8_t*, std::size_t) override { return true; }
    void clearBlob() override {}
};

struct Transport
{
    MeshProtocol active = rt;
    MeshCapabilities caps{};
    MeshProtocol backendProtocol() const { return active; }
    MeshCapabilities getCapabilities() const { return caps; }
};

struct Service
{
    MeshProtocol active = rt;
    unsigned pings = 0;
    unsigned calls = 0;
    ReticulumPeerIdentity recipient{};
    MeshActionResult next = MeshActionResult::success();
    MeshProtocol getActiveProtocol() const { return active; }
    MeshActionResult pingReticulumDestination(const ReticulumPeerIdentity& peer)
    {
        ++pings;
        recipient = peer;
        return next;
    }
    MeshActionResult startReticulumAudioCall(const ReticulumPeerIdentity& peer)
    {
        ++calls;
        recipient = peer;
        return next;
    }
};

ConversationId address(uint8_t prefix)
{
    ConversationId id(ChannelId::PRIMARY, 0, rt);
    uint8_t destination[kReticulumPeerHashSize]{prefix};
    id.reticulum_identity = makeReticulumDestinationIdentity(destination);
    return id;
}
} // namespace

int main()
{
    Storage storage;
    MeshPeerDirectoryCore directory(storage);
    directory.setAutoSaveEnabled(false);
    assert(directory.beginEmpty().succeeded());
    contacts::ContactService contacts(directory);
    contacts.setActiveProtocol(rt);
    app::AppConfig config;
    config.mesh_protocol = rt;
    Transport adapter;
    Service service;
    adapter.caps.supports_reticulum_destination_ping = true;
    adapter.caps.supports_reticulum_audio_call = true;

    // Two complete destinations share an all-zero numeric suffix. A
    // transcript retains only the destination, never the identity hash.
    const auto first = historyTarget(address(0xA1));
    const auto second = historyTarget(address(0xB2));
    const Target card{first.selected};
    const auto choices = [&](const Target& target)
    { return available(target, contacts, service.active, config, &adapter); };
    unsigned submissions = 0;
    const auto send = [&](const Target& target, Command command)
    {
        return submit(target, command, contacts, service, config, &adapter, [&](const auto& recipient)
                      {
                          assert(sameReticulumDestinationHash(recipient, target.selected.identity().reticulum));
                          ++submissions; });
    };
    assert(!choices(card).ping && !choices(card).call);
    assert(choices(first).ping && !choices(first).call);
    assert(send(first, Command::Ping).ok);
    assert(!send(first, Command::Call).ok);
    assert(submissions == 1 && service.pings == 1 && service.calls == 0);

    for (uint8_t prefix : {0xA1, 0xB2})
    {
        auto identity = address(prefix).reticulum_identity;
        identity.identity_hash[0] = prefix + 1;
        contacts::NodeUpdate update{};
        update.has_protocol = true;
        update.protocol = static_cast<uint8_t>(rt);
        update.reticulum_identity = identity;
        contacts.applyNodeUpdate(0, update);
    }
    contacts::PeerDirectoryItem row{};
    assert(readDetails(contacts, second, row));
    assert(row.reticulum_identity.identity_hash[0] == 0xB3);
    assert(readDetails(contacts, first, row));
    assert(row.reticulum_identity.identity_hash[0] == 0xA2);
    const display::AddressLabels labels(row.reticulum_identity);
    assert(!std::strcmp(labels.destination, "A1000000000000000000000000000000"));
    assert(!std::strcmp(labels.identity, "A2000000000000000000000000000000"));
    assert(!std::strcmp(display::AddressLabels(address(0xA1).reticulum_identity).identity, "--"));
    assert(choices(card).call && choices(card).ping);
    assert(send(card, Command::Call).ok && service.recipient.identity_hash[0] == 0xA2);
    adapter.caps.supports_reticulum_destination_ping = false;
    assert(!choices(card).ping && choices(card).call && !send(card, Command::Ping).ok);
    adapter.caps.supports_reticulum_destination_ping = true;
    adapter.caps.supports_reticulum_audio_call = false;
    assert(choices(card).ping && !choices(card).call && !send(card, Command::Call).ok);
    adapter.caps.supports_reticulum_audio_call = true;

    // Each change occurs after the menu appeared. No stale click may
    // publish a loading overlay or issue a command.
    assert(contacts.setNodeIgnored(card.selected, true));
    assert(!send(card, Command::Call).ok && !send(first, Command::Ping).ok);
    assert(choices(second).ping);
    assert(contacts.setNodeIgnored(card.selected, false));
    config.reticulumConfig().reticulum_anonymous_peer = true;
    assert(!send(card, Command::Call).ok);
    config.reticulumConfig().reticulum_anonymous_peer = false;
    auto& group = config.reticulumConfig().reticulum_groups[0];
    group.enabled = true;
    group.identity = address(0xA1).reticulum_identity;
    assert(!send(first, Command::Ping).ok && !send(card, Command::Call).ok);
    assert(choices(second).ping);
    group = {};
    config.reticulumConfig().tx_enabled = false;
    assert(!send(first, Command::Ping).ok);
    config.reticulumConfig().tx_enabled = true;
    adapter.active = MeshProtocol::Meshtastic;
    assert(!send(card, Command::Call).ok);
    adapter.active = rt;
    service.active = MeshProtocol::MeshCore;
    assert(!send(first, Command::Ping).ok);
    service.active = rt;
    config.mesh_protocol = MeshProtocol::Meshtastic;
    assert(!send(card, Command::Call).ok);
    config.mesh_protocol = rt;
    auto invalid = address(0xA1);
    invalid.channel = ChannelId::TEAM;
    assert(!send(historyTarget(invalid), Command::Ping).ok);
    assert(!send(historyTarget(address(0)), Command::Ping).ok);
    assert(!send(historyTarget(ConversationId(ChannelId::PRIMARY, 42, rt)), Command::Ping).ok);
    assert(!send(historyTarget(ConversationId(ChannelId::PRIMARY, 42, MeshProtocol::Meshtastic)), Command::Ping).ok);
    assert(submissions == 2 && service.pings == 1 && service.calls == 1);

    service.next = MeshActionResult::fail(MeshOperationFailure::NotReady, 1);
    assert(!std::strcmp(display::failureMessage(Command::Ping, send(first, Command::Ping)), "Path requested"));
    service.next = MeshActionResult::fail(MeshOperationFailure::NotReady, 2);
    assert(!std::strcmp(display::failureMessage(Command::Ping, send(first, Command::Ping)), "Path pending"));
    service.next = MeshActionResult::fail(MeshOperationFailure::Busy);
    assert(!std::strcmp(display::failureMessage(Command::Call, send(card, Command::Call)), "Call already active"));
    assert(contacts.removeNode(card.selected));
    assert(!send(card, Command::Ping).ok && !send(card, Command::Call).ok);
    assert(submissions == 5 && service.calls == 2 && service.pings == 3);
    assert(choices(second).ping && choices(first).ping);
}
