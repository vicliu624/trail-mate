#include "chat/delivery/chat_delivery_message_projection.h"
#include "chat/delivery/chat_delivery_read_model.h"
#include "chat/domain/chat_model.h"
#include "chat/infra/mesh_peer_directory_core.h"
#include "chat/infra/store/ram_store.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#include "chat/usecase/node_observations.h"
#include "sys/clock.h"
#include "ui/presentation_sources/chat_presentation_source.h"
#include "ui/presentation_sources/runtime_chat_action_sink.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace
{

class FakeMeshAdapter final : public ::chat::IMeshAdapter
{
  public:
    bool sendText(::chat::ChannelId channel,
                  const std::string& text,
                  ::chat::MessageId* out_msg_id,
                  ::chat::NodeId peer = 0) override
    {
        ++send_count;
        last_channel = channel;
        last_text = text;
        last_peer = peer;
        if (out_msg_id)
        {
            *out_msg_id = next_id++;
        }
        return send_ok;
    }

    ::chat::MeshSendResult sendTextDetailed(::chat::ChannelId channel,
                                            const std::string& text,
                                            ::chat::MessageId forced_msg_id = 0,
                                            ::chat::NodeId peer = 0) override
    {
        ::chat::MessageId msg_id = forced_msg_id;
        const bool ok = sendText(channel, text, &msg_id, peer);
        if (ok)
        {
            return ::chat::MeshSendResult::success(msg_id);
        }
        return ::chat::MeshSendResult::fail(send_failure, fail_returns_msg_id ? msg_id : 0);
    }

    bool pollIncomingText(::chat::MeshIncomingText* out) override
    {
        if (!out || incoming.empty())
        {
            return false;
        }
        *out = incoming.front();
        incoming.pop_front();
        return true;
    }
    bool sendAppData(::chat::ChannelId,
                     uint32_t,
                     const uint8_t*,
                     size_t,
                     ::chat::NodeId = 0,
                     bool = false,
                     ::chat::MessageId = 0,
                     bool = false) override
    {
        return false;
    }
    bool pollIncomingData(::chat::MeshIncomingData*) override { return false; }
    void applyConfig(const ::chat::MeshConfig&) override {}
    bool isReady() const override { return true; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
    ::chat::NodeId getNodeId() const override { return self_node_id; }

    int send_count = 0;
    bool send_ok = true;
    bool fail_returns_msg_id = true;
    ::chat::MeshOperationFailure send_failure = ::chat::MeshOperationFailure::Unknown;
    ::chat::MessageId next_id = 100;
    ::chat::ChannelId last_channel = ::chat::ChannelId::PRIMARY;
    std::string last_text;
    ::chat::NodeId last_peer = 0;
    ::chat::NodeId self_node_id = 0;
    std::deque<::chat::MeshIncomingText> incoming;
};

class MemoryPeerDirectoryBlobStore final
    : public ::chat::IMeshPeerDirectoryBlobStore
{
  public:
    ::chat::MeshPeerDirectoryBlobLoadResult loadBlob(
        std::vector<uint8_t>& out) override
    {
        out = bytes_;
        return bytes_.empty()
                   ? ::chat::MeshPeerDirectoryBlobLoadResult::Missing
                   : ::chat::MeshPeerDirectoryBlobLoadResult::Loaded;
    }

    bool saveBlob(const uint8_t* data, std::size_t len) override
    {
        bytes_.assign(data, data + len);
        return true;
    }

    void clearBlob() override { bytes_.clear(); }

  private:
    std::vector<uint8_t> bytes_{};
};

class PagingStore final : public ::chat::IChatStore
{
  public:
    bool isReady() const override { return ready_; }

    void setReady(const bool ready)
    {
        ready_ = ready;
    }

    void append(const ::chat::ChatMessage& msg) override
    {
        messages_.push_back(msg);
    }

    std::vector<::chat::ChatMessage> loadRecent(const ::chat::ConversationId& conv,
                                                size_t n) override
    {
        return loadPageFromLatest(conv, 0, n, nullptr);
    }

    std::vector<::chat::ChatMessage> loadPageFromLatest(
        const ::chat::ConversationId& conv,
        size_t offset_from_latest,
        size_t limit,
        size_t* total) override
    {
        size_t count = 0;
        for (const auto& msg : messages_)
        {
            if (::chat::conversationIdForMessage(msg) == conv)
            {
                ++count;
            }
        }
        if (total)
        {
            *total = count;
        }
        if (limit == 0 || offset_from_latest >= count)
        {
            return {};
        }

        const size_t available = count - offset_from_latest;
        const size_t to_read = available < limit ? available : limit;
        const size_t start = count - offset_from_latest - to_read;
        const size_t end = start + to_read;

        std::vector<::chat::ChatMessage> out;
        out.reserve(to_read);
        size_t index = 0;
        for (const auto& msg : messages_)
        {
            if (!(::chat::conversationIdForMessage(msg) == conv))
            {
                continue;
            }
            if (index >= start && index < end)
            {
                out.push_back(msg);
            }
            ++index;
        }
        return out;
    }

    std::vector<::chat::ConversationMeta> loadConversationPage(size_t offset,
                                                               size_t limit,
                                                               size_t* total) override
    {
        const size_t count = messages_.empty() ? 0U : 1U;
        if (total)
        {
            *total = count;
        }
        if (messages_.empty() || offset > 0)
        {
            return {};
        }

        const auto& latest = messages_.back();
        ::chat::ConversationMeta meta;
        meta.id = ::chat::conversationIdForMessage(latest);
        meta.preview = latest.text;
        meta.last_timestamp = latest.timestamp;
        return {meta};
    }

    int getUnread(const ::chat::ConversationId&) const override
    {
        return 0;
    }

    void clearConversation(const ::chat::ConversationId& conv) override
    {
        std::vector<::chat::ChatMessage> kept;
        kept.reserve(messages_.size());
        for (const auto& msg : messages_)
        {
            if (!(::chat::conversationIdForMessage(msg) == conv))
            {
                kept.push_back(msg);
            }
        }
        messages_ = kept;
    }

    void clearAll() override
    {
        messages_.clear();
    }

    bool updateMessageStatus(::chat::MessageId msg_id,
                             ::chat::MessageStatus status) override
    {
        for (auto& msg : messages_)
        {
            if (msg.msg_id == msg_id)
            {
                msg.status = status;
                return true;
            }
        }
        return false;
    }

    bool updateMessageStatusForProtocol(::chat::MessageId msg_id,
                                        ::chat::MeshProtocol protocol,
                                        ::chat::MessageStatus status) override
    {
        for (auto& msg : messages_)
        {
            if (msg.msg_id == msg_id && msg.protocol == protocol)
            {
                msg.status = status;
                return true;
            }
        }
        return false;
    }

    bool getMessage(::chat::MessageId msg_id,
                    ::chat::ChatMessage* out) const override
    {
        for (const auto& msg : messages_)
        {
            if (msg.msg_id == msg_id)
            {
                if (out)
                {
                    *out = msg;
                }
                return true;
            }
        }
        return false;
    }

    bool getMessageForProtocol(::chat::MessageId msg_id,
                               ::chat::MeshProtocol protocol,
                               ::chat::ChatMessage* out) const override
    {
        for (const auto& msg : messages_)
        {
            if (msg.msg_id == msg_id && msg.protocol == protocol)
            {
                if (out)
                {
                    *out = msg;
                }
                return true;
            }
        }
        return false;
    }

  private:
    std::vector<::chat::ChatMessage> messages_;
    bool ready_ = true;
};

ui::chat::ConversationId directPeer(uint32_t peer)
{
    ui::chat::ConversationId id;
    id.kind = ui::chat::ConversationKind::DirectPeer;
    id.protocol = ui::chat::ChatProtocolKind::Meshtastic;
    id.primary = peer;
    id.secondary = static_cast<uint32_t>(::chat::ChannelId::PRIMARY);
    return id;
}

ui::chat::ConversationId teamConversation()
{
    ui::chat::ConversationId id;
    id.kind = ui::chat::ConversationKind::Team;
    id.protocol = ui::chat::ChatProtocolKind::TrailMate;
    id.primary = 7;
    return id;
}

ui::chat::ConversationId broadcastConversation()
{
    ui::chat::ConversationId id;
    id.kind = ui::chat::ConversationKind::Channel;
    id.protocol = ui::chat::ChatProtocolKind::Meshtastic;
    id.primary = static_cast<uint32_t>(::chat::ChannelId::PRIMARY);
    return id;
}

ui::chat::ConversationId meshCoreBroadcastConversation()
{
    ui::chat::ConversationId id;
    id.kind = ui::chat::ConversationKind::Channel;
    id.protocol = ui::chat::ChatProtocolKind::MeshCore;
    id.primary = static_cast<uint32_t>(::chat::ChannelId::PRIMARY);
    return id;
}

ui::chat::ConversationId systemConversation()
{
    ui::chat::ConversationId id;
    id.kind = ui::chat::ConversationKind::System;
    id.protocol = ui::chat::ChatProtocolKind::TrailMate;
    id.primary = 1;
    return id;
}

const ui::chat::ConversationLocationParticipant* findLocationParticipant(
    const ui::chat::ChatWorkspaceSnapshot& snapshot,
    uint32_t node_id)
{
    for (size_t i = 0; i < snapshot.location_participant_count; ++i)
    {
        if (snapshot.location_participants[i].node_id == node_id)
        {
            return &snapshot.location_participants[i];
        }
    }
    return nullptr;
}

uint16_t unreadForConversation(const ui::chat::ChatWorkspaceSnapshot& snapshot,
                               const ui::chat::ConversationId& id)
{
    for (size_t i = 0; i < snapshot.conversation_count; ++i)
    {
        if (snapshot.conversations[i].id == id)
        {
            return snapshot.conversations[i].unread_count;
        }
    }
    assert(false);
    return 0;
}

void setNodePosition(::chat::contacts::ContactService& contacts,
                     uint32_t node_id,
                     int32_t lat_e7,
                     int32_t lon_e7)
{
    ::chat::contacts::NodePosition pos{};
    pos.valid = true;
    pos.latitude_i = lat_e7;
    pos.longitude_i = lon_e7;
    pos.timestamp = 1700000000U;
    assert(::chat::contacts::observations::position(contacts, node_id, pos,
                                                    ::chat::contacts::NodePositionOrigin::meshtastic()));
}

} // namespace

int main()
{
    static_assert(::ui::chat::ChatWorkspaceSnapshot::kMaxMessages == 10);
    sys::set_epoch_seconds_provider([]() -> uint32_t
                                    { return 1700000000U; });
    sys::set_millis_provider([]() -> uint32_t
                             { return 5000U; });

    ::chat::ChatModel model;
    FakeMeshAdapter mesh;
    static ::chat::NodeId projected_self = 0x01020304;
    mesh.self_node_id = projected_self;
    ::chat::RamStore store;
    ::chat::ChatService service(model, mesh, store);
    ::chat::delivery::ChatDeliveryReadModel delivery_read_model;
    MemoryPeerDirectoryBlobStore peer_blob_store;
    ::chat::MeshPeerDirectoryCore peer_directory(peer_blob_store);
    ::chat::contacts::ContactService contacts(peer_directory);
    contacts.begin();
    setNodePosition(contacts, mesh.self_node_id, 312345678, 1219876543);
    setNodePosition(contacts, 1234, 313000000, 1220000000);
    contacts.updateNodeInfo(1234,
                            "04D2",
                            "Ada Mesh",
                            0.0f,
                            0.0f,
                            1700000000U,
                            0,
                            ::chat::contacts::kNodeRoleUnknown,
                            0xFF,
                            0,
                            0xFF);

    ui::presentation_sources::RuntimeChatActionSink sink(service);
    ui::presentation_sources::ChatPresentationSource source(
        service, &contacts, &delivery_read_model, []
        { return projected_self; });

    const ui::chat::ConversationId ada = directPeer(1234);
    ui::chat::SendMessageView send;
    send.conversation = ada;
    send.text = "hello";
    send.text_len = 5;

    const auto send_result = sink.sendMessage(send);
    assert(send_result.ok);
    assert(mesh.send_count == 1);
    assert(mesh.last_peer == 1234);
    assert(mesh.last_text == "hello");
    ui::presentation_sources::RuntimeChatActionSink blocked(service, &contacts,
                                                            [](const ::chat::ConversationId&)
                                                            { return ui::UiActionFailure::ChannelKeyMissing; });
    const auto blocked_send = blocked.sendMessage(send);
    assert(!blocked_send.ok && blocked_send.failure == ui::UiActionFailure::ChannelKeyMissing);
    assert(mesh.send_count == 1);

    const ui::chat::ConversationId meshcore_channel = meshCoreBroadcastConversation();
    const int send_count_before_mismatch = mesh.send_count;
    const ui::chat::SendMessageView mismatched_send{meshcore_channel, "mc", 2};
    const auto mismatched_result = sink.sendMessage(mismatched_send);
    assert(!mismatched_result.ok);
    assert(mismatched_result.failure == ui::UiActionFailure::Unsupported);
    assert(mesh.send_count == send_count_before_mismatch);

    ui::chat::ChatWorkspaceRequest mismatched_request;
    mismatched_request.selected = meshcore_channel;
    ui::chat::ChatWorkspaceSnapshot mismatched_snapshot;
    assert(source.buildChatWorkspaceSnapshot(mismatched_request, mismatched_snapshot));
    assert(!mismatched_snapshot.can_send);
    assert(!mismatched_snapshot.composer_enabled);

    ::chat::delivery::ChatDeliveryRecord delivered{};
    delivered.ref.protocol_id = 100;
    delivered.ref.protocol =
        static_cast<uint8_t>(::chat::MeshProtocol::Meshtastic);
    delivered.state = ::chat::delivery::DeliveryState::Delivered;
    delivered.failure = ::chat::delivery::DeliveryFailureKind::None;
    assert(delivery_read_model.upsert(delivered));

    ui::chat::ChatWorkspaceRequest request;
    request.selected = ada;
    ui::chat::ChatWorkspaceSnapshot snapshot;
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.header.valid);
    assert(snapshot.conversation_count == 1);
    assert(snapshot.conversations[0].id == ada);
    assert(snapshot.conversations[0].selected);
    assert(snapshot.conversations[0].last_timestamp != 0);
    assert(std::strcmp(snapshot.conversations[0].title.c_str(), "Ada Mesh") == 0);
    assert(snapshot.message_count == 1);
    assert(snapshot.messages[0].conversation == ada);
    assert(snapshot.messages[0].outgoing);
    assert(std::strcmp(snapshot.messages[0].time_label.c_str(), "") != 0);
    assert(std::strtoul(snapshot.messages[0].time_label.c_str(), nullptr, 10) ==
           snapshot.conversations[0].last_timestamp);
    assert(snapshot.messages[0].delivery ==
           ui::chat::MessageDeliveryState::Delivered);
    assert(snapshot.messages[0].failure == ui::chat::MessageFailureKind::None);
    assert(std::strcmp(snapshot.messages[0].text.c_str(), "hello") == 0);
    assert(snapshot.can_send);
    assert(snapshot.composer_enabled);
    assert(snapshot.location_participant_count == 2);
    const auto* self_location =
        findLocationParticipant(snapshot, mesh.self_node_id);
    assert(self_location != nullptr);
    assert(self_location->self);
    assert(self_location->valid);
    assert(self_location->lat > 31.23 && self_location->lat < 31.24);
    const auto* peer_location = findLocationParticipant(snapshot, 1234);
    assert(peer_location != nullptr);
    assert(!peer_location->self);
    assert(peer_location->valid);
    assert(peer_location->lon > 121.99 && peer_location->lon < 122.01);

    mesh.send_ok = false;
    mesh.send_failure = ::chat::MeshOperationFailure::PeerKeyMissing;
    const ui::chat::SendMessageView failed_send{ada, "fail", 4};
    const auto rejected_send = sink.sendMessage(failed_send);
    assert(!rejected_send.ok);
    assert(rejected_send.failure == ui::UiActionFailure::PeerKeyMissing);

    mesh.fail_returns_msg_id = false;
    mesh.send_failure = ::chat::MeshOperationFailure::ChannelKeyMissing;
    const auto channel_key_send = sink.sendMessage(failed_send);
    assert(!channel_key_send.ok);
    assert(channel_key_send.failure == ui::UiActionFailure::ChannelKeyMissing);

    mesh.send_failure = ::chat::MeshOperationFailure::RadioOffline;
    const auto radio_offline_send = sink.sendMessage(failed_send);
    assert(!radio_offline_send.ok);
    assert(radio_offline_send.failure == ui::UiActionFailure::RadioOffline);
    mesh.fail_returns_msg_id = true;
    assert(delivery_read_model.upsert(::chat::delivery::toFailedDeliveryRecord(
        ::chat::delivery::ChatDeliveryRef{
            0,
            101,
            0,
            static_cast<uint8_t>(::chat::MeshProtocol::Meshtastic)},
        ::chat::delivery::SendFailureKind::PeerKeyMissing)));
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.message_count == 2);
    assert(snapshot.messages[1].delivery == ui::chat::MessageDeliveryState::Failed);
    assert(snapshot.messages[1].failure ==
           ui::chat::MessageFailureKind::PeerKeyMissing);

    assert(delivery_read_model.upsert(::chat::delivery::toFailedDeliveryRecord(
        ::chat::delivery::ChatDeliveryRef{
            0,
            101,
            0,
            static_cast<uint8_t>(::chat::MeshProtocol::Meshtastic)},
        ::chat::delivery::SendFailureKind::ChannelKeyMissing)));
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.message_count == 2);
    assert(snapshot.messages[1].failure ==
           ui::chat::MessageFailureKind::ChannelKeyMissing);

    uint64_t read_ticket = 0;
    assert(!sink.markReadThrough(ada, snapshot.messages[0].ref, read_ticket).ok);
    ::chat::MeshIncomingText reply{};
    reply.channel = ::chat::ChannelId::PRIMARY;
    reply.from = 1234;
    reply.to = mesh.self_node_id;
    reply.msg_id = 899;
    reply.text = "ada reply";
    mesh.incoming.push_back(reply);
    service.processIncoming();
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.message_count == 3 && unreadForConversation(snapshot, ada) == 1);
    const auto ada_ref = snapshot.messages[2].ref;
    assert(sink.markReadThrough(ada, ada_ref, read_ticket).ok && !read_ticket);
    assert(source.buildChatWorkspaceSnapshot(request, snapshot) && !unreadForConversation(snapshot, ada));

    ::chat::MeshIncomingText incoming{};
    incoming.channel = ::chat::ChannelId::PRIMARY;
    incoming.from = 0x648144D4;
    incoming.to = 0xFFFFFFFFUL;
    incoming.msg_id = 900;
    incoming.text = "broadcast hello";
    incoming.source_unverified = true;
    incoming.rx_meta.origin = ::chat::RxOrigin::LoRa;
    contacts.updateNodeInfo(0x648144D4,
                            "44D4",
                            "Mother",
                            0.0f,
                            0.0f,
                            1700000000U,
                            0,
                            ::chat::contacts::kNodeRoleUnknown,
                            0xFF,
                            0,
                            0xFF);
    mesh.incoming.push_back(incoming);
    service.processIncoming();

    const ui::chat::ConversationId broadcast = broadcastConversation();
    request.selected = broadcast;
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.header.valid);
    assert(snapshot.message_count == 1);
    assert(snapshot.messages[0].conversation == broadcast);
    assert(!snapshot.messages[0].outgoing);
    assert(snapshot.messages[0].ingress_transport ==
           ui::chat::MessageIngressTransport::LoRa);
    assert(snapshot.messages[0].source_unverified);
    assert(snapshot.messages[0].sender_node_id == 0x648144D4);
    assert(std::strcmp(snapshot.messages[0].sender_label.c_str(), "Mother") == 0);
    assert(unreadForConversation(snapshot, broadcast) == 1);
    assert(!sink.markReadThrough(broadcast, ada_ref, read_ticket).ok);
    assert(sink.markReadThrough(broadcast, snapshot.messages[0].ref, read_ticket).ok);
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(unreadForConversation(snapshot, broadcast) == 0);

    const uint32_t paging_peer = 0x00ABCDEF;
    contacts.updateNodeInfo(paging_peer,
                            "CDEF",
                            "Pager",
                            0.0f,
                            0.0f,
                            1700000000U,
                            0,
                            ::chat::contacts::kNodeRoleUnknown,
                            0xFF,
                            0,
                            0xFF);
    ::chat::ChatModel paging_model;
    FakeMeshAdapter paging_mesh;
    paging_mesh.self_node_id = mesh.self_node_id;
    PagingStore paging_store;
    ::chat::ChatService paging_service(paging_model, paging_mesh, paging_store);
    ui::presentation_sources::ChatPresentationSource paging_source(
        paging_service, &contacts, &delivery_read_model, []
        { return projected_self; });
    const ui::chat::ConversationId paging = directPeer(paging_peer);
    for (::chat::MessageId id = 1; id <= 25; ++id)
    {
        ::chat::ChatMessage page_msg;
        page_msg.protocol = ::chat::MeshProtocol::Meshtastic;
        page_msg.channel = ::chat::ChannelId::PRIMARY;
        page_msg.from = paging_peer;
        page_msg.peer = paging_peer;
        page_msg.msg_id = 2000 + id;
        page_msg.timestamp = 1700000000U + id;
        page_msg.text = "page-" + std::to_string(id);
        page_msg.status = ::chat::MessageStatus::Incoming;
        paging_store.append(page_msg);
    }

    ui::chat::ChatWorkspaceRequest paging_request;
    paging_request.selected = paging;
    paging_request.message_offset = 0;
    paging_store.setReady(false);
    ui::chat::ChatWorkspaceSnapshot not_ready_snapshot;
    assert(!paging_source.buildChatWorkspaceSnapshot(paging_request,
                                                     not_ready_snapshot));
    assert(!not_ready_snapshot.header.valid);
    paging_store.setReady(true);

    assert(paging_source.buildChatWorkspaceSnapshot(paging_request, snapshot));
    assert(snapshot.message_count == ui::chat::ChatWorkspaceSnapshot::kMaxMessages);
    assert(snapshot.message_total_count == 25);
    assert(!snapshot.has_newer_messages);
    assert(snapshot.has_older_messages);
    assert(std::strcmp(snapshot.messages[0].text.c_str(), "page-16") == 0);
    assert(std::strcmp(snapshot.messages[snapshot.message_count - 1].text.c_str(),
                       "page-25") == 0);

    paging_request.message_offset =
        2U * ui::chat::ChatWorkspaceSnapshot::kMaxMessages;
    assert(paging_source.buildChatWorkspaceSnapshot(paging_request, snapshot));
    assert(snapshot.message_count == 5);
    assert(snapshot.message_total_count == 25);
    assert(snapshot.has_newer_messages);
    assert(!snapshot.has_older_messages);
    assert(std::strcmp(snapshot.messages[0].text.c_str(), "page-1") == 0);
    assert(std::strcmp(snapshot.messages[4].text.c_str(), "page-5") == 0);

    service.setActiveProtocol(::chat::MeshProtocol::MeshCore);
    ::chat::MeshIncomingText unknown_meshcore_incoming{};
    unknown_meshcore_incoming.channel = ::chat::ChannelId::PRIMARY;
    unknown_meshcore_incoming.from = 0;
    unknown_meshcore_incoming.to = 0xFFFFFFFFUL;
    unknown_meshcore_incoming.msg_id = 901;
    unknown_meshcore_incoming.text = "mc sender unknown";
    mesh.incoming.push_back(unknown_meshcore_incoming);
    service.processIncoming();

    const ui::chat::ConversationId meshcore_broadcast = meshCoreBroadcastConversation();
    request.selected = meshcore_broadcast;
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.header.valid);
    assert(snapshot.message_count == 1);
    assert(snapshot.messages[0].conversation == meshcore_broadcast);
    assert(!snapshot.messages[0].outgoing);
    assert(snapshot.messages[0].sender_node_id == 0);
    assert(std::strcmp(snapshot.messages[0].sender_label.c_str(), "Unknown") == 0);

    unknown_meshcore_incoming.msg_id = 902;
    unknown_meshcore_incoming.text = "Hill-2: packet";
    mesh.incoming.push_back(unknown_meshcore_incoming);
    service.processIncoming();
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(snapshot.message_count == 2 && snapshot.messages[1].sender_explicit);
    assert(!std::strcmp(snapshot.messages[1].sender_label.c_str(), "Hill-2"));
    assert(!std::strcmp(snapshot.messages[1].text.c_str(), "packet"));
    assert(snapshot.messages[1].conversation == meshcore_broadcast && !snapshot.messages[1].sender_node_id);

    // The same display number and slot can be reused by another MC key
    // while the editor is open. Release of the UI must never retarget it.
    contacts.setActiveProtocol(::chat::MeshProtocol::MeshCore);
    ::chat::MeshPeerRecord mc{};
    mc.valid = true;
    mc.meshcore.has_public_key = true;
    mc.meshcore.node_id_hint = 1234;
    mc.meshcore.node.channel = 7;
    mc.meshcore.public_key[0] = 0x77;
    assert(::chat::makeMeshPeerPublicKeyIdentity(::chat::MeshProtocol::MeshCore, mc.meshcore.public_key, 32, mc.identity));
    assert(contacts.recordPeer(mc));
    ::chat::contacts::PeerBrowseEntry recipient;
    assert(contacts.findEntry(1234, recipient));
    auto addressed = directPeer(1234);
    addressed.protocol = ui::chat::ChatProtocolKind::MeshCore;
    addressed.secondary = 7;
    ui::presentation_sources::RuntimeChatActionSink bound(service, &contacts);
    auto other_key = recipient.key();
    other_key.bytes.back() = 1;
    assert(!bound.bindRecipient(addressed, other_key));
    assert(bound.bindRecipient(addressed, recipient.key()));
    assert(bound.selectConversation(addressed).ok && bound.stillAddresses(addressed));
    const auto count_before = mesh.send_count;
    mc.meshcore.public_key[31] = 1;
    assert(::chat::makeMeshPeerPublicKeyIdentity(::chat::MeshProtocol::MeshCore, mc.meshcore.public_key, 32, mc.identity));
    assert(contacts.recordPeer(mc));
    assert(!bound.stillAddresses(addressed));
    assert(contacts.removeNode(recipient));
    assert(!bound.stillAddresses(addressed));
    assert(!bound.bindRecipient(addressed, recipient.key()));
    ui::chat::SendMessageView stale{};
    stale.conversation = addressed;
    stale.text = "must not dispatch";
    stale.text_len = std::strlen(stale.text);
    assert(!bound.sendMessage(stale).ok && mesh.send_count == count_before);
    assert(bound.selectConversation(meshcore_broadcast).ok);
    assert(bound.selectConversation(addressed).ok && !bound.stillAddresses(addressed));
    contacts.setActiveProtocol(::chat::MeshProtocol::Meshtastic);

    const ui::chat::ConversationId team = teamConversation();
    assert(!sink.selectConversation(team).ok);
    assert(!sink.markReadThrough(team, ada_ref, read_ticket).ok);
    send.conversation = team;
    const auto team_send = sink.sendMessage(send);
    assert(!team_send.ok);
    assert(team_send.failure == ui::UiActionFailure::Unsupported);

    request.selected = team;
    assert(source.buildChatWorkspaceSnapshot(request, snapshot));
    assert(!snapshot.can_send);
    assert(!snapshot.composer_enabled);

    send.conversation = broadcast;
    service.setActiveProtocol(::chat::MeshProtocol::Meshtastic);
    mesh.send_ok = true;
    const auto broadcast_send = sink.sendMessage(send);
    assert(broadcast_send.ok);

    const ui::chat::ConversationId system = systemConversation();
    send.conversation = system;
    const auto system_send = sink.sendMessage(send);
    assert(!system_send.ok);
    assert(system_send.failure == ui::UiActionFailure::Unsupported);

    // Exercise the real ledger beyond the 16 visible rows without
    // allocating a second workspace or conflating names with identities.
    struct Count final : ui::chat::IConversationVisitor
    {
        size_t count = 0;
        bool accept(const ui::chat::ConversationRow& row) override
        {
            assert(row.id.protocol == ui::chat::ChatProtocolKind::Meshtastic);
            ++count;
            return true;
        }
    } visitor;
    for (unsigned i = 0; i < 18; ++i)
    {
        ::chat::ChatMessage message{};
        message.protocol = ::chat::MeshProtocol::Meshtastic;
        message.from = message.peer = 0x10000 + i;
        message.text = "seen";
        message.msg_id = 5000 + i;
        message.status = ::chat::MessageStatus::Incoming;
        message.timestamp = 1700000100U + i;
        store.append(message);
    }
    assert(source.visitConversations(ui::chat::ChatProtocolKind::Meshtastic, snapshot, visitor));
    assert(visitor.count >= 18);
    assert(!source.visitConversations(ui::chat::ChatProtocolKind::MeshCore, snapshot, visitor));

    sys::set_epoch_seconds_provider(nullptr);
    sys::set_millis_provider(nullptr);
    return 0;
}
