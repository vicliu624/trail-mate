#include "ui/incoming_notice_selection.h"
#include "ui/presentation_sources/team_identity.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "platform/linux/aprs_notification.h"
#endif
#include <cassert>
#include <cstring>

int main()
{
    using trailmate::linux_app::IncomingNotice;
    using ui::chat::ChatProtocolKind;
    using ui::chat::ConversationKind;
    trailmate::linux_ui::IncomingNoticeSelection preview;
    chat::ChatMessage message;
    message.protocol = chat::MeshProtocol::Meshtastic;
    message.from = message.peer = 45;
    message.text = "one\ntwo";
    const auto mt = IncomingNotice::fromMessage(message);
    assert(mt.target.protocol == ChatProtocolKind::Meshtastic && mt.target.primary == 45);
    assert(mt.body == "one two");
    preview.replace(mt);
    const auto first = preview.ticket();
    preview.request(first);
    message.protocol = chat::MeshProtocol::MeshCore;
    message.channel = static_cast<chat::ChannelId>(7);
    const auto unbound = IncomingNotice::fromMessage(message);
    assert(!unbound.target.isValid());
    uint8_t missing[32]{};
    const auto zero = communication::business::PeerKey::fromBytes(ChatProtocolKind::MeshCore, missing, sizeof(missing));
    assert(!IncomingNotice::fromMessage(message, zero).target.isValid());
    preview.replace(unbound);
    assert(!preview.current().target.isValid() && !preview.takeRequest());
    uint8_t bytes[32]{45};
    bytes[31] = 17;
    const auto key = communication::business::PeerKey::fromBytes(ChatProtocolKind::MeshCore, bytes, sizeof(bytes));
    const auto bound = IncomingNotice::fromMessage(message, key);
    assert(bound.target.isValid() && bound.peer == key);
    assert(!IncomingNotice::fromText(bound.target, "MC", "missing key").target.isValid());
    preview.replace(bound);
    assert(preview.current().peer == key && preview.current().target.secondary == 7);
    const auto second = preview.ticket();
    preview.request(first);
    assert(!preview.takeRequest());
    preview.request(second);
    assert(preview.takeRequest());
    preview.request(second);
    assert(!preview.takeRequest());

    // A destination with a zero projection is still a direct peer.
    message.protocol = chat::MeshProtocol::Reticulum;
    message.channel = chat::ChannelId::PRIMARY;
    message.peer = 0;
    assert(!IncomingNotice::fromMessage(message).target.isValid());
    message.reticulum_identity = chat::makeReticulumDestinationIdentity(missing);
    assert(!IncomingNotice::fromMessage(message).target.isValid());
    uint8_t destination[16]{37};
    message.reticulum_identity = chat::makeReticulumDestinationIdentity(destination);
    preview.replace(IncomingNotice::fromMessage(message));
    assert(preview.current().target.kind == ConversationKind::DirectPeer);
    assert(!std::memcmp(preview.current().target.reticulum_destination_hash, destination, 16));
    const team::TeamId team{1, 2, 3, 4, 5, 6, 7, 8};
    const auto team_id = ui::presentation_sources::teamConversationId(team);
    preview.replace(IncomingNotice::fromText(team_id, "Team", "hello"));
    assert(preview.current().target.primary == 0x04030201 && preview.current().target.secondary == 0x08070605);

#if defined(TRAIL_MATE_LINUX_APRS)
    communication::AprsStationId member;
    member.callsign.bytes = {'N', '0', 'C', 'A', 'L', 'L'};
    member.callsign.size = 6;
    platform::linux_runtime::AprsNotification arrival;
    auto& thread = arrival.message.conversation;
    arrival.message.sender = {communication::Protocol::Aprs, member};
    thread.peer = arrival.message.sender;
    member.ssid = 7;
    thread.local = {communication::Protocol::Aprs, member};
    const auto direct = IncomingNotice::fromRadio(arrival);
    assert(direct.target.protocol == ChatProtocolKind::Aprs && direct.target.aprs.local.ssid == 7);
    preview.replace(direct);
    const auto previous = preview.current().target;
    assert(previous.protocol == ChatProtocolKind::Aprs && previous.kind == ConversationKind::DirectPeer);
    assert(previous.aprs.local.ssid == 7 && previous.aprs.peer.ssid == 0);
    member.ssid = 9;
    thread.local = {communication::Protocol::Aprs, member};
    communication::AprsGroupAddress group;
    std::memcpy(group.addressee.bytes.data(), "BLN1NEWS", 8);
    group.addressee.size = 8;
    thread.peer = {communication::Protocol::Aprs, group};
    preview.replace(IncomingNotice::fromRadio(arrival));
    const auto current = preview.current().target;
    assert(current != previous && current.kind == ConversationKind::Channel && current.aprs.local.ssid == 9);
    assert(!std::memcmp(current.aprs.addressee, "BLN1NEWS", 8));
    arrival.is_report = true;
    const auto report = IncomingNotice::fromRadio(arrival);
    assert(!report.target.isValid());
    preview.replace(report);
    preview.request(preview.ticket());
    assert(!preview.takeRequest() && !preview.current().target.isValid());
#endif
}
