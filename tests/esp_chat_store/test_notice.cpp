#include "sys/event_bus.h"
#include "ui/screens/chat/chat_reading.h"

#include <cassert>

namespace sys
{
uint32_t millis_now() { return 123; }
} // namespace sys

int main()
{
    chat::ChatMessage incoming;
    incoming.protocol = chat::MeshProtocol::Meshtastic;
    incoming.channel = chat::ChannelId::SECONDARY;
    incoming.from = incoming.peer = 0x1234;
    incoming.msg_id = 17;
    incoming.timestamp = 1000;
    incoming.text = std::string(96, 'a');
    chat::RxMeta meta;
    meta.hop_count = 3;
    const sys::ChatCommittedTextEvent committed(incoming, &meta);
    const sys::ChatNewMessageEvent& event = committed;
    chat::ConversationId native;
    assert(event.committedConversation(native) && native == chat::conversationIdForMessage(incoming));
    assert(!sys::ChatNewMessageEvent(1, 17).committedConversation(native));
    assert(!sys::ChatVoiceMessageEvent(1, 17).committedConversation(native));
    assert(event.matchesCommittedText(incoming));
    assert(event.rx_meta.hop_count == 3 && std::strlen(event.text) == 63);
    assert(!sys::ChatVoiceMessageEvent(1, 17).matchesCommittedText(incoming));
    assert(!sys::ChatNewMessageEvent(1, 17).matchesCommittedText(incoming));

    auto other = incoming;
    other.protocol = chat::MeshProtocol::MeshCore;
    assert(!event.matchesCommittedText(other));
    assert(!sys::ChatCommittedTextEvent(other, nullptr).matchesCommittedText(other)); // Hint only.
    other.peer = 0;
    assert(sys::ChatCommittedTextEvent(other, nullptr).matchesCommittedText(other));
    other = incoming;
    other.channel = chat::ChannelId::PRIMARY;
    assert(!event.matchesCommittedText(other));
    other = incoming;
    other.from++;
    assert(!event.matchesCommittedText(other));
    other = incoming;
    other.peer = 0;
    assert(!event.matchesCommittedText(other));
    other = incoming;
    other.timestamp++;
    assert(!event.matchesCommittedText(other));
    other = incoming;
    other.status = chat::MessageStatus::Sent;
    assert(!event.matchesCommittedText(other));

    incoming.protocol = chat::MeshProtocol::Reticulum;
    incoming.from = incoming.peer = 0;
    assert(!sys::ChatCommittedTextEvent(incoming, nullptr).matchesCommittedText(incoming));
    incoming.reticulum_identity.valid = true;
    assert(!sys::ChatCommittedTextEvent(incoming, nullptr).matchesCommittedText(incoming));
    incoming.reticulum_identity.destination_hash[15] = 3;
    const sys::ChatCommittedTextEvent reticulum(incoming, nullptr);
    assert(reticulum.committedConversation(native) && native == chat::conversationIdForMessage(incoming));
    assert(reticulum.matchesCommittedText(incoming));
    incoming.reticulum_identity.destination_hash[15] = 4;
    assert(!reticulum.matchesCommittedText(incoming));
    assert(!(native == chat::conversationIdForMessage(incoming)));

    using chat::ui::ChatUiState;
    using chat::ui::readingTimeline;
    ui::chat::ChatWorkspaceSnapshot page;
    page.header.valid = true;
    auto& selected = page.selected_conversation;
    selected.protocol = ui::chat::ChatProtocolKind::Meshtastic;
    selected.kind = ui::chat::ConversationKind::DirectPeer;
    selected.primary = 42;
    const auto visible = ChatUiState::Conversation;
    assert(readingTimeline(selected, page, visible, true, true, false));
    assert(!readingTimeline(selected, page, ChatUiState::ChannelList, true, true, false));
    assert(!readingTimeline(selected, page, ChatUiState::Compose, true, true, false));
    assert(!readingTimeline(selected, page, visible, false, true, false));
    assert(!readingTimeline(selected, page, visible, true, false, false));
    assert(!readingTimeline(selected, page, visible, true, true, true));
    assert(!readingTimeline({}, page, visible, true, true, false));
    auto foreign = selected;
    foreign.primary++;
    assert(!readingTimeline(foreign, page, visible, true, true, false));
    foreign = selected;
    foreign.protocol = ui::chat::ChatProtocolKind::MeshCore;
    assert(!readingTimeline(foreign, page, visible, true, true, false));
    page.message_offset = 1;
    assert(!readingTimeline(selected, page, visible, true, true, false));
    page.message_offset = 0;
    page.has_newer_messages = true;
    assert(!readingTimeline(selected, page, visible, true, true, false));
    page.has_newer_messages = false;
    selected.kind = ui::chat::ConversationKind::Team;
    selected.protocol = ui::chat::ChatProtocolKind::TrailMate;
    foreign = selected;
    foreign.secondary++;
    assert(!readingTimeline(foreign, page, visible, true, true, false));
    assert(readingTimeline(selected, page, visible, true, true, false));
}
