#include "app/linux_app_services.h"
#include "chat/domain/contact_types.h"
#include "chat/infra/peer_chat_target.h"
#include "chat/linux_sqlite_chat_store.h"
#include "chat/usecase/contact_service.h"
#include "chat/usecase/peer_actions.h"
#include "uconsole/uconsole_chat_workspace_model.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{

struct TestTransport
{
    ::chat::ChatMessage stored{};
    int sent = 0;
    int retried = 0;

    bool canSendToConversation(const ::chat::ConversationId&) const { return true; }
    ::chat::MeshSendResult sendTextToConversationDetailed(const ::chat::ConversationId&, const std::string&)
    {
        ++sent;
        return ::chat::MeshSendResult::success(5);
    }
    const ::chat::ChatMessage* getMessageForProtocol(::chat::MessageId, ::chat::MeshProtocol) const
    {
        return &stored;
    }
    bool resendFailedForProtocol(::chat::MessageId, ::chat::MeshProtocol)
    {
        ++retried;
        return true;
    }
};

void set_env_var(const char* name, const std::string& value)
{
    setenv(name, value.c_str(), 1);
}

} // namespace

int main()
{
    const auto root =
        std::filesystem::temp_directory_path() /
        "trailmate_uconsole_chat_workspace_smoke";

    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "settings", ec);
    std::filesystem::create_directories(root / "sd", ec);
    std::filesystem::create_directories(root / "cache", ec);

    set_env_var("TRAIL_MATE_SETTINGS_ROOT", (root / "settings").string());
    set_env_var("TRAIL_MATE_SD_ROOT", (root / "sd").string());
    set_env_var("TRAIL_MATE_CACHE_ROOT", (root / "cache").string());
    set_env_var("TRAIL_MATE_LORA_DISABLE", "1");
    set_env_var("TRAIL_MATE_GPS_VALID", "0");

    trailmate::linux_app::LinuxAppServices services;
    if (!services.switchMeshProtocol(::chat::MeshProtocol::Meshtastic, false)) return 1;
    trailmate::uconsole::UConsoleChatWorkspaceModel model(services);

    ::chat::contacts::NodeUpdate node{};
    node.short_name = "AAEC";
    node.long_name = "lilygo-AAEC";
    node.has_last_seen = true;
    node.last_seen = 123456U;
    node.has_protocol = true;
    node.protocol =
        static_cast<std::uint8_t>(::chat::contacts::NodeProtocolType::Meshtastic);
    node.has_channel = true;
    node.channel = 0;
    node.has_hops_away = true;
    node.hops_away = 2;
    node.has_snr = true;
    node.snr = 6.5F;
    node.has_rssi = true;
    node.rssi = -72.0F;
    node.has_position = true;
    node.position.valid = true;
    node.position.latitude_i = 312304000;
    node.position.longitude_i = 1214737000;
    services.contacts().applyNodeUpdate(0x0C16AAECU, node);

    const auto snapshot =
        model.snapshot(12, 20, trailmate::uconsole::ChatThreadSortMode::LastSeen);
    bool found_node_thread = false;
    std::size_t node_index = 0;
    for (std::size_t index = 0; index < snapshot.conversations.size(); ++index)
    {
        const auto& item = snapshot.conversations[index];
        if (item.id.peer == 0x0C16AAECU)
        {
            found_node_thread = true;
            node_index = index;
            assert(item.group == "Nearby");
            assert(item.title == "lilygo-AAEC");
            assert(item.preview.empty());
            assert(item.facts.find("hops 2") != std::string::npos);
        }
    }
    assert(found_node_thread);

    assert(model.selectConversationAt(node_index,
                                      12,
                                      trailmate::uconsole::ChatThreadSortMode::
                                          LastSeen));
    const auto selected =
        model.snapshot(12, 20, trailmate::uconsole::ChatThreadSortMode::LastSeen);
    assert(selected.active_conversation.peer == 0x0C16AAECU);
    assert(!selected.nodes.empty());
    assert(selected.nodes.front().node_id == 0x0C16AAECU);
    assert(selected.nodes.front().title == "lilygo-AAEC");

    const auto details = model.nodeDetails(0x0C16AAECU);
    assert(details.found);
    assert(details.has_position);
    assert(details.lat > 31.0);
    assert(details.lon > 121.0);
    assert(!details.sections.empty());

    // A contact label is untrusted presentation data, never a Team address.
    node.long_name = "Team Rescue";
    services.contacts().applyNodeUpdate(0x0C16AAECU, node);
    const auto renamed = model.snapshot(12, 20);
    bool found_direct = false;
    for (const auto& item : renamed.conversations)
    {
        if (item.id.peer != 0x0C16AAECU) continue;
        assert(item.direct && !item.team && !item.broadcast);
        found_direct = true;
    }
    assert(found_direct);
    assert(!model.selectConversation({::chat::ChannelId::TEAM, 0, ::chat::MeshProtocol::Meshtastic}));

    assert(!model.selectNodeConversation(0xDEAD0001U));
    assert(!model.selectConversation({::chat::ChannelId::PRIMARY, 0x0C16AAECU, ::chat::MeshProtocol::MeshCore}));
    assert(!model.selectConversation({::chat::ChannelId::PRIMARY, UINT32_MAX, ::chat::MeshProtocol::Meshtastic}));
    assert(!model.selectConversation({::chat::ChannelId::PRIMARY, 0, static_cast<::chat::MeshProtocol>(5)}));
    assert(model.snapshot(12, 20).active_conversation == selected.active_conversation);

    // Selection and background refresh never acknowledge rows. A later RX
    // between layout and confirmation must remain unread.
    trailmate::linux_app::LinuxSqliteChatStore store;
    assert(store.persistenceCapability() == ::chat::ChatStorePersistence::Persistent);
    ::chat::ChatMessage incoming;
    incoming.from = incoming.peer = selected.active_conversation.peer;
    incoming.msg_id = 81;
    incoming.timestamp = 123460U;
    incoming.status = ::chat::MessageStatus::Incoming;
    incoming.text = "visible";
    assert(store.appendIncomingDurably(incoming));
    assert(model.selectConversation(selected.active_conversation));
    assert(model.acknowledgeVisible(model.snapshot(12, 0)));
    const auto first = model.snapshot(12, 7);
    assert(first.messages.size() == 1 && first.incoming.sequence && first.incoming_row == 0);
    assert(store.getUnread(selected.active_conversation) == 1);
    ++incoming.msg_id;
    ++incoming.timestamp;
    incoming.text = "arrived during layout";
    assert(store.appendIncomingDurably(incoming));
    assert(model.acknowledgeVisible(first));
    assert(model.acknowledgeVisible(first));
    assert(store.getUnread(selected.active_conversation) == 1);
    const auto second = model.snapshot(12, 7);
    assert(second.incoming_row == 1 && second.incoming.sequence != first.incoming.sequence);
    assert(model.selectPrimaryConversation());
    assert(!model.acknowledgeVisible(second));
    assert(store.getUnread(selected.active_conversation) == 1);
    assert(model.selectConversation(selected.active_conversation));
    assert(model.acknowledgeVisible(model.snapshot(12, 7)));
    assert(store.getUnread(selected.active_conversation) == 0);

    ::chat::contacts::PeerDirectoryItem candidate{};
    candidate.node_id = 77;
    ::chat::ConversationId destination;
    assert(!::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::Meshtastic, destination));
    candidate.protocol = ::chat::contacts::NodeProtocolType::MeshCore;
    candidate.channel = 7;
    // A provisional numeric address is convertible for browsing, but the
    // business capability must remain disabled until a complete key exists.
    assert(!::chat::contacts::describePeer(candidate, true).capabilities.message);
    assert(::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::MeshCore, destination));
    assert(destination.peer == 77 && uint8_t(destination.channel) == 7);
    candidate.channel = 8;
    assert(!::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::MeshCore, destination));
    candidate.channel = 0;
    candidate.protocol = ::chat::contacts::NodeProtocolType::Reticulum;
    assert(!::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::Reticulum, destination));
    const uint8_t hash[16] = {1};
    candidate.reticulum_identity = ::chat::makeReticulumDestinationIdentity(hash);
    assert(::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::Reticulum, destination));
    assert(destination.peer == 0 && ::chat::infra::isDirectThread(destination));
    assert(::chat::sameReticulumDestinationHash(destination.reticulum_identity, hash));
    assert(!::chat::infra::peerChatTarget(candidate, ::chat::MeshProtocol::MeshCore, destination));

    assert(services.switchMeshProtocol(::chat::MeshProtocol::MeshCore, false));
    const ::chat::ConversationId seventh(static_cast<::chat::ChannelId>(7), 0, ::chat::MeshProtocol::MeshCore);
    assert(model.selectConversation(seventh));
    const auto disabled = model.snapshot(64, 0);
    assert(disabled.active_title == "Slot 7 broadcast" && !disabled.can_send);
    assert(!model.sendText("must not be queued"));
    assert(model.snapshot(64, 0).action_status == "Channel disabled.");
    ::chat::contacts::NodeUpdate update{};
    update.has_protocol = true;
    update.protocol = static_cast<uint8_t>(::chat::MeshProtocol::MeshCore);
    update.short_name = "MC";
    services.contacts().applyNodeUpdate(77, update);
    ::chat::contacts::PeerBrowseEntry provisional;
    assert(services.contacts().findEntry(77, provisional));
    assert(!model.selectNodeConversation(provisional));
    const auto provisional_page = model.snapshot(64, 0);
    bool browsable = false;
    for (const auto& item : provisional_page.nodes)
        if (item.peer.samePeer(provisional)) browsable = !item.can_message;
    assert(browsable);

    ::chat::contacts::NodePositionOrigin::Address key{77};
    key.back() = 1;
    update.meshcore_public_key = &key;
    services.contacts().applyNodeUpdate(77, update);
    ::chat::contacts::PeerBrowseEntry original;
    assert(services.contacts().findEntry(77, original));
    assert(original.key().size == 32);
    assert(model.selectNodeConversation(original));
    const auto saved = model.bindConversation(model.activeConversation());
    assert(saved.peer.samePeer(original));
    TestTransport transport;
    ::chat::ChatMessage failed;
    failed.protocol = saved.id.protocol;
    failed.channel = saved.id.channel;
    failed.peer = saved.id.peer;
    failed.from = 0;
    failed.msg_id = 5;
    failed.status = ::chat::MessageStatus::Failed;
    failed.text = "retry";
    transport.stored = failed;
    const auto send = [&]()
    {
        return ::chat::native::sendText(transport, services.contacts(), services.config(), saved.id, saved.peer, "hello").ok;
    };
    const auto retry = [&]()
    {
        return ::chat::native::retry(transport, services.contacts(), services.config(), saved.id, saved.peer, failed);
    };
    assert(send() && retry());
    transport.stored.text = "reused id";
    assert(!retry());
    transport.stored = failed;
    ++transport.stored.peer;
    assert(!retry());
    transport.stored = failed;
    assert(!::chat::native::canSend(transport, services.contacts(), services.config(), saved.id, {}));
    assert(services.contacts().setNodeIgnored(original, true));
    assert(!send() && !retry());
    assert(!model.selectNodeConversation(original));
    assert(services.contacts().setNodeIgnored(original, false));
    key.back() = 2;
    services.contacts().applyNodeUpdate(77, update);
    assert(!model.selectNodeConversation(original));
    assert(!model.selectNodeConversation(77));
    assert(!model.selectDisplayedConversation(saved));
    assert(services.contacts().removeNode(original));
    assert(!model.selectDisplayedConversation(saved));
    assert(!model.selectNodeConversation(original));
    assert(!model.snapshot(64, 0).can_send);
    assert(model.bindConversation(model.activeConversation()).peer.samePeer(original));
    assert(!model.selectConversation(model.activeConversation()));
    assert(!send() && !retry() && transport.sent == 1 && transport.retried == 1);
    assert(model.selectPrimaryConversation());
    assert(!model.snapshot(64, 0).active_peer.key().isValid());
    assert(!model.selectConversation(saved.id) && !model.activeConversation().peer);
    assert(model.selectNodeConversation(77));
    assert(!model.bindConversation(model.activeConversation()).peer.samePeer(original));

    assert(services.switchMeshProtocol(::chat::MeshProtocol::Reticulum, false));
    update = {};
    update.has_protocol = true;
    update.protocol = static_cast<uint8_t>(::chat::MeshProtocol::Reticulum);
    update.reticulum_identity = ::chat::makeReticulumDestinationIdentity(hash);
    services.contacts().applyNodeUpdate(0, update);
    candidate.node_id = 0;
    const auto rt = ::chat::contacts::browseEntry(candidate);
    assert(rt.key().size == ::chat::kReticulumPeerHashSize);
    assert(model.selectNodeConversation(rt));
    assert(model.activeConversation().peer == 0);
    assert(::chat::sameReticulumDestinationHash(model.activeConversation().reticulum_identity, hash));
    assert(!model.selectNodeConversation(0));
    assert(!model.selectDisplayedConversation(saved));
    const auto rt_target = model.activeConversation();
    const auto selected_rt = model.bindConversation(rt_target);
    assert(selected_rt.peer.samePeer(rt));
    assert(services.contacts().setNodeIgnored(rt, true));
    assert(!::chat::native::currentRecipient(rt_target, rt, services.contacts()));
    assert(!::chat::native::currentRecipient(rt_target, {}, services.contacts()));
    assert(services.contacts().setNodeIgnored(rt, false));
    assert(services.contacts().removeNode(rt));
    assert(!model.selectDisplayedConversation(selected_rt));
    assert(!::chat::native::currentRecipient(rt_target, rt, services.contacts()));
    const auto history = ::chat::native::bind(rt_target, services.contacts());
    assert(!history.peer.key().isValid());
    assert(::chat::native::currentRecipient(rt_target, history.peer, services.contacts()));
    assert(model.selectDisplayedConversation(history));
    std::filesystem::remove_all(root, ec);
    return 0;
}
